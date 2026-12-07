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

bool FRailSimWorld::IsPointsOccupied(FRailNodeId Node) const
{
	if (!Graph.IsValidNode(Node))
	{
		return false;
	}
	// A tram's body covers half its length either side of its position; allow a little more.
	constexpr double Margin = 3.0;
	const FVector At = Graph.GetNode(Node).Position;
	for (const FRailVehicle& Vehicle : Vehicles)
	{
		const FRailPosition& Position = Vehicle.GetState().Position;
		if (Graph.IsValidEdge(Position.Edge)
			&& FVector::Dist(Graph.Locate(Position), At) < 0.5 * Vehicle.GetSpec().LengthMetres + Margin)
		{
			return true;
		}
	}
	return false;
}

bool FRailSimWorld::RequestPoints(FRailNodeId Node, bool bReverse)
{
	FRailPoints Points;
	if (!Graph.GetPoints(Node, Points))
	{
		return false;
	}
	if (Graph.IsPointsReversed(Node) == bReverse)
	{
		return true;
	}
	if (IsPointsOccupied(Node))
	{
		return false;
	}
	return Graph.SetPoints(Node, bReverse);
}

void FRailSimWorld::RequestControls(FRailVehicleId Vehicle, const FRailVehicleControls& Controls)
{
	if (Vehicles.IsValidIndex(Vehicle))
	{
		Vehicles[Vehicle].RequestControls(Controls);
	}
}
