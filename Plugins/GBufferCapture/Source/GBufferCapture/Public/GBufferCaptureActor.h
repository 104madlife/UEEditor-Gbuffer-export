#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HAL/ThreadSafeCounter.h"
#include "GBufferCaptureActor.generated.h"

class USceneComponent;
class APlayerCameraManager;
class UFusionCamSensor;

UENUM(BlueprintType)
enum class EGBufferCaptureOutputFormat : uint8
{
    Raw UMETA(DisplayName = "Raw"),
    Png UMETA(DisplayName = "PNG")
};

UCLASS(Blueprintable)
class GBUFFERCAPTURE_API AGBufferCaptureActor : public AActor
{
    GENERATED_BODY()

public:
    AGBufferCaptureActor();

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaTime) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    UFUNCTION(BlueprintCallable, Category = "GBuffer Capture")
    void StartCapture();

    UFUNCTION(BlueprintCallable, Category = "GBuffer Capture")
    void StopCapture();

    UFUNCTION(BlueprintCallable, Category = "GBuffer Capture")
    void CaptureFrameNow();

protected:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GBuffer Capture")
    TObjectPtr<USceneComponent> SceneRoot;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "GBuffer Capture")
    TObjectPtr<UFusionCamSensor> FusionSensor;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Config")
    bool bAutoStartOnBeginPlay = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Config")
    bool bFollowPlayerCamera = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Config", meta = (ClampMin = "0", UIMin = "0"))
    int32 PlayerIndex = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Config", meta = (ClampMin = "16", UIMin = "16"))
    int32 TargetWidth = 1280;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Config", meta = (ClampMin = "16", UIMin = "16"))
    int32 TargetHeight = 720;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Config", meta = (ClampMin = "1", UIMin = "1"))
    int32 CaptureEveryNFrames = 1;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Config")
    FString SaveDirectory = TEXT("");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Config")
    EGBufferCaptureOutputFormat OutputFormat = EGBufferCaptureOutputFormat::Raw;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Config", meta = (ClampMin = "1", UIMin = "1"))
    int32 MaxPendingRawWrites = 120;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Config", meta = (ClampMin = "1.0", UIMin = "1.0"))
    float DepthNormalizationDistance = 10000.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Channels")
    bool bCaptureLit = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Channels")
    bool bCaptureDepth = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Channels")
    bool bCaptureNormal = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Channels")
    bool bCaptureMotion = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Channels")
    bool bCaptureObjectMask = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Config")
    bool bRunFfmpegOnEndPlay = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Config", meta = (EditCondition = "bRunFfmpegOnEndPlay"))
    FString FfmpegExecutable = TEXT("ffmpeg");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "GBuffer Capture|Config", meta = (ClampMin = "1", UIMin = "1", EditCondition = "bRunFfmpegOnEndPlay"))
    int32 OutputVideoFps = 30;

private:
    bool bCapturing = false;
    int32 FrameIndex = 0;
    int32 FramesSinceLastCapture = 0;
    int32 TimedCapturedFrameCount = 0;
    int32 CaptureTickCount = 0;
    mutable int32 DroppedRawWriteCount = 0;
    int32 PendingRawWritesAtStop = 0;
    double CaptureSessionStartSeconds = 0.0;
    double AccumulatedCaptureSeconds = 0.0;
    double LastAsyncFlushSeconds = 0.0;
    mutable FThreadSafeCounter PendingRawWrites;

    void ExportCurrentFrame();
    void EnsureOutputDirectories() const;
    FString GetResolvedSaveDirectory() const;
    FString BuildFrameName(const TCHAR* Extension) const;
    FString BuildFrameStem() const;
    void LaunchFfmpegEncodeJobs() const;
    void SyncToPlayerCamera();
    FString GetFramePath(const FString& Subdir, const TCHAR* Extension) const;
    FIntPoint GetCaptureResolution() const;
    void WriteRawMetadata() const;
    void WaitForRawWrites() const;
    bool QueueRawWrite(const FString& Filename, TArray<uint8>&& Bytes) const;
    TArray<uint8> ColorArrayToBytes(const TArray<FColor>& ImageData) const;
    TArray<uint8> FloatArrayToBytes(const TArray<float>& FloatData) const;
    void ExportLitFrame();
    void ExportDepthFrame();
    void ExportNormalFrame();
    void ExportMotionFrame();
    void ExportObjectMaskFrame();
};
