#include "World/OzTrainsSun.h"

#include "Components/LightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "OzRailLog.h"

namespace OzTrains::Sun
{
	void Position(double Latitude, double Longitude, const FDateTime& UtcTime, double& OutElevation, double& OutAzimuth)
	{
		// Days since J2000.0 (2000-01-01 12:00 UTC).
		const double Days = UtcTime.GetJulianDay() - 2451545.0;

		const double MeanLongitude = FMath::Fmod(280.460 + 0.9856474 * Days, 360.0);
		const double MeanAnomaly = FMath::DegreesToRadians(FMath::Fmod(357.528 + 0.9856003 * Days, 360.0));
		const double EclipticLongitude = FMath::DegreesToRadians(MeanLongitude + 1.915 * FMath::Sin(MeanAnomaly) + 0.020 * FMath::Sin(2.0 * MeanAnomaly));
		const double Obliquity = FMath::DegreesToRadians(23.439 - 0.0000004 * Days);

		const double RightAscension = FMath::Atan2(FMath::Cos(Obliquity) * FMath::Sin(EclipticLongitude), FMath::Cos(EclipticLongitude));
		const double Declination = FMath::Asin(FMath::Sin(Obliquity) * FMath::Sin(EclipticLongitude));

		const double SiderealDegrees = FMath::Fmod(280.46061837 + 360.98564736629 * Days + Longitude, 360.0);
		const double HourAngle = FMath::DegreesToRadians(SiderealDegrees) - RightAscension;
		const double Phi = FMath::DegreesToRadians(Latitude);

		const double SinElevation = FMath::Sin(Phi) * FMath::Sin(Declination) + FMath::Cos(Phi) * FMath::Cos(Declination) * FMath::Cos(HourAngle);
		OutElevation = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(SinElevation, -1.0, 1.0)));
		const double Azimuth = FMath::Atan2(-FMath::Sin(HourAngle), FMath::Tan(Declination) * FMath::Cos(Phi) - FMath::Sin(Phi) * FMath::Cos(HourAngle));
		OutAzimuth = FMath::Fmod(FMath::RadiansToDegrees(Azimuth) + 360.0, 360.0);
	}

	bool Place(UWorld* World, double Latitude, double Longitude, const FDateTime& UtcTime)
	{
		TActorIterator<ADirectionalLight> Light(World);
		if (!Light)
		{
			return false;
		}

		double Elevation = 0.0;
		double Azimuth = 0.0;
		Position(Latitude, Longitude, UtcTime, Elevation, Azimuth);

		// Towards the sun in the sim frame (X east, Y north, Z up); Unreal's Y points south.
		const double El = FMath::DegreesToRadians(Elevation);
		const double Az = FMath::DegreesToRadians(Azimuth);
		const FVector ToSun(FMath::Sin(Az) * FMath::Cos(El), -FMath::Cos(Az) * FMath::Cos(El), FMath::Sin(El));

		if (ULightComponent* Component = Light->GetLightComponent())
		{
			Component->SetMobility(EComponentMobility::Movable);
		}
		Light->SetActorRotation((-ToSun).Rotation());
		UE_LOG(LogOzRail, Log, TEXT("Sun at %s UTC: elevation %.1f, azimuth %.1f degrees"), *UtcTime.ToString(TEXT("%Y-%m-%d %H:%M")), Elevation, Azimuth);
		return true;
	}
}
