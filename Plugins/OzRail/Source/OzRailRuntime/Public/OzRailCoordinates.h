#pragma once

#include "CoreMinimal.h"

/**
 * Conversion between the sim frame and Unreal's.
 *
 *   Sim:    metres,      X east, Y north, Z up
 *   Unreal: centimetres, X east, Y south, Z up
 *
 * Y flips because Unreal's axes are left-handed. This is the only place the
 * conversion is written; nothing else should multiply by 100.
 */
namespace OzRail
{
	inline FVector SimToUnreal(const FVector& SimMetres)
	{
		return FVector(SimMetres.X * 100.0, -SimMetres.Y * 100.0, SimMetres.Z * 100.0);
	}

	inline FVector UnrealToSim(const FVector& UnrealCentimetres)
	{
		return FVector(UnrealCentimetres.X * 0.01, -UnrealCentimetres.Y * 0.01, UnrealCentimetres.Z * 0.01);
	}

	/** A direction, with no change of length. */
	inline FVector SimDirectionToUnreal(const FVector& SimDirection)
	{
		return FVector(SimDirection.X, -SimDirection.Y, SimDirection.Z);
	}
}
