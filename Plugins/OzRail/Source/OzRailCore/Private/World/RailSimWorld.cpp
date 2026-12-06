#include "World/RailSimWorld.h"

void FRailSimWorld::Advance(double DeltaSeconds)
{
	if (DeltaSeconds <= 0.0)
	{
		return;
	}

	Accumulator += DeltaSeconds;

	int32 StepsRun = 0;
	while (Accumulator >= StepSeconds && StepsRun < MaxStepsPerAdvance)
	{
		Step();
		Accumulator -= StepSeconds;
		++StepsRun;
	}

	// After a long hitch, drop the backlog instead of trying to catch up.
	if (Accumulator >= StepSeconds)
	{
		Accumulator = 0.0;
	}
}

void FRailSimWorld::Step()
{
	// Signalling and traffic are stepped from here as they are added.
	for (FRailVehicle& Vehicle : Vehicles)
	{
		Vehicle.Step(Graph, StepSeconds);
	}
	++StepCount;
}

FRailVehicleId FRailSimWorld::AddVehicle(const FRailVehicleSpec& Spec, const FRailVehicleState& InitialState)
{
	return Vehicles.Add(FRailVehicle(Spec, InitialState));
}

void FRailSimWorld::RemoveVehicle(FRailVehicleId Vehicle)
{
	if (Vehicles.IsValidIndex(Vehicle))
	{
		Vehicles.RemoveAt(Vehicle);
	}
}

void FRailSimWorld::RequestControls(FRailVehicleId Vehicle, const FRailVehicleControls& Controls)
{
	if (Vehicles.IsValidIndex(Vehicle))
	{
		Vehicles[Vehicle].RequestControls(Controls);
	}
}
