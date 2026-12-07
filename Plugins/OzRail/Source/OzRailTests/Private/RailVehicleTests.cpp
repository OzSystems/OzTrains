#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Track/RailGraph.h"
#include "Track/RailTestLayouts.h"
#include "World/RailSimWorld.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** Runs the sim for Seconds of game time, one step at a time so no backlog is dropped. */
	void RunFor(FRailSimWorld& World, double Seconds)
	{
		const int32 Steps = FMath::RoundToInt32(Seconds / FRailSimWorld::StepSeconds);
		for (int32 Index = 0; Index < Steps; ++Index)
		{
			World.Advance(FRailSimWorld::StepSeconds);
		}
	}

	/** A single straight edge running east from the origin. */
	FRailEdgeId AddStraight(FRailGraph& Graph, double Length)
	{
		const FRailNodeId Start = Graph.AddNode(FVector::ZeroVector);
		const FRailNodeId End = Graph.AddNode(FVector(Length, 0.0, 0.0));
		return Graph.AddEdge(Start, End);
	}

	FRailVehicleState StateAt(FRailEdgeId Edge, double Distance, double Speed = 0.0)
	{
		FRailVehicleState State;
		State.Position.Edge = Edge;
		State.Position.Distance = Distance;
		State.Speed = Speed;
		return State;
	}

	FRailVehicleControls Controls(double Power, double Brake, ERailReverser Reverser)
	{
		FRailVehicleControls Result;
		Result.Power = Power;
		Result.Brake = Brake;
		Result.Reverser = Reverser;
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailGraphMoveTest, "OzRail.Core.Graph.Move",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailGraphMoveTest::RunTest(const FString& Parameters)
{
	// Round an oval.
	{
		FRailGraph Graph;
		const FRailEdgeId First = OzRail::TestLayouts::BuildOval(Graph, 300.0, 60.0);
		double Lap = 0.0;
		for (int32 Edge = 0; Edge < Graph.NumEdges(); ++Edge)
		{
			Lap += Graph.GetEdge(Edge).Length();
		}
		TestTrue(TEXT("Oval is about 2 straights plus a circle long"), FMath::IsNearlyEqual(Lap, 600.0 + 2.0 * UE_DOUBLE_PI * 60.0, 1.0));

		FRailPosition Position;
		Position.Edge = First;
		int8 Facing = 1;
		TestTrue(TEXT("A full lap does not hit the end of the line"), Graph.Move(Position, Facing, Lap));
		TestTrue(TEXT("A full lap comes back to the start"), Graph.Locate(Position).Equals(FVector(-150.0, -60.0, 0.0), 1e-3));
		TestEqual(TEXT("Facing is unchanged round a loop"), static_cast<int32>(Facing), 1);

		Position.Edge = First;
		Position.Distance = 0.0;
		TestTrue(TEXT("Backing off the start of an edge continues"), Graph.Move(Position, Facing, -10.0));
		TestNotEqual(TEXT("Backing off the start lands on the previous edge"), Position.Edge, First);
		TestTrue(TEXT("Backing 10 m lands about 10 m away"), FMath::IsNearlyEqual(FVector::Dist(Graph.Locate(Position), FVector(-150.0, -60.0, 0.0)), 10.0, 0.1));
	}

	// An edge that runs the other way flips facing, then the line ends.
	{
		FRailGraph Graph;
		const FRailNodeId A = Graph.AddNode(FVector(0.0, 0.0, 0.0));
		const FRailNodeId B = Graph.AddNode(FVector(100.0, 0.0, 0.0));
		const FRailNodeId C = Graph.AddNode(FVector(200.0, 0.0, 0.0));
		const FRailEdgeId AB = Graph.AddEdge(A, B);
		const FRailEdgeId CB = Graph.AddEdge(C, B);

		FRailPosition Position;
		Position.Edge = AB;
		Position.Distance = 90.0;
		int8 Facing = 1;

		TestTrue(TEXT("Crossing onto a reversed edge continues"), Graph.Move(Position, Facing, 20.0));
		TestEqual(TEXT("Lands on the reversed edge"), Position.Edge, CB);
		TestTrue(TEXT("10 m in from its end"), FMath::IsNearlyEqual(Position.Distance, 90.0, 1e-6));
		TestEqual(TEXT("Facing flips"), static_cast<int32>(Facing), -1);
		TestTrue(TEXT("Still heading east"), Graph.Locate(Position).Equals(FVector(110.0, 0.0, 0.0), 1e-6));

		TestFalse(TEXT("Running past C reaches the end of the line"), Graph.Move(Position, Facing, 500.0));
		TestTrue(TEXT("Stops at C"), Graph.Locate(Position).Equals(FVector(200.0, 0.0, 0.0), 1e-6));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailVehicleTractionTest, "OzRail.Core.Vehicle.Traction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailVehicleTractionTest::RunTest(const FString& Parameters)
{
	const FRailVehicleSpec Spec;
	FRailSimWorld World;
	const FRailEdgeId Edge = AddStraight(World.GetGraph(), 5000.0);
	const FRailVehicleId Tram = World.AddVehicle(Spec, StateAt(Edge, 100.0));

	World.RequestControls(Tram, Controls(1.0, 0.0, ERailReverser::Neutral));
	RunFor(World, 2.0);
	TestEqual(TEXT("No traction in neutral"), World.GetVehicle(Tram).GetState().Speed, 0.0);

	World.RequestControls(Tram, Controls(1.0, 0.0, ERailReverser::Forward));
	RunFor(World, 1.0);
	const double StartingAccel = Spec.MaxTractiveForceN / Spec.MassKg;
	const double SpeedAfterOneSecond = World.GetVehicle(Tram).GetState().Speed;
	TestTrue(TEXT("Accelerates at about full tractive effort from a stand"),
		SpeedAfterOneSecond > 0.9 * StartingAccel && SpeedAfterOneSecond <= StartingAccel);

	World.RequestControls(Tram, Controls(1.0, 0.0, ERailReverser::Reverse));
	TestTrue(TEXT("Reverser cannot move while running"),
		World.GetVehicle(Tram).GetState().Controls.Reverser == ERailReverser::Forward);

	World.RequestControls(Tram, Controls(1.0, 0.0, ERailReverser::Forward));
	RunFor(World, 120.0);
	const double TopSpeed = World.GetVehicle(Tram).GetState().Speed;
	TestTrue(TEXT("Reaches line speed"), TopSpeed > 0.95 * Spec.MaxSpeedMps);
	TestTrue(TEXT("Does not overspeed"), TopSpeed <= Spec.MaxSpeedMps + 0.05);
	TestTrue(TEXT("Has moved forward"), World.GetVehicle(Tram).GetState().Position.Distance > 1000.0);

	World.RequestControls(Tram, Controls(1.0, 0.5, ERailReverser::Forward));
	const double SpeedBefore = World.GetVehicle(Tram).GetState().Speed;
	RunFor(World, 1.0);
	TestTrue(TEXT("Braking cuts traction"), World.GetVehicle(Tram).GetState().Speed < SpeedBefore);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailVehicleBrakingTest, "OzRail.Core.Vehicle.Braking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailVehicleBrakingTest::RunTest(const FString& Parameters)
{
	const FRailVehicleSpec Spec;
	const double InitialSpeed = 15.0;

	FRailSimWorld World;
	const FRailEdgeId Edge = AddStraight(World.GetGraph(), 5000.0);
	const FRailVehicleId Tram = World.AddVehicle(Spec, StateAt(Edge, 100.0, InitialSpeed));
	World.RequestControls(Tram, Controls(0.0, 1.0, ERailReverser::Forward));
	RunFor(World, 30.0);

	const FRailVehicleState& State = World.GetVehicle(Tram).GetState();
	const double StoppingDistance = State.Position.Distance - 100.0;
	const double BrakeOnlyDistance = InitialSpeed * InitialSpeed / (2.0 * Spec.ServiceBrakeDecel);
	TestEqual(TEXT("Comes to a stand"), State.Speed, 0.0);
	TestTrue(TEXT("Stops a little short of the brake-only distance, thanks to resistance"),
		StoppingDistance < BrakeOnlyDistance && StoppingDistance > 0.9 * BrakeOnlyDistance);

	FRailSimWorld Emergency;
	const FRailEdgeId EmergencyEdge = AddStraight(Emergency.GetGraph(), 5000.0);
	const FRailVehicleId EmergencyTram = Emergency.AddVehicle(Spec, StateAt(EmergencyEdge, 100.0, InitialSpeed));
	FRailVehicleControls EmergencyControls = Controls(1.0, 0.0, ERailReverser::Forward);
	EmergencyControls.bEmergency = true;
	Emergency.RequestControls(EmergencyTram, EmergencyControls);
	RunFor(Emergency, 30.0);
	TestTrue(TEXT("Emergency brake stops shorter than service brake, even with power on"),
		Emergency.GetVehicle(EmergencyTram).GetState().Position.Distance - 100.0 < 0.6 * StoppingDistance);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailVehicleEndOfLineTest, "OzRail.Core.Vehicle.EndOfLine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailVehicleEndOfLineTest::RunTest(const FString& Parameters)
{
	FRailSimWorld World;
	const FRailEdgeId Edge = AddStraight(World.GetGraph(), 50.0);
	const FRailVehicleId Tram = World.AddVehicle(FRailVehicleSpec(), StateAt(Edge, 25.0));

	World.RequestControls(Tram, Controls(1.0, 0.0, ERailReverser::Reverse));
	RunFor(World, 30.0);

	// It stops when its trailing end, now leading, reaches the start: half its length short of it.
	const FRailVehicleState& State = World.GetVehicle(Tram).GetState();
	const double HalfLength = 0.5 * World.GetVehicle(Tram).GetSpec().LengthMetres;
	TestTrue(TEXT("Reversing runs until its end reaches the start of the line"), FMath::IsNearlyEqual(State.Position.Distance, HalfLength, 1e-6));
	TestEqual(TEXT("And stops there"), State.Speed, 0.0);

	World.RemoveVehicle(Tram);
	TestFalse(TEXT("Removed vehicles are gone"), World.IsValidVehicle(Tram));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailVehicleDoorsTest, "OzRail.Core.Vehicle.Doors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailVehicleDoorsTest::RunTest(const FString& Parameters)
{
	FRailVehicleSpec Spec;
	Spec.DoorOpenSeconds = 3.0;
	Spec.DoorCloseSeconds = 3.0;

	FRailSimWorld World;
	const FRailEdgeId Edge = AddStraight(World.GetGraph(), 5000.0);
	const FRailVehicleId Tram = World.AddVehicle(Spec, StateAt(Edge, 100.0, 10.0));
	const auto State = [&World, Tram]() -> const FRailVehicleState& { return World.GetVehicle(Tram).GetState(); };

	// Asking for doors while running does nothing.
	FRailVehicleControls Running = Controls(0.0, 0.0, ERailReverser::Forward);
	Running.bDoorsOpenRight = true;
	World.RequestControls(Tram, Running);
	RunFor(World, 1.0);
	TestEqual(TEXT("Doors stay shut while running"), State().DoorsRight, 0.0);

	// Stop, and the requested doors open over their opening time.
	FRailVehicleControls Stopping = Running;
	Stopping.Brake = 1.0;
	World.RequestControls(Tram, Stopping);
	RunFor(World, 15.0);
	TestEqual(TEXT("Stopped"), State().Speed, 0.0);
	TestTrue(TEXT("Requested side opens at a stand"), State().DoorsRight > 0.0);
	TestEqual(TEXT("Other side stays shut"), State().DoorsLeft, 0.0);

	FRailSimWorld Opening;
	const FRailEdgeId OpeningEdge = AddStraight(Opening.GetGraph(), 5000.0);
	const FRailVehicleId OpeningTram = Opening.AddVehicle(Spec, StateAt(OpeningEdge, 100.0));
	FRailVehicleControls OpenLeft = Controls(1.0, 0.0, ERailReverser::Forward);
	OpenLeft.bDoorsOpenLeft = true;
	Opening.RequestControls(OpeningTram, OpenLeft);
	RunFor(Opening, 1.5);
	const FRailVehicleState& Half = Opening.GetVehicle(OpeningTram).GetState();
	TestTrue(TEXT("Half open after half the opening time"), FMath::IsNearlyEqual(Half.DoorsLeft, 0.5, 0.02));
	RunFor(Opening, 5.0);
	TestEqual(TEXT("Fully open"), Opening.GetVehicle(OpeningTram).GetState().DoorsLeft, 1.0);
	TestEqual(TEXT("No traction with doors open, even at full power"), Opening.GetVehicle(OpeningTram).GetState().Speed, 0.0);

	// Close, and power takes the tram away once the doors are shut.
	FRailVehicleControls Close = OpenLeft;
	Close.bDoorsOpenLeft = false;
	Opening.RequestControls(OpeningTram, Close);
	RunFor(Opening, 2.0);
	TestTrue(TEXT("Still closing"), Opening.GetVehicle(OpeningTram).GetState().DoorsLeft > 0.0);
	TestEqual(TEXT("No traction until fully shut"), Opening.GetVehicle(OpeningTram).GetState().Speed, 0.0);
	RunFor(Opening, 3.0);
	TestEqual(TEXT("Shut"), Opening.GetVehicle(OpeningTram).GetState().DoorsLeft, 0.0);
	TestTrue(TEXT("Moves off once shut"), Opening.GetVehicle(OpeningTram).GetState().Speed > 0.0);

	return true;
}

#endif
