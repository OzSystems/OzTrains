#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Track/RailGraph.h"
#include "World/RailSimWorld.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/**
	 * A turnout: a common leg 100 m long running east to the points, then
	 * straight on east for 100 m (normal) or curving off to the north, the
	 * driver's left (reverse).
	 */
	struct FTurnout
	{
		FRailNodeId Points = INDEX_NONE;
		FRailEdgeId Common = INDEX_NONE;
		FRailEdgeId Straight = INDEX_NONE;
		FRailEdgeId Diverging = INDEX_NONE;

		explicit FTurnout(FRailGraph& Graph)
		{
			const FRailNodeId West = Graph.AddNode(FVector(-100.0, 0.0, 0.0));
			Points = Graph.AddNode(FVector::ZeroVector);
			const FRailNodeId East = Graph.AddNode(FVector(100.0, 0.0, 0.0));
			const FRailNodeId North = Graph.AddNode(FVector(100.0, 10.0, 0.0));
			Common = Graph.AddEdge(West, Points);
			Straight = Graph.AddEdge(Points, East);
			const TArray<FVector> Curve = { FVector(20.0, 0.4, 0.0), FVector(40.0, 1.6, 0.0), FVector(60.0, 3.6, 0.0), FVector(80.0, 6.4, 0.0) };
			Diverging = Graph.AddEdge(Points, North, Curve);
		}
	};

	FRailPosition At(FRailEdgeId Edge, double Distance)
	{
		FRailPosition Position;
		Position.Edge = Edge;
		Position.Distance = Distance;
		return Position;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailGraphPointsTest, "OzRail.Core.Graph.Points",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailGraphPointsTest::RunTest(const FString& Parameters)
{
	FRailGraph Graph;
	const FTurnout Turnout(Graph);

	FRailPoints Points;
	TestTrue(TEXT("The node where the track divides is points"), Graph.GetPoints(Turnout.Points, Points));
	TestEqual(TEXT("The common leg is the one running the other way"), Points.Common, Turnout.Common);
	TestEqual(TEXT("Normal is straight on"), Points.Normal, Turnout.Straight);
	TestEqual(TEXT("Reverse is the curve"), Points.Reverse, Turnout.Diverging);
	TestTrue(TEXT("The curve leaves to the left"), Points.ReverseSide == 1);
	TestFalse(TEXT("Points start normal"), Graph.IsPointsReversed(Turnout.Points));
	TestFalse(TEXT("A plain node is not points"), Graph.SetPoints(Graph.GetEdge(Turnout.Common).StartNode, true));

	// Facing moves go the way the points are set.
	FRailPosition Position = At(Turnout.Common, 90.0);
	int8 Facing = 1;
	TestTrue(TEXT("Facing move, normal"), Graph.Move(Position, Facing, 30.0));
	TestEqual(TEXT("Normal leads straight on"), Position.Edge, Turnout.Straight);
	TestTrue(TEXT("20 m past the points"), FMath::IsNearlyEqual(Position.Distance, 20.0, 1e-6));

	TestTrue(TEXT("Points can be set reverse"), Graph.SetPoints(Turnout.Points, true));
	TestTrue(TEXT("And say so"), Graph.IsPointsReversed(Turnout.Points));
	Position = At(Turnout.Common, 90.0);
	Facing = 1;
	TestTrue(TEXT("Facing move, reverse"), Graph.Move(Position, Facing, 30.0));
	TestEqual(TEXT("Reverse leads onto the curve"), Position.Edge, Turnout.Diverging);
	TestTrue(TEXT("20 m along it"), FMath::IsNearlyEqual(Position.Distance, 20.0, 1e-6));

	// Trailing moves go onto the common leg however the points lie.
	Graph.SetPoints(Turnout.Points, false);
	Position = At(Turnout.Diverging, 10.0);
	Facing = -1;
	TestTrue(TEXT("Trailing move off the curve with points set against it"), Graph.Move(Position, Facing, 30.0));
	TestEqual(TEXT("Trailing leads onto the common leg"), Position.Edge, Turnout.Common);
	TestTrue(TEXT("80 m along it"), FMath::IsNearlyEqual(Position.Distance, 80.0, 1e-6));
	TestTrue(TEXT("Still travelling away from the points"), Facing == -1);

	// Looking ahead.
	FRailNodeId Found = INDEX_NONE;
	double Distance = 0.0;
	TestTrue(TEXT("Points ahead are found facing"), Graph.FindFacingPointsAhead(At(Turnout.Common, 50.0), 1, 500.0, Found, Distance));
	TestEqual(TEXT("They are the turnout"), Found, Turnout.Points);
	TestTrue(TEXT("50 m ahead"), FMath::IsNearlyEqual(Distance, 50.0, 1e-6));
	TestFalse(TEXT("Points met trailing are not facing points"), Graph.FindFacingPointsAhead(At(Turnout.Straight, 50.0), -1, 500.0, Found, Distance));
	TestFalse(TEXT("Points beyond the range are not found"), Graph.FindFacingPointsAhead(At(Turnout.Common, 50.0), 1, 40.0, Found, Distance));

	TestTrue(TEXT("Room to the line's end follows the points (normal)"),
		FMath::IsNearlyEqual(Graph.DistanceToLineEnd(At(Turnout.Common, 50.0), 1, 1000.0), 150.0, 1e-6));
	Graph.SetPoints(Turnout.Points, true);
	TestTrue(TEXT("Room to the line's end follows the points (reverse)"),
		FMath::IsNearlyEqual(Graph.DistanceToLineEnd(At(Turnout.Common, 50.0), 1, 1000.0), 50.0 + Graph.GetEdge(Turnout.Diverging).Length(), 1e-6));
	TestTrue(TEXT("Room is capped at the limit"), FMath::IsNearlyEqual(Graph.DistanceToLineEnd(At(Turnout.Common, 50.0), 1, 70.0), 70.0, 1e-6));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailGraphDiamondTest, "OzRail.Core.Graph.Diamond",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailGraphDiamondTest::RunTest(const FString& Parameters)
{
	// Two tracks crossing at 30 degrees, as in a scissors crossover.
	FRailGraph Graph;
	const FRailNodeId Crossing = Graph.AddNode(FVector::ZeroVector);
	const FVector Slant(FMath::Cos(UE_PI / 6.0), FMath::Sin(UE_PI / 6.0), 0.0);
	const FRailEdgeId West = Graph.AddEdge(Graph.AddNode(FVector(-50.0, 0.0, 0.0)), Crossing);
	const FRailEdgeId East = Graph.AddEdge(Crossing, Graph.AddNode(FVector(50.0, 0.0, 0.0)));
	const FRailEdgeId SouthWest = Graph.AddEdge(Graph.AddNode(-50.0 * Slant), Crossing);
	const FRailEdgeId NorthEast = Graph.AddEdge(Crossing, Graph.AddNode(50.0 * Slant));

	FRailPoints Points;
	TestFalse(TEXT("A diamond is not points"), Graph.GetPoints(Crossing, Points));

	FRailPosition Position = At(West, 45.0);
	int8 Facing = 1;
	TestTrue(TEXT("Across the diamond one way"), Graph.Move(Position, Facing, 10.0));
	TestEqual(TEXT("Straight on to the east"), Position.Edge, East);
	TestTrue(TEXT("5 m past the crossing"), FMath::IsNearlyEqual(Position.Distance, 5.0, 1e-6));

	Position = At(SouthWest, 45.0);
	Facing = 1;
	TestTrue(TEXT("Across the diamond the other way"), Graph.Move(Position, Facing, 10.0));
	TestEqual(TEXT("Straight on to the north east"), Position.Edge, NorthEast);

	FRailNodeId Found = INDEX_NONE;
	double Distance = 0.0;
	TestFalse(TEXT("A diamond has no points to set"), Graph.FindFacingPointsAhead(At(West, 10.0), 1, 500.0, Found, Distance));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailSimWorldPointsTest, "OzRail.Core.World.Points",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailSimWorldPointsTest::RunTest(const FString& Parameters)
{
	FRailSimWorld World;
	const FTurnout Turnout(World.GetGraph());

	// A tram standing over the points locks them.
	FRailVehicleState Standing;
	Standing.Position = At(Turnout.Common, 95.0);
	const FRailVehicleId Tram = World.AddVehicle(FRailVehicleSpec(), Standing);
	TestTrue(TEXT("The tram stands on the points"), World.IsPointsOccupied(Turnout.Points));
	TestFalse(TEXT("Points under a tram cannot be thrown"), World.RequestPoints(Turnout.Points, true));
	TestFalse(TEXT("And stay normal"), World.GetGraph().IsPointsReversed(Turnout.Points));
	TestTrue(TEXT("Asking for how they already lie is fine"), World.RequestPoints(Turnout.Points, false));
	World.RemoveVehicle(Tram);

	// Clear of trams they can be thrown, and a tram then takes the curve.
	TestTrue(TEXT("Clear points can be thrown"), World.RequestPoints(Turnout.Points, true));
	TestFalse(TEXT("Not points: refused"), World.RequestPoints(World.GetGraph().GetEdge(Turnout.Common).StartNode, true));

	FRailVehicleState Approaching;
	Approaching.Position = At(Turnout.Common, 30.0);
	const FRailVehicleId Runner = World.AddVehicle(FRailVehicleSpec(), Approaching);
	FRailVehicleControls Drive;
	Drive.Power = 0.5;
	Drive.Brake = 0.0;
	Drive.Reverser = ERailReverser::Forward;
	World.RequestControls(Runner, Drive);
	for (int32 Step = 0; Step < FMath::RoundToInt32(40.0 / FRailSimWorld::StepSeconds); ++Step)
	{
		World.Advance(FRailSimWorld::StepSeconds);
	}

	const FRailVehicleState& State = World.GetVehicle(Runner).GetState();
	TestEqual(TEXT("The tram went the way the points were set"), State.Position.Edge, Turnout.Diverging);
	const double Expected = World.GetGraph().GetEdge(Turnout.Diverging).Length() - 0.5 * World.GetVehicle(Runner).GetSpec().LengthMetres;
	TestTrue(TEXT("And stopped with its front at the end of that line"), FMath::IsNearlyEqual(State.Position.Distance, Expected, 1e-3));
	TestEqual(TEXT("Stopped"), State.Speed, 0.0);
	return true;
}

#endif
