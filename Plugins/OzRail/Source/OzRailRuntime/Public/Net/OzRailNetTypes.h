#pragma once

#include "CoreMinimal.h"
#include "Vehicle/RailVehicle.h"
#include "OzRailNetTypes.generated.h"

/**
 * A vehicle's dynamic state as it crosses the network, host to clients.
 * Mirrors FRailVehicleState; the sim itself stays free of UObject types.
 */
USTRUCT()
struct OZRAILRUNTIME_API FOzRailVehicleNetState
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Edge = INDEX_NONE;

	UPROPERTY()
	double Distance = 0.0;

	UPROPERTY()
	int8 Facing = 1;

	UPROPERTY()
	float Speed = 0.0f;

	UPROPERTY()
	float Power = 0.0f;

	UPROPERTY()
	float Brake = 0.0f;

	UPROPERTY()
	bool bEmergency = false;

	UPROPERTY()
	int8 Reverser = 0;

	UPROPERTY()
	bool bDoorsOpenLeft = false;

	UPROPERTY()
	bool bDoorsOpenRight = false;

	/** How far open the doors are, 0 to 1, per side. */
	UPROPERTY()
	float DoorsLeft = 0.0f;

	UPROPERTY()
	float DoorsRight = 0.0f;

	static FOzRailVehicleNetState FromSim(const FRailVehicleState& State);
	FRailVehicleState ToSim() const;
};

/** A player's control request, client to host. */
USTRUCT()
struct OZRAILRUNTIME_API FOzRailControlRequest
{
	GENERATED_BODY()

	UPROPERTY()
	float Power = 0.0f;

	UPROPERTY()
	float Brake = 1.0f;

	UPROPERTY()
	bool bEmergency = false;

	UPROPERTY()
	int8 Reverser = 0;

	UPROPERTY()
	bool bDoorsOpenLeft = false;

	UPROPERTY()
	bool bDoorsOpenRight = false;

	FRailVehicleControls ToSim() const;

	bool operator==(const FOzRailControlRequest& Other) const
	{
		return Power == Other.Power && Brake == Other.Brake && bEmergency == Other.bEmergency && Reverser == Other.Reverser
			&& bDoorsOpenLeft == Other.bDoorsOpenLeft && bDoorsOpenRight == Other.bDoorsOpenRight;
	}
	bool operator!=(const FOzRailControlRequest& Other) const { return !(*this == Other); }
};
