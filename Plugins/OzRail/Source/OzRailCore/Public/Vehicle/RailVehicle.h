#pragma once

#include "CoreMinimal.h"
#include "Track/RailGraph.h"

/** Index into FRailSimWorld's vehicles. INDEX_NONE means none. */
using FRailVehicleId = int32;

/**
 * Fixed performance figures for a type of vehicle. SI units throughout.
 *
 * The defaults are placeholder figures in the range of a 43 m, five-section
 * low-floor tram. Replace them with sourced data, recorded in
 * Docs/rolling-stock, before tuning anything against them.
 */
struct FRailVehicleSpec
{
	double MassKg = 56000.0;
	double LengthMetres = 43.5;

	/** Traction is limited by this force at low speed, and by power above that. */
	double MaxTractiveForceN = 90000.0;
	double MaxPowerW = 560000.0;

	/** Traction cuts out at this speed. */
	double MaxSpeedMps = 70.0 / 3.6;

	/** Deceleration at full service brake, and with the emergency brake. */
	double ServiceBrakeDecel = 1.3;
	double EmergencyBrakeDecel = 2.8;

	/** Davis running resistance, A + B v + C v^2, in newtons with v in m/s. */
	double DavisA = 1100.0;
	double DavisB = 25.0;
	double DavisC = 6.0;

	/** How long the doors take to open fully, and to close, in seconds. */
	double DoorOpenSeconds = 3.0;
	double DoorCloseSeconds = 3.0;
};

/** Sides of a vehicle, as seen facing its front. */
enum class ERailSide : uint8
{
	Left,
	Right,
};

/** Direction selector in the cab. Traction only works out of neutral. */
enum class ERailReverser : int8
{
	Reverse = -1,
	Neutral = 0,
	Forward = 1,
};

/** The driver's controls. */
struct FRailVehicleControls
{
	/** Traction demand, 0 to 1. Ignored while any brake is applied. */
	double Power = 0.0;

	/** Service brake demand, 0 to 1. */
	double Brake = 0.0;

	bool bEmergency = false;

	ERailReverser Reverser = ERailReverser::Neutral;

	/** Doors wanted open, per side. They only start opening at a stand. */
	bool bDoorsOpenLeft = false;
	bool bDoorsOpenRight = false;

	bool WantsDoorsOpen(ERailSide Side) const { return Side == ERailSide::Left ? bDoorsOpenLeft : bDoorsOpenRight; }
};

/**
 * Everything about a vehicle that changes while the sim runs, as plain data.
 * This is what the host replicates to clients.
 */
struct FRailVehicleState
{
	/** Where the vehicle's centre is. */
	FRailPosition Position;

	/** +1 if the vehicle's front faces increasing distance along Position.Edge, else -1. */
	int8 Facing = 1;

	/** Metres per second. Positive is towards the vehicle's front. */
	double Speed = 0.0;

	FRailVehicleControls Controls;

	/** How far open the doors are on each side: 0 closed, 1 fully open. */
	double DoorsLeft = 0.0;
	double DoorsRight = 0.0;

	double GetDoors(ERailSide Side) const { return Side == ERailSide::Left ? DoorsLeft : DoorsRight; }
	bool AreDoorsClosed() const { return DoorsLeft <= 0.0 && DoorsRight <= 0.0; }
};

/** One vehicle on the track: what it is, and its current state. */
class OZRAILCORE_API FRailVehicle
{
public:
	FRailVehicle() = default;
	FRailVehicle(const FRailVehicleSpec& InSpec, const FRailVehicleState& InState);

	const FRailVehicleSpec& GetSpec() const { return Spec; }
	const FRailVehicleState& GetState() const { return State; }

	/**
	 * Applies a driver's control request, with the cab's interlocks: demands
	 * are clamped to 0..1, and the reverser can only be moved at a stand.
	 * Doors are interlocked in Step: they only open at a stand, and while any
	 * door is open there is no traction and the brake is held on.
	 */
	void RequestControls(const FRailVehicleControls& Requested);

	/** Advances physics and position by DeltaSeconds. */
	void Step(const FRailGraph& Graph, double DeltaSeconds);

	/** Speed below which the vehicle counts as stopped, in m/s. */
	static constexpr double StandstillSpeed = 0.05;

private:
	void StepDoors(double DeltaSeconds);

	FRailVehicleSpec Spec;
	FRailVehicleState State;
};
