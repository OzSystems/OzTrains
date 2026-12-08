#include "World/OzTrainsLook.h"

#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "OzRailLog.h"

namespace OzTrains::Look
{
	void Apply(UWorld* World)
	{
		if (World == nullptr)
		{
			return;
		}

		FActorSpawnParameters Params;
		Params.Name = TEXT("OzTrainsLook");
		Params.ObjectFlags |= RF_Transient;
		APostProcessVolume* Volume = World->SpawnActor<APostProcessVolume>(Params);
		if (Volume == nullptr)
		{
			return;
		}
		Volume->bUnbound = true;
		Volume->Priority = -1.0f; // anything placed in a map by hand wins
		FPostProcessSettings& S = Volume->Settings;

		// Exposure: the engine's own range (the map's sun is not physically bright, so
		// real-world daylight values would make it dark); a little quicker to adapt
		// when coming out of the cab into the sun.
		S.bOverride_AutoExposureSpeedUp = true;
		S.AutoExposureSpeedUp = 2.0f;
		S.bOverride_AutoExposureSpeedDown = true;
		S.AutoExposureSpeedDown = 1.0f;

		// Local exposure: keeps detail in bright concrete and in shadow, as the eye does.
		S.bOverride_LocalExposureHighlightContrastScale = true;
		S.LocalExposureHighlightContrastScale = 0.8f;
		S.bOverride_LocalExposureShadowContrastScale = true;
		S.LocalExposureShadowContrastScale = 0.85f;

		// Colour: the engine's default is saturated and clean, which reads as a game.
		// A touch less saturation, a touch more contrast, warm afternoon light.
		S.bOverride_ColorSaturation = true;
		S.ColorSaturation = FVector4(1.0, 1.0, 1.0, 0.9);
		S.bOverride_ColorContrast = true;
		S.ColorContrast = FVector4(1.0, 1.0, 1.0, 1.06);
		S.bOverride_WhiteTemp = true;
		S.WhiteTemp = 6100.0f;
		S.bOverride_FilmToe = true;
		S.FilmToe = 0.58f;

		// Lens: soft bloom, slight vignette and grain; no flares or fringing.
		S.bOverride_BloomIntensity = true;
		S.BloomIntensity = 0.35f;
		S.bOverride_VignetteIntensity = true;
		S.VignetteIntensity = 0.3f;
		S.bOverride_FilmGrainIntensity = true;
		S.FilmGrainIntensity = 0.08f;
		S.bOverride_LensFlareIntensity = true;
		S.LensFlareIntensity = 0.0f;
		S.bOverride_SceneFringeIntensity = true;
		S.SceneFringeIntensity = 0.0f;
		S.bOverride_MotionBlurAmount = true;
		S.MotionBlurAmount = 0.25f;

		// The air: a salt haze off the sea that greys the distance. Density as the map has it.
		for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
		{
			UExponentialHeightFogComponent* Fog = It->GetComponent();
			Fog->SetFogInscatteringColor(FLinearColor(0.55f, 0.62f, 0.72f));
			Fog->SetStartDistance(100.0f * 100.0f);
			break;
		}

		UE_LOG(LogOzRail, Log, TEXT("Look: daylight exposure, colour and sea haze set"));
	}
}
