#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Track/RailGraph.h"
#include "World/RailSimWorld.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** Loads Data/Processed/<Route>/track_graph.json into Graph, as AOzRailRouteTrack does. File ids become graph ids. */
	bool LoadRouteGraph(const FString& Route, FRailGraph& Graph, TArray<int64>& OutEdgeWays)
	{
		const FString Path = FPaths::Combine(FPaths::ProjectDir(), TEXT("Data"), TEXT("Processed"), Route, TEXT("track_graph.json"));
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			return false;
		}
		const auto Point = [](const TSharedPtr<FJsonValue>& Value)
		{
			const TArray<TSharedPtr<FJsonValue>>& XYZ = Value->AsArray();
			return FVector(XYZ[0]->AsNumber(), XYZ[1]->AsNumber(), XYZ.Num() > 2 ? XYZ[2]->AsNumber() : 0.0);
		};
		for (const TSharedPtr<FJsonValue>& Node : Root->GetArrayField(TEXT("nodes")))
		{
			Graph.AddNode(Point(Node->AsObject()->GetField(TEXT("position"), EJson::Array)));
		}
		for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(TEXT("edges")))
		{
			const TSharedPtr<FJsonObject> Edge = Value->AsObject();
			TArray<FVector> Points;
			for (const TSharedPtr<FJsonValue>& P : Edge->GetArrayField(TEXT("points")))
			{
				Points.Add(Point(P));
			}
			Graph.AddEdge(static_cast<int32>(Edge->GetNumberField(TEXT("start"))), static_cast<int32>(Edge->GetNumberField(TEXT("end"))), Points);
			OutEdgeWays.Add(static_cast<int64>(Edge->GetNumberField(TEXT("osm_way"))));
		}
		return true;
	}

	/** Runs until Done says so or Seconds pass. Returns whether Done was met. */
	template <typename FDone>
	bool RunUntil(FRailSimWorld& World, double Seconds, FDone Done)
	{
		for (int32 Step = 0; Step < FMath::RoundToInt32(Seconds / FRailSimWorld::StepSeconds); ++Step)
		{
			World.Advance(FRailSimWorld::StepSeconds);
			if (Done())
			{
				return true;
			}
		}
		return false;
	}

	FRailVehicleControls Drive(ERailReverser Reverser, double Power)
	{
		FRailVehicleControls Controls;
		Controls.Reverser = Reverser;
		Controls.Power = Power;
		Controls.Brake = 0.0;
		return Controls;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailRouteBurleighTerminusTest, "OzRail.Route.GLink.TerminusCrossover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailRouteBurleighTerminusTest::RunTest(const FString& Parameters)
{
	// The OSM ways of the two crossovers south of Burleigh Heads (see Data/Processed/glink).
	constexpr int64 CrossoverWays[] = { 1556357218, 1556357219 };

	FRailSimWorld World;
	TArray<int64> EdgeWays;
	if (!LoadRouteGraph(TEXT("glink"), World.GetGraph(), EdgeWays))
	{
		AddWarning(TEXT("No Data/Processed/glink/track_graph.json: run Tools/pipeline/osm/build_glink.py"));
		return true;
	}
	const FRailGraph& Graph = World.GetGraph();

	// Platform 1 is the west face of the island, at the station's origin; the
	// west track passes it about 4.5 m west of the origin. Start there, facing north.
	FRailVehicleState Start;
	double Best = TNumericLimits<double>::Max();
	for (FRailEdgeId Edge = 0; Edge < Graph.NumEdges(); ++Edge)
	{
		const FRailEdge& E = Graph.GetEdge(Edge);
		for (double D = 0.0; D <= E.Length(); D += 1.0)
		{
			FRailPosition P;
			P.Edge = Edge;
			P.Distance = D;
			const double Gap = FVector::Dist(Graph.Locate(P), FVector(-4.5, 0.0, 0.0));
			if (Gap < Best)
			{
				Best = Gap;
				Start.Position = P;
			}
		}
	}
	TestTrue(TEXT("The west track passes platform 1"), Best < 1.5);
	Start.Facing = Graph.Tangent(Start.Position).Y > 0.0 ? 1 : -1;
	const FRailVehicleId Tram = World.AddVehicle(FRailVehicleSpec(), Start);
	const auto State = [&]() -> const FRailVehicleState& { return World.GetVehicle(Tram).GetState(); };
	const auto Where = [&]() { return Graph.Locate(State().Position); };

	// Backing out south, the first facing points are where the crossover leaves the west track.
	FRailNodeId Points = INDEX_NONE;
	double Distance = 0.0;
	const int8 South = static_cast<int8>(-Start.Facing);
	TestTrue(TEXT("Facing points ahead going south"), Graph.FindFacingPointsAhead(Start.Position, South, 300.0, Points, Distance));
	FRailPoints Turnout;
	TestTrue(TEXT("They are points"), Graph.GetPoints(Points, Turnout));
	TestTrue(TEXT("Their diverging way is a crossover"), EdgeWays.IsValidIndex(Turnout.Reverse) && (EdgeWays[Turnout.Reverse] == CrossoverWays[0] || EdgeWays[Turnout.Reverse] == CrossoverWays[1]));
	TestTrue(TEXT("Set for the crossover"), World.RequestPoints(Points, true));

	// Reverse out: over the crossover, across the diamond, onto the east tail track to its buffer stop.
	World.RequestControls(Tram, Drive(ERailReverser::Reverse, 0.3));
	bool bCrossed = false;
	const bool bStopped = RunUntil(World, 240.0, [&]()
	{
		const FRailEdgeId Edge = State().Position.Edge;
		bCrossed |= EdgeWays[Edge] == CrossoverWays[0] || EdgeWays[Edge] == CrossoverWays[1];
		return bCrossed && State().Speed == 0.0;
	});
	TestTrue(TEXT("The tram ran over a crossover"), bCrossed);
	TestTrue(TEXT("And came to a stand"), bStopped);
	TestFalse(TEXT("Not on a crossover any more"), EdgeWays[State().Position.Edge] == CrossoverWays[0] || EdgeWays[State().Position.Edge] == CrossoverWays[1]);
	TestTrue(TEXT("On the east track now, beyond the crossovers"), Where().X > 30.0 && Where().Y < -95.0);
	TestTrue(TEXT("Stopped short of the buffer stop by half its length"),
		FMath::IsNearlyEqual(Graph.DistanceToLineEnd(State().Position, static_cast<int8>(State().Facing * -1), 1000.0), 0.5 * World.GetVehicle(Tram).GetSpec().LengthMetres, 0.05));

	// Then forward, north, back past the crossovers on the east track into platform 2.
	FRailVehicleControls Stop;
	Stop.Reverser = ERailReverser::Neutral;
	Stop.Brake = 1.0;
	World.RequestControls(Tram, Stop);
	World.RequestControls(Tram, Drive(ERailReverser::Forward, 0.3));
	const bool bAtPlatform = RunUntil(World, 120.0, [&]() { return Where().Y > 0.0; });
	TestTrue(TEXT("The tram ran north to the platform"), bAtPlatform);
	TestTrue(TEXT("On the east track: platform 2"), Where().X > 1.5);
	return true;
}

#endif
