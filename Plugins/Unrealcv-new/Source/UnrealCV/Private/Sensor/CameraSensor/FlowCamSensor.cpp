// shc @ 2025
#include "FlowCamSensor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TextureResource.h"
#include "Runtime/Core/Public/Async/ParallelFor.h"

namespace
{
constexpr float VisualOpticalFlowScale = 30.0f;
constexpr float RawOpticalFlowScale = -1.0f;
}

UFlowCamSensor::UFlowCamSensor(const FObjectInitializer& ObjectInitializer)
: Super(ObjectInitializer)
, OpticalFlowPPMaterial(nullptr)
, OpticalFlowPPMaterialInstance(nullptr)
{
	this->CaptureSource = ESceneCaptureSource::SCS_FinalColorHDR;

	FString OpticalFlowPPMaterialPath = TEXT("Material'/UnrealCV/OpticalFlowMaterial.OpticalFlowMaterial'");
	// FString OpticalFlowPPMaterialPath = TEXT("Material'/UnrealCV/WorldNormal.WorldNormal'");

	// Assertion failed: IsInGameThread() [File:D:\build\++UE5\Sync\Engine\Source\Runtime\CoreUObject\Private\Serialization\AsyncLoading.cpp] [Line: 7453] 
	// LoadPackageAsync is only thread-safe when using the zenloader (i.e. AsyncLoading2).
	// This error may occur if UnrealCV has been updated, but the project hasn't been fully rebuilt.
	// To resolve this, try loading the material in the BeginPlay method.
	// Note: A similar FObjectFinder is used in the constructor of NormalCamSensor.
	// To fix this issue, try rebuilding the project completely.
	ConstructorHelpers::FObjectFinder<UMaterial> Material(*OpticalFlowPPMaterialPath);

	if (Material.Object)
	{
		OpticalFlowPPMaterial = Material.Object;
		ConfigurePostProcessMaterial();
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("OpticalFlowMaterial not found at %s"), *OpticalFlowPPMaterialPath);
	}
}

void UFlowCamSensor::SetFilmSize(int Width, int Height)
{
	Super::SetFilmSize(Width, Height);
	ConfigurePostProcessMaterial();
}

void UFlowCamSensor::InitTextureTarget(int InFilmWidth, int InFilmHeight)
{
	const EPixelFormat PixelFormat = EPixelFormat::PF_FloatRGBA;
	const bool bUseLinearGamma = true;
	TextureTarget->InitCustomFormat(InFilmWidth, InFilmHeight, PixelFormat, bUseLinearGamma);
}

void UFlowCamSensor::CaptureFlow(TArray<FColor>& Image, int& Width, int& Height)
{
	SetOpticalFlowScale(VisualOpticalFlowScale);
	Capture(Image, Width, Height);
}

void UFlowCamSensor::CaptureFlowRaw(TArray<float>& FlowData, int& Width, int& Height)
{
	CaptureMotionVector(FlowData, Width, Height);
}

void UFlowCamSensor::CaptureMotionVector(TArray<float>& MotionData, int& Width, int& Height)
{
	SetOpticalFlowScale(RawOpticalFlowScale);

	if (!CheckTextureTarget())
	{
		MotionData.Empty();
		Width = 0;
		Height = 0;
		SetOpticalFlowScale(VisualOpticalFlowScale);
		return;
	}

	CaptureScene();
	Width = TextureTarget->SizeX;
	Height = TextureTarget->SizeY;

	TArray<FFloat16Color> FloatFlowData;
	FTextureRenderTargetResource* RenderTargetResource = TextureTarget->GameThread_GetRenderTargetResource();
	RenderTargetResource->ReadFloat16Pixels(FloatFlowData);
	if (FloatFlowData.Num() == 0)
	{
		MotionData.Empty();
		SetOpticalFlowScale(VisualOpticalFlowScale);
		return;
	}

	MotionData.SetNumZeroed(Width * Height * 2);
	ParallelFor(FloatFlowData.Num(), [&](int32 i)
	{
		if (i >= 0 && i < FloatFlowData.Num())
		{
			MotionData[i * 2] = FloatFlowData[i].R;
			MotionData[i * 2 + 1] = FloatFlowData[i].G;
		}
	});

	SetOpticalFlowScale(VisualOpticalFlowScale);
}

void UFlowCamSensor::ConfigurePostProcessMaterial()
{
	if (!OpticalFlowPPMaterial)
	{
		return;
	}

	OpticalFlowPPMaterialInstance = UMaterialInstanceDynamic::Create(OpticalFlowPPMaterial, nullptr);
	if (!OpticalFlowPPMaterialInstance)
	{
		UE_LOG(LogTemp, Error, TEXT("%s: Could not create the material instance dynamic"), *FString(__FUNCTION__));
		return;
	}

	PostProcessSettings.WeightedBlendables.Array.Empty();
	PostProcessSettings.WeightedBlendables.Array.Add(FWeightedBlendable(1.0f, OpticalFlowPPMaterialInstance));
	SetOpticalFlowScale(VisualOpticalFlowScale);
}

void UFlowCamSensor::SetOpticalFlowScale(float OpticalFlowScale)
{
	if (OpticalFlowPPMaterialInstance)
	{
		OpticalFlowPPMaterialInstance->SetScalarParameterValue(TEXT("OpticalFlowScale"), OpticalFlowScale);
	}
}
