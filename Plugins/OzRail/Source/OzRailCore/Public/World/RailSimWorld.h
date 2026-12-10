#pragma once

#include "CoreMinimal.h"
#include "Containers/SparseArray.h"
#include "Track/RailGraph.h"
#include "Vehicle/RailVehicle.h"

/**
 * One running simulation: the track graph and the vehicles on it, and later
 * the signalling and timetable.
 *
 * The sim advances in fixed steps so it behaves the same at any frame rate.
 * Whatever drives it (OzRailRuntime in game, a test, a server) calls Advance
 * with real elapsed time and the world runs as many whole steps as fit.
 */
class OZRAILCORE_API FRailSimWorld
{
public:
	/** Length of one sim step, in seconds. */
	static constexpr double StepSeconds = 1.0 / 60.0;

	/** Most steps one Advance call will run. Beyond this the backlog is dropped. */
	static constexpr int32 MaxStepsPerAdvance = 10;

	void Advance(double DeltaSeconds);

	int64 GetStepCount() const { return StepCount; }
	double GetTimeSeconds() const { return static_cast<double>(StepCount) * StepSeconds; }

	/**
	 * How far into the next fixed step real time has got, 0 to 1. Drawing a vehicle
	 * that far on (at its speed) keeps its motion smooth when frames and steps
	 * don't line up; without it, it holds still for a frame and then hops.
	 */
	double GetStepFraction() const { return Accumulator / StepSeconds; }

	FRailGraph& GetGraph() { return Graph; }
	const FRailGraph& GetGraph() const { return Graph; }

	FRailVehicleId AddVehicle(const FRailVehicleSpec& Spec, const FRailVehicleState& InitialState);
	void RemoveVehicle(FRailVehicleId Vehicle);

	bool IsValidVehicle(FRailVehicleId Vehicle) const { return Vehicles.IsValidIndex(Vehicle); }
	const FRailVehicle& GetVehicle(FRailVehicleId Vehicle) const { return Vehicles[Vehicle]; }
	int32 NumVehicles() const { return Vehicles.Num(); }

	/**
	 * The one way control inputs reach a vehicle, whether they come from the
	 * local player, a client's request, or AI. Ignored for unknown vehicles.
	 */
	void RequestControls(FRailVehicleId Vehicle, const FRailVehicleControls& Controls);

	/**
	 * The one way points are thrown. Refused (false) if Node is not points,
	 * or while a vehicle stands on them: within half its length, plus a
	 * margin, of the node.
	 */
	bool RequestPoints(FRailNodeId Node, bool bReverse);

	/** Whether a vehicle stands on the points at Node, so they cannot be thrown. */
	bool IsPointsOccupied(FRailNodeId Node) const;

private:
	void Step();

	FRailGraph Graph;

	/** Sparse so ids stay stable when vehicles are removed. Stepped in id order. */
	TSparseArray<FRailVehicle> Vehicles;

	double Accumulator = 0.0;
	int64 StepCount = 0;
};
