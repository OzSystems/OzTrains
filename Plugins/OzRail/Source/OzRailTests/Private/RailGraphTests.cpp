#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Track/RailGraph.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailGraphLocateTest, "OzRail.Core.Graph.Locate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailGraphLocateTest::RunTest(const FString& Parameters)
{
	// An L-shaped edge: 30 m east, then 40 m north. 70 m in total.
	FRailGraph Graph;
	const FRailNodeId Start = Graph.AddNode(FVector(0.0, 0.0, 0.0));
	const FRailNodeId End = Graph.AddNode(FVector(30.0, 40.0, 0.0));

	TArray<FVector> Corner;
	Corner.Add(FVector(30.0, 0.0, 0.0));
	const FRailEdgeId Edge = Graph.AddEdge(Start, End, Corner);

	TestTrue(TEXT("Edge length is 70 m"), FMath::IsNearlyEqual(Graph.GetEdge(Edge).Length(), 70.0, 1e-6));
	TestTrue(TEXT("Start node knows the edge"), Graph.GetNode(Start).Edges.Contains(Edge));
	TestTrue(TEXT("End node knows the edge"), Graph.GetNode(End).Edges.Contains(Edge));

	const auto LocateAt = [&Graph, Edge](double Distance)
	{
		FRailPosition Position;
		Position.Edge = Edge;
		Position.Distance = Distance;
		return Graph.Locate(Position);
	};

	TestTrue(TEXT("15 m is on the first leg"), LocateAt(15.0).Equals(FVector(15.0, 0.0, 0.0), 1e-6));
	TestTrue(TEXT("30 m is the corner"), LocateAt(30.0).Equals(FVector(30.0, 0.0, 0.0), 1e-6));
	TestTrue(TEXT("50 m is on the second leg"), LocateAt(50.0).Equals(FVector(30.0, 20.0, 0.0), 1e-6));
	TestTrue(TEXT("Before the start clamps to the start"), LocateAt(-5.0).Equals(FVector(0.0, 0.0, 0.0), 1e-6));
	TestTrue(TEXT("Past the end clamps to the end"), LocateAt(1000.0).Equals(FVector(30.0, 40.0, 0.0), 1e-6));

	return true;
}

#endif
