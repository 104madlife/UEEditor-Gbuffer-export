#include "GBufferCaptureActor.h"

#include "Async/Async.h"
#include "BPFunctionLib/VisionBPLib.h"
#include "Components/SceneComponent.h"
#include "Sensor/CameraSensor/FusionCamSensor.h"
#include "Engine/World.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Camera/PlayerCameraManager.h"

namespace
{
    constexpr TCHAR LitSubdir[] = TEXT("lit");
    constexpr TCHAR DepthSubdir[] = TEXT("depth");
    constexpr TCHAR NormalSubdir[] = TEXT("normal");
    constexpr TCHAR MotionSubdir[] = TEXT("mv");
    constexpr TCHAR ObjectMaskSubdir[] = TEXT("object_mask");

    const TCHAR* BoolToJson(const bool bValue)
    {
        return bValue ? TEXT("true") : TEXT("false");
    }

    const TCHAR* OutputFormatToString(const EGBufferCaptureOutputFormat OutputFormat)
    {
        return OutputFormat == EGBufferCaptureOutputFormat::Raw ? TEXT("raw") : TEXT("png");
    }
}

AGBufferCaptureActor::AGBufferCaptureActor()
{
    PrimaryActorTick.bCanEverTick = true;

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
    SetRootComponent(SceneRoot);

    FusionSensor = CreateDefaultSubobject<UFusionCamSensor>(TEXT("FusionSensor"));
    FusionSensor->SetupAttachment(SceneRoot);
}

void AGBufferCaptureActor::BeginPlay()
{
    Super::BeginPlay();

    EnsureOutputDirectories();
    SyncToPlayerCamera();

    if (FusionSensor)
    {
        const FIntPoint CaptureResolution = GetCaptureResolution();
        FusionSensor->SetFilmSize(CaptureResolution.X, CaptureResolution.Y);
    }
    WriteRawMetadata();

    if (bAutoStartOnBeginPlay)
    {
        StartCapture();
    }
}

void AGBufferCaptureActor::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    if (!bCapturing)
    {
        return;
    }

    CaptureTickCount++;
    SyncToPlayerCamera();

    FramesSinceLastCapture++;
    if (FramesSinceLastCapture < CaptureEveryNFrames)
    {
        return;
    }

    FramesSinceLastCapture = 0;
    ExportCurrentFrame();
}

void AGBufferCaptureActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    StopCapture();
    const double AsyncFlushStartSeconds = FPlatformTime::Seconds();
    WaitForRawWrites();
    LastAsyncFlushSeconds = FPlatformTime::Seconds() - AsyncFlushStartSeconds;
    WriteRawMetadata();

    if (bRunFfmpegOnEndPlay && OutputFormat == EGBufferCaptureOutputFormat::Png)
    {
        LaunchFfmpegEncodeJobs();
    }

    Super::EndPlay(EndPlayReason);
}

void AGBufferCaptureActor::StartCapture()
{
    if (bCapturing)
    {
        return;
    }

    CaptureSessionStartSeconds = FPlatformTime::Seconds();
    bCapturing = true;
}

void AGBufferCaptureActor::StopCapture()
{
    if (!bCapturing)
    {
        return;
    }

    AccumulatedCaptureSeconds += FPlatformTime::Seconds() - CaptureSessionStartSeconds;
    PendingRawWritesAtStop = PendingRawWrites.GetValue();
    bCapturing = false;
}

void AGBufferCaptureActor::CaptureFrameNow()
{
    ExportCurrentFrame();
}

void AGBufferCaptureActor::ExportCurrentFrame()
{
    if (!FusionSensor)
    {
        return;
    }

    ExportDepthFrame();
    ExportNormalFrame();
    ExportMotionFrame();
    ExportLitFrame();
    ExportObjectMaskFrame();
    FrameIndex++;
    if (bCapturing)
    {
        TimedCapturedFrameCount++;
    }
}

void AGBufferCaptureActor::EnsureOutputDirectories() const
{
    IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
    const FString BaseDirectory = GetResolvedSaveDirectory();

    PlatformFile.CreateDirectoryTree(*FPaths::Combine(BaseDirectory, LitSubdir));
    PlatformFile.CreateDirectoryTree(*FPaths::Combine(BaseDirectory, DepthSubdir));
    PlatformFile.CreateDirectoryTree(*FPaths::Combine(BaseDirectory, NormalSubdir));
    PlatformFile.CreateDirectoryTree(*FPaths::Combine(BaseDirectory, MotionSubdir));
    PlatformFile.CreateDirectoryTree(*FPaths::Combine(BaseDirectory, ObjectMaskSubdir));
}

FString AGBufferCaptureActor::GetResolvedSaveDirectory() const
{
    return SaveDirectory.IsEmpty()
        ? FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir(), TEXT("GBufferCapture"))
        : FPaths::ConvertRelativePathToFull(SaveDirectory);
}

FString AGBufferCaptureActor::BuildFrameName(const TCHAR* Extension) const
{
    return FString::Printf(TEXT("%s.%s"), *BuildFrameStem(), Extension);
}

FString AGBufferCaptureActor::BuildFrameStem() const
{
    return FString::Printf(TEXT("frame_%06d"), FrameIndex);
}

void AGBufferCaptureActor::LaunchFfmpegEncodeJobs() const
{
    const FString BaseDirectory = GetResolvedSaveDirectory();

    struct FEncodeTarget
    {
        const TCHAR* Subdir;
        const TCHAR* OutputName;
    };

    const TArray<FEncodeTarget> Targets = {
        { LitSubdir, TEXT("lit.mp4") },
        { DepthSubdir, TEXT("depth.mp4") },
        { NormalSubdir, TEXT("normal.mp4") },
        { MotionSubdir, TEXT("mv.mp4") },
        { ObjectMaskSubdir, TEXT("object_mask.mp4") }
    };

    for (const FEncodeTarget& Target : Targets)
    {
        const FString InputPattern = FPaths::Combine(BaseDirectory, Target.Subdir, TEXT("frame_%06d.png"));
        const FString OutputPath = FPaths::Combine(BaseDirectory, TEXT("video"), Target.OutputName);

        IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
        PlatformFile.CreateDirectoryTree(*FPaths::GetPath(OutputPath));

        const FString Args = FString::Printf(
            TEXT("-y -framerate %d -i \"%s\" -c:v libx264 -pix_fmt yuv420p -crf 18 \"%s\""),
            OutputVideoFps,
            *InputPattern,
            *OutputPath);

        FPlatformProcess::CreateProc(*FfmpegExecutable, *Args, false, false, false, nullptr, 0, nullptr, nullptr);
    }
}

void AGBufferCaptureActor::SyncToPlayerCamera()
{
    if (!bFollowPlayerCamera)
    {
        return;
    }

    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }

    APlayerController* PlayerController = UGameplayStatics::GetPlayerController(World, PlayerIndex);
    if (!PlayerController || !PlayerController->PlayerCameraManager)
    {
        return;
    }

    APlayerCameraManager* CameraManager = PlayerController->PlayerCameraManager;
    SetActorLocationAndRotation(CameraManager->GetCameraLocation(), CameraManager->GetCameraRotation());

    if (FusionSensor)
    {
        FusionSensor->SetSensorLocation(CameraManager->GetCameraLocation());
        FusionSensor->SetSensorRotation(CameraManager->GetCameraRotation());
        FusionSensor->SetSensorFOV(CameraManager->GetFOVAngle());
    }
}

FString AGBufferCaptureActor::GetFramePath(const FString& Subdir, const TCHAR* Extension) const
{
    return FPaths::Combine(GetResolvedSaveDirectory(), Subdir, BuildFrameName(Extension));
}

FIntPoint AGBufferCaptureActor::GetCaptureResolution() const
{
    return FIntPoint(FMath::Max(TargetWidth, 16), FMath::Max(TargetHeight, 16));
}

void AGBufferCaptureActor::WriteRawMetadata() const
{
    if (OutputFormat != EGBufferCaptureOutputFormat::Raw)
    {
        return;
    }

    const FIntPoint CaptureResolution = GetCaptureResolution();
    const int32 EnabledChannelCount =
        (bCaptureLit ? 1 : 0) +
        (bCaptureDepth ? 1 : 0) +
        (bCaptureNormal ? 1 : 0) +
        (bCaptureMotion ? 1 : 0) +
        (bCaptureObjectMask ? 1 : 0);
    const double CaptureOutputFps = AccumulatedCaptureSeconds > 0.0 ? TimedCapturedFrameCount / AccumulatedCaptureSeconds : 0.0;
    const double GameTickFps = AccumulatedCaptureSeconds > 0.0 ? CaptureTickCount / AccumulatedCaptureSeconds : 0.0;
    const FString Metadata = FString::Printf(
        TEXT("{\n")
        TEXT("  \"width\": %d,\n")
        TEXT("  \"height\": %d,\n")
        TEXT("  \"depth_normalization_distance\": %.6f,\n")
        TEXT("  \"capture_summary\": {\n")
        TEXT("    \"output_format\": \"%s\",\n")
        TEXT("    \"capture_every_n_frames\": %d,\n")
        TEXT("    \"target_width\": %d,\n")
        TEXT("    \"target_height\": %d,\n")
        TEXT("    \"enabled_channel_count\": %d,\n")
        TEXT("    \"enabled_channels\": {\n")
        TEXT("      \"lit\": %s,\n")
        TEXT("      \"depth\": %s,\n")
        TEXT("      \"normal\": %s,\n")
        TEXT("      \"mv\": %s,\n")
        TEXT("      \"object_mask\": %s\n")
        TEXT("    },\n")
        TEXT("    \"captured_frame_count\": %d,\n")
        TEXT("    \"capture_active_seconds\": %.6f,\n")
        TEXT("    \"capture_output_fps\": %.6f,\n")
        TEXT("    \"game_tick_count_during_capture\": %d,\n")
        TEXT("    \"game_tick_fps_during_capture\": %.6f,\n")
        TEXT("    \"dropped_raw_write_count\": %d,\n")
        TEXT("    \"pending_raw_writes_at_stop\": %d,\n")
        TEXT("    \"async_flush_wait_seconds\": %.6f,\n")
        TEXT("    \"timing_excludes_async_flush\": true\n")
        TEXT("  },\n")
        TEXT("  \"channels\": {\n")
        TEXT("    \"lit\": {\"format\": \"bgra8\", \"extension\": \"raw\"},\n")
        TEXT("    \"depth\": {\"format\": \"float32\", \"extension\": \"raw\"},\n")
        TEXT("    \"normal\": {\"format\": \"bgra8\", \"extension\": \"raw\"},\n")
        TEXT("    \"mv\": {\"format\": \"bgra8\", \"extension\": \"raw\"},\n")
        TEXT("    \"object_mask\": {\"format\": \"bgra8\", \"extension\": \"raw\"}\n")
        TEXT("  }\n")
        TEXT("}\n"),
        CaptureResolution.X,
        CaptureResolution.Y,
        DepthNormalizationDistance,
        OutputFormatToString(OutputFormat),
        CaptureEveryNFrames,
        CaptureResolution.X,
        CaptureResolution.Y,
        EnabledChannelCount,
        BoolToJson(bCaptureLit),
        BoolToJson(bCaptureDepth),
        BoolToJson(bCaptureNormal),
        BoolToJson(bCaptureMotion),
        BoolToJson(bCaptureObjectMask),
        TimedCapturedFrameCount,
        AccumulatedCaptureSeconds,
        CaptureOutputFps,
        CaptureTickCount,
        GameTickFps,
        DroppedRawWriteCount,
        PendingRawWritesAtStop,
        LastAsyncFlushSeconds);

    FFileHelper::SaveStringToFile(Metadata, *FPaths::Combine(GetResolvedSaveDirectory(), TEXT("raw_metadata.json")));
}

void AGBufferCaptureActor::WaitForRawWrites() const
{
    while (PendingRawWrites.GetValue() > 0)
    {
        FPlatformProcess::Sleep(0.01f);
    }
}

bool AGBufferCaptureActor::QueueRawWrite(const FString& Filename, TArray<uint8>&& Bytes) const
{
    if (Bytes.Num() == 0)
    {
        return false;
    }

    if (PendingRawWrites.GetValue() >= MaxPendingRawWrites)
    {
        UE_LOG(LogTemp, Warning, TEXT("GBufferCapture: raw write queue is full, dropping %s"), *Filename);
        DroppedRawWriteCount++;
        return false;
    }

    PendingRawWrites.Increment();
    FThreadSafeCounter* PendingWrites = &PendingRawWrites;
    Async(EAsyncExecution::ThreadPool, [Filename, Bytes = MoveTemp(Bytes), PendingWrites]() mutable
    {
        FFileHelper::SaveArrayToFile(TArrayView64<const uint8>(Bytes.GetData(), Bytes.Num()), *Filename);
        PendingWrites->Decrement();
    });

    return true;
}

TArray<uint8> AGBufferCaptureActor::ColorArrayToBytes(const TArray<FColor>& ImageData) const
{
    TArray<uint8> Bytes;
    Bytes.SetNumUninitialized(ImageData.Num() * sizeof(FColor));
    FMemory::Memcpy(Bytes.GetData(), ImageData.GetData(), Bytes.Num());
    return Bytes;
}

TArray<uint8> AGBufferCaptureActor::FloatArrayToBytes(const TArray<float>& FloatData) const
{
    TArray<uint8> Bytes;
    Bytes.SetNumUninitialized(FloatData.Num() * sizeof(float));
    FMemory::Memcpy(Bytes.GetData(), FloatData.GetData(), Bytes.Num());
    return Bytes;
}

void AGBufferCaptureActor::ExportLitFrame()
{
    if (!bCaptureLit)
    {
        return;
    }

    TArray<FColor> LitData;
    int32 Width = 0;
    int32 Height = 0;
    FusionSensor->GetLit(LitData, Width, Height, ELitMode::Lit);

    if (LitData.Num() == 0 || Width <= 0 || Height <= 0)
    {
        return;
    }

    if (OutputFormat == EGBufferCaptureOutputFormat::Raw)
    {
        QueueRawWrite(GetFramePath(LitSubdir, TEXT("raw")), ColorArrayToBytes(LitData));
    }
    else
    {
        UVisionBPLib::SavePng(LitData, Width, Height, GetFramePath(LitSubdir, TEXT("png")), true);
    }
}

void AGBufferCaptureActor::ExportDepthFrame()
{
    if (!bCaptureDepth)
    {
        return;
    }

    TArray<float> DepthData;
    int32 Width = 0;
    int32 Height = 0;
    FusionSensor->GetDepth(DepthData, Width, Height);

    if (DepthData.Num() == 0 || Width <= 0 || Height <= 0)
    {
        return;
    }

    if (OutputFormat == EGBufferCaptureOutputFormat::Raw)
    {
        QueueRawWrite(GetFramePath(DepthSubdir, TEXT("raw")), FloatArrayToBytes(DepthData));
    }
    else
    {
        TArray<FColor> EncodedDepth;
        EncodedDepth.Reserve(DepthData.Num());
        for (const float DepthValue : DepthData)
        {
            const float Normalized = FMath::Clamp(DepthValue / DepthNormalizationDistance, 0.0f, 1.0f);
            const uint8 ByteValue = static_cast<uint8>(FMath::RoundToInt(Normalized * 255.0f));
            EncodedDepth.Add(FColor(ByteValue, ByteValue, ByteValue, 255));
        }

        UVisionBPLib::SavePng(EncodedDepth, Width, Height, GetFramePath(DepthSubdir, TEXT("png")));
    }
}

void AGBufferCaptureActor::ExportNormalFrame()
{
    if (!bCaptureNormal)
    {
        return;
    }

    TArray<FColor> NormalData;
    int32 Width = 0;
    int32 Height = 0;
    FusionSensor->GetNormal(NormalData, Width, Height);

    if (NormalData.Num() == 0 || Width <= 0 || Height <= 0)
    {
        return;
    }

    if (OutputFormat == EGBufferCaptureOutputFormat::Raw)
    {
        QueueRawWrite(GetFramePath(NormalSubdir, TEXT("raw")), ColorArrayToBytes(NormalData));
    }
    else
    {
        UVisionBPLib::SavePng(NormalData, Width, Height, GetFramePath(NormalSubdir, TEXT("png")), true);
    }
}

void AGBufferCaptureActor::ExportMotionFrame()
{
    if (!bCaptureMotion)
    {
        return;
    }

    TArray<FColor> MotionData;
    int32 Width = 0;
    int32 Height = 0;
    FusionSensor->GetFlow(MotionData, Width, Height);

    if (MotionData.Num() == 0 || Width <= 0 || Height <= 0)
    {
        return;
    }

    if (OutputFormat == EGBufferCaptureOutputFormat::Raw)
    {
        QueueRawWrite(GetFramePath(MotionSubdir, TEXT("raw")), ColorArrayToBytes(MotionData));
    }
    else
    {
        UVisionBPLib::SavePng(MotionData, Width, Height, GetFramePath(MotionSubdir, TEXT("png")), true);
    }
}

void AGBufferCaptureActor::ExportObjectMaskFrame()
{
    if (!bCaptureObjectMask)
    {
        return;
    }

    TArray<FColor> MaskData;
    int32 Width = 0;
    int32 Height = 0;
    FusionSensor->GetSeg(MaskData, Width, Height, ESegMode::AnnotationComponent);

    if (MaskData.Num() == 0 || Width <= 0 || Height <= 0)
    {
        return;
    }

    if (OutputFormat == EGBufferCaptureOutputFormat::Raw)
    {
        QueueRawWrite(GetFramePath(ObjectMaskSubdir, TEXT("raw")), ColorArrayToBytes(MaskData));
    }
    else
    {
        UVisionBPLib::SavePng(MaskData, Width, Height, GetFramePath(ObjectMaskSubdir, TEXT("png")), true);
    }
}
