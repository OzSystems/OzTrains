#pragma once

#include "CoreMinimal.h"

class UWorld;

/** The sun where it really is in the sky over a place at a given time. */
namespace OzTrains::Sun
{
	/**
	 * Solar elevation and azimuth in degrees (azimuth clockwise from north)
	 * at Latitude/Longitude at UtcTime. The usual low-precision formulae:
	 * good to about 0.01 degrees, plenty for lighting.
	 */
	void Position(double Latitude, double Longitude, const FDateTime& UtcTime, double& OutElevation, double& OutAzimuth);

	/**
	 * Points the world's sun (its first directional light) from where the sun
	 * is at Latitude/Longitude at UtcTime, and makes it movable so it can be.
	 * Returns false if the world has no directional light.
	 */
	bool Place(UWorld* World, double Latitude, double Longitude, const FDateTime& UtcTime);
}
