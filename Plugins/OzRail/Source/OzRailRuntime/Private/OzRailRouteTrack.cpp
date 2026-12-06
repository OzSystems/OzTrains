#include "OzRailRouteTrack.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/UnrealNetwork.h"
#include "OzRailLog.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	TSharedPtr<FJsonObject> LoadJson(const FString& Route, const FString& File)
	{
		const FString Path = FPaths::Combine(FPaths::ProjectDir(), TEXT("Data"), TEXT("Processed"), Route, File);
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			UE_LOG(LogOzRail, Warning, TEXT("Could not read %s"), *Path);
			return nullptr;
		}
		return Root;
	}

	FVector ReadPoint(const TSharedPtr<FJsonValue>& Value)
	{
		const TArray<TSharedPtr<FJsonValue>>& Xyz = Value->AsArray();
		return FVector(Xyz[0]->AsNumber(), Xyz[1]->AsNumber(), Xyz.Num() > 2 ? Xyz[2]->AsNumber() : 0.0);
	}
}

void AOzRailRouteTrack::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AOzRailRouteTrack, Route, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AOzRailRouteTrack, StartPlatform, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AOzRailRouteTrack, bStartNorthbound, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AOzRailRouteTrack, bGroundPlane, COND_InitialOnly);
}

bool AOzRailRouteTrack::AddToGraph(FRailGraph& Graph)
{
	const TSharedPtr<FJsonObject> TrackJson = LoadJson(Route, TEXT("track_graph.json"));
	if (!TrackJson.IsValid())
	{
		return false;
	}

	// File node ids to graph node ids. The file lists them in id order.
	TArray<FRailNodeId> Nodes;
	for (const TSharedPtr<FJsonValue>& Node : TrackJson->GetArrayField(TEXT("nodes")))
	{
		const FVector Position = ReadPoint(Node->AsObject()->GetField(TEXT("position"), EJson::Array));
		Nodes.Add(Graph.AddNode(Position));
		TrackBounds += FVector2D(Position);
	}

	for (const TSharedPtr<FJsonValue>& EdgeValue : TrackJson->GetArrayField(TEXT("edges")))
	{
		const TSharedPtr<FJsonObject> Edge = EdgeValue->AsObject();
		TArray<FVector> Points;
		for (const TSharedPtr<FJsonValue>& Point : Edge->GetArrayField(TEXT("points")))
		{
			Points.Add(ReadPoint(Point));
		}
		Graph.AddEdge(Nodes[static_cast<int32>(Edge->GetNumberField(TEXT("start")))], Nodes[static_cast<int32>(Edge->GetNumberField(TEXT("end")))], Points);
	}

	if (const TSharedPtr<FJsonObject> StopsJson = LoadJson(Route, TEXT("stops.json")))
	{
		for (const TSharedPtr<FJsonValue>& StopValue : StopsJson->GetArrayField(TEXT("stops")))
		{
			const TSharedPtr<FJsonObject> Stop = StopValue->AsObject();
			FPlatform& Platform = PlatformOutlines.AddDefaulted_GetRef();
			Platform.Name = Stop->GetStringField(TEXT("name"));
			for (const TSharedPtr<FJsonValue>& Point : Stop->GetArrayField(TEXT("outline")))
			{
				Platform.Outline.Add(FVector2D(ReadPoint(Point)));
			}
		}
	}

	UE_LOG(LogOzRail, Log, TEXT("%s: route %s, %d nodes, %d edges, %d platforms"), *GetName(), *Route, Nodes.Num(),
		Graph.NumEdges(), PlatformOutlines.Num());
	return true;
}

void AOzRailRouteTrack::FPlatform::FitBox(FVector2D& OutCentre, FVector2D& OutAlong, double& OutLength, double& OutWidth) const
{
	FVector2D Centre = FVector2D::ZeroVector;
	for (const FVector2D& Point : Outline)
	{
		Centre += Point;
	}
	Centre /= FMath::Max(Outline.Num(), 1);

	// Principal axis of the outline's points.
	double Sxx = 0.0, Syy = 0.0, Sxy = 0.0;
	for (const FVector2D& Point : Outline)
	{
		const FVector2D D = Point - Centre;
		Sxx += D.X * D.X;
		Syy += D.Y * D.Y;
		Sxy += D.X * D.Y;
	}
	const double Angle = 0.5 * FMath::Atan2(2.0 * Sxy, Sxx - Syy);
	const FVector2D Along(FMath::Cos(Angle), FMath::Sin(Angle));
	const FVector2D Across(-Along.Y, Along.X);

	double MinAlong = TNumericLimits<double>::Max(), MaxAlong = TNumericLimits<double>::Lowest();
	double MinAcross = MinAlong, MaxAcross = MaxAlong;
	for (const FVector2D& Point : Outline)
	{
		const FVector2D D = Point - Centre;
		MinAlong = FMath::Min(MinAlong, D.Dot(Along));
		MaxAlong = FMath::Max(MaxAlong, D.Dot(Along));
		MinAcross = FMath::Min(MinAcross, D.Dot(Across));
		MaxAcross = FMath::Max(MaxAcross, D.Dot(Across));
	}
	OutCentre = Centre + Along * (0.5 * (MinAlong + MaxAlong)) + Across * (0.5 * (MinAcross + MaxAcross));
	OutAlong = Along;
	OutLength = MaxAlong - MinAlong;
	OutWidth = MaxAcross - MinAcross;
}

void AOzRailRouteTrack::AddScenery()
{
	for (const FPlatform& Platform : PlatformOutlines)
	{
		if (Platform.Outline.Num() >= 3)
		{
			FVector2D Centre, Along;
			double Length, Width;
			Platform.FitBox(Centre, Along, Length, Width);
			AddPlatform(Centre, Along, Length, Width);
		}
	}

	// Road level, just under rail top, so street track shows only its railheads.
	if (bGroundPlane && TrackBounds.bIsValid)
	{
		const FVector2D Margin(300.0, 300.0);
		SetGround(TrackBounds.GetCenter(), TrackBounds.GetSize() + 2.0 * Margin, RailTopMetres - 0.01);
	}
}

bool AOzRailRouteTrack::GetStartPosition(FRailPosition& OutPosition, int8& OutFacing) const
{
	const FRailGraph* Graph = GetGraph();
	const FPlatform* Platform = PlatformOutlines.FindByPredicate([this](const FPlatform& P) { return P.Name == StartPlatform; });
	if (Graph == nullptr || Platform == nullptr || FirstEdge == INDEX_NONE)
	{
		UE_LOG(LogOzRail, Warning, TEXT("%s: no start platform \"%s\""), *GetName(), *StartPlatform);
		return false;
	}

	FVector2D Centre, Along;
	double Length, Width;
	Platform->FitBox(Centre, Along, Length, Width);

	// The nearest point on this actor's track to the platform's middle.
	double Best = TNumericLimits<double>::Max();
	for (FRailEdgeId EdgeId = FirstEdge; EdgeId < EndEdge; ++EdgeId)
	{
		const FRailEdge& Edge = Graph->GetEdge(EdgeId);
		for (int32 Index = 1; Index < Edge.Centreline.Num(); ++Index)
		{
			const FVector2D A(Edge.Centreline[Index - 1]);
			const FVector2D B(Edge.Centreline[Index]);
			const double SegmentLength = FVector2D::Distance(A, B);
			const double T = SegmentLength > 0.0 ? FMath::Clamp((Centre - A).Dot(B - A) / (SegmentLength * SegmentLength), 0.0, 1.0) : 0.0;
			const double Distance = FVector2D::Distance(A + (B - A) * T, Centre);
			if (Distance < Best)
			{
				Best = Distance;
				OutPosition.Edge = EdgeId;
				OutPosition.Distance = Edge.CumulativeLength[Index - 1] + SegmentLength * T;
			}
		}
	}

	const bool bEdgeRunsNorth = Graph->Tangent(OutPosition).Y > 0.0;
	OutFacing = bEdgeRunsNorth == bStartNorthbound ? 1 : -1;
	return true;
}
