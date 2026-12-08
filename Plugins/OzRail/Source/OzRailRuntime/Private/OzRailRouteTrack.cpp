#include "OzRailRouteTrack.h"

#include "Dom/JsonObject.h"
#include "CollisionQueryParams.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "OzRailCoordinates.h"
#include "TimerManager.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "Scenery/OzHeightmap.h"
#include "Scenery/OzMeshBuilder.h"
#include "Scenery/OzRailScenery.h"
#include "UObject/ConstructorHelpers.h"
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

AOzRailRouteTrack::AOzRailRouteTrack()
{
}

void AOzRailRouteTrack::BeginPlay()
{
	Super::BeginPlay();
	if (bPhotoTiles)
	{
		GetWorldTimerManager().SetTimer(AlignTimer, this, &AOzRailRouteTrack::AlignPhotoTiles, 1.0f, true, 2.0f);
		if (!bCorridorOnly && SceneryBounds.bIsValid)
		{
			GetWorldTimerManager().SetTimer(HideTilesTimer, this, &AOzRailRouteTrack::HideTilesOverScenery, 0.2f, true, 0.2f);
		}
	}
}

void AOzRailRouteTrack::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(AlignTimer);
	GetWorldTimerManager().ClearTimer(HideTilesTimer);
	Super::EndPlay(EndPlayReason);
}

namespace
{
	bool IsClassNamed(const UObject* Object, const TCHAR* Name)
	{
		return Object != nullptr && Object->GetClass()->GetName().Contains(Name);
	}
}

void AOzRailRouteTrack::HideTilesOverScenery()
{
	// The scenery area in Unreal's frame (Y flips), and a little in from its edge so tiles
	// straddling it stay: better a sliver of overlap than a gap.
	const FBox2D Cut = SceneryBounds.ExpandBy(-10.0);
	const FVector A = OzRail::SimToUnreal(FVector(Cut.Min, 0.0));
	const FVector B = OzRail::SimToUnreal(FVector(Cut.Max, 0.0));
	const FBox2D Inside(FVector2D(FMath::Min(A.X, B.X), FMath::Min(A.Y, B.Y)), FVector2D(FMath::Max(A.X, B.X), FMath::Max(A.Y, B.Y)));

	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (!IsClassNamed(*It, TEXT("Cesium3DTileset")))
		{
			continue;
		}
		TArray<UPrimitiveComponent*> Pieces;
		It->GetComponents<UPrimitiveComponent>(Pieces);
		for (UPrimitiveComponent* Piece : Pieces)
		{
			const FBox Bounds = Piece->Bounds.GetBox();
			const bool bOverScenery = Bounds.IsValid && Inside.IsInside(FVector2D(Bounds.Min)) && Inside.IsInside(FVector2D(Bounds.Max));
			if (Piece->bHiddenInGame != bOverScenery)
			{
				Piece->SetHiddenInGame(bOverScenery);
				Piece->SetCollisionEnabled(bOverScenery ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
			}
		}
	}
}

void AOzRailRouteTrack::AlignPhotoTiles()
{
	constexpr int32 MaxAttempts = 240;
	constexpr double NearStationMetres = 160.0;
	constexpr double CloseEnoughMetres = 0.05;
	constexpr int32 SteadyChecks = 3;

	// The first tiles to arrive are coarse, hundreds of metres out; a reading this far from
	// the map's first guess is one of those.
	constexpr double MostPlausibleShift = 120.0;

	if (++AlignAttempts > MaxAttempts)
	{
		UE_LOG(LogOzRail, Warning, TEXT("%s: not enough photo tiles loaded around our area to line them up; left at the map's georeference height (is Cesium ion connected?)"), *GetName());
		GetWorldTimerManager().ClearTimer(AlignTimer);
		return;
	}

	AActor* Georeference = nullptr;
	AActor* Tileset = nullptr;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (Georeference == nullptr && IsClassNamed(*It, TEXT("CesiumGeoreference")))
		{
			Georeference = *It;
		}
		if (Tileset == nullptr && IsClassNamed(*It, TEXT("Cesium3DTileset")))
		{
			Tileset = *It;
		}
	}
	const FRailGraph* Graph = GetGraph();
	if (Georeference == nullptr || Tileset == nullptr || Graph == nullptr)
	{
		GetWorldTimerManager().ClearTimer(AlignTimer);
		return;
	}

	// Measure only once the tiles in view have finished loading at full detail.
	if (UFunction* GetLoadProgress = Tileset->FindFunction(TEXT("GetLoadProgress")))
	{
		struct { float ReturnValue = 0.0f; } Progress;
		Tileset->ProcessEvent(GetLoadProgress, &Progress);
		if (Progress.ReturnValue < 99.5f)
		{
			return;
		}
	}

	// Where to measure the tiles' ground, and the height ours has there. With our scenery cut
	// into them: a little past its edge, where the tiles are whole and loaded (the heightmap
	// stops at the edge and holds its edge heights out there), so their ground meets ours.
	// Otherwise: beside the track near the station.
	const double OurGroundAboveTrack = RailTopMetres - 0.01;
	TArray<FVector> Samples;
	if (!bCorridorOnly && SceneryBounds.bIsValid)
	{
		const FBox2D Ring = SceneryBounds.ExpandBy(10.0);
		const auto Add = [this, &Samples, OurGroundAboveTrack](double X, double Y)
		{
			Samples.Add(FVector(X, Y, GroundHeight(X, Y) + OurGroundAboveTrack));
		};
		for (double X = Ring.Min.X; X <= Ring.Max.X; X += 40.0)
		{
			Add(X, Ring.Min.Y);
			Add(X, Ring.Max.Y);
		}
		for (double Y = Ring.Min.Y; Y <= Ring.Max.Y; Y += 40.0)
		{
			Add(Ring.Min.X, Y);
			Add(Ring.Max.X, Y);
		}
	}
	else
	{
		for (FRailEdgeId EdgeId = FirstEdge; EdgeId < EndEdge; ++EdgeId)
		{
			const TArray<FVector>& Line = Graph->GetEdge(EdgeId).Centreline;
			for (int32 Index = 0; Index < Line.Num(); Index += 3)
			{
				if (FVector2D(Line[Index]).Size() <= NearStationMetres)
				{
					Samples.Add(Line[Index] + FVector(0.0, 0.0, OurGroundAboveTrack));
				}
			}
		}
	}

	// How far the tiles' ground is above ours at each sample.
	TArray<double> Offsets;
	FCollisionQueryParams Params(TEXT("OzAlignPhotoTiles"), true);
	{
		for (const FVector& At : Samples)
		{
			const FVector Top = OzRail::SimToUnreal(FVector(FVector2D(At), 300.0));
			const FVector Bottom = OzRail::SimToUnreal(FVector(FVector2D(At), -300.0));
			TArray<FHitResult> Hits;
			GetWorld()->LineTraceMultiByChannel(Hits, Top, Bottom, ECC_Visibility, Params);
			for (const FHitResult& Hit : Hits)
			{
				if (IsClassNamed(Hit.GetActor(), TEXT("Cesium3DTileset")))
				{
					Offsets.Add(OzRail::UnrealToSim(Hit.ImpactPoint).Z - At.Z);
					break;
				}
			}
		}
	}
	// Tiles out of view stay coarse (metres out) or are not loaded at all, so trust a reading
	// only once much of the ring has answered. (Over the sea many traces miss anyway: around
	// half is the most to expect.)
	if (Offsets.Num() < FMath::Max(5, Samples.Num() * 2 / 5))
	{
		return;
	}
	Offsets.Sort();
	const double Shift = Offsets[Offsets.Num() / 2];
	UE_LOG(LogOzRail, Verbose, TEXT("%s: tiles probe: %d of %d samples, median %.2f m, quartiles %.2f to %.2f"), *GetName(),
		Offsets.Num(), Samples.Num(), Shift, Offsets[Offsets.Num() / 4], Offsets[Offsets.Num() * 3 / 4]);

	const FDoubleProperty* HeightProperty = FindFProperty<FDoubleProperty>(Georeference->GetClass(), TEXT("OriginHeight"));
	UFunction* SetHeight = Georeference->FindFunction(TEXT("SetOriginHeight"));
	if (HeightProperty == nullptr || SetHeight == nullptr)
	{
		UE_LOG(LogOzRail, Warning, TEXT("%s: this Cesium georeference has no OriginHeight to adjust"), *GetName());
		GetWorldTimerManager().ClearTimer(AlignTimer);
		return;
	}
	const double Height = HeightProperty->GetPropertyValue_InContainer(Georeference);
	if (AlignFirstHeight == TNumericLimits<double>::Lowest())
	{
		AlignFirstHeight = Height;
	}
	if (FMath::Abs(Height + Shift - AlignFirstHeight) > MostPlausibleShift)
	{
		return; // Coarse tiles still; wait for the detailed ones.
	}
	if (FMath::Abs(Shift) < CloseEnoughMetres)
	{
		if (++AlignSteady >= SteadyChecks)
		{
			UE_LOG(LogOzRail, Log, TEXT("%s: photo tiles lined up: georeference origin height %.2f m (%d samples)"), *GetName(), Height, Offsets.Num());
			GetWorldTimerManager().ClearTimer(AlignTimer);
		}
		return;
	}
	AlignSteady = 0;

	// The tiles' ground is Shift metres above ours: put the origin that much higher.
	struct { double NewValue; } Args{ Height + Shift };
	Georeference->ProcessEvent(SetHeight, &Args);
	UE_LOG(LogOzRail, Log, TEXT("%s: photo tiles' ground was %.2f m off ours; georeference origin height %.2f -> %.2f m"),
		*GetName(), Shift, Height, Height + Shift);
}

void AOzRailRouteTrack::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AOzRailRouteTrack, Route, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AOzRailRouteTrack, StartPlatform, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AOzRailRouteTrack, bStartNorthbound, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AOzRailRouteTrack, bGroundPlane, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AOzRailRouteTrack, bScenery, COND_InitialOnly);
}

bool AOzRailRouteTrack::AddToGraph(FRailGraph& Graph)
{
	if (const TSharedPtr<FJsonObject> RouteJson = LoadJson(Route, TEXT("route.json")))
	{
		const TSharedPtr<FJsonObject>* Origin = nullptr;
		bHasOrigin = RouteJson->TryGetObjectField(TEXT("origin"), Origin)
			&& (*Origin)->TryGetNumberField(TEXT("lat"), OriginLatitude) && (*Origin)->TryGetNumberField(TEXT("lon"), OriginLongitude);
	}

	const TSharedPtr<FJsonObject> TrackJson = LoadJson(Route, TEXT("track_graph.json"));
	if (!TrackJson.IsValid())
	{
		return false;
	}

	// File node and edge ids to graph ids. The file lists them in id order.
	const FRailEdgeId FirstFileEdge = Graph.NumEdges();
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
		const FRailEdgeId Added = Graph.AddEdge(Nodes[static_cast<int32>(Edge->GetNumberField(TEXT("start")))], Nodes[static_cast<int32>(Edge->GetNumberField(TEXT("end")))], Points);
		double Limit = 0.0;
		if (Edge->TryGetNumberField(TEXT("maxspeed_kmh"), Limit) && Limit > 0.0)
		{
			SpeedLimits.Add(Added, static_cast<float>(Limit));
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* Buffers = nullptr;
	if (TrackJson->TryGetArrayField(TEXT("buffer_stops"), Buffers))
	{
		for (const TSharedPtr<FJsonValue>& Node : *Buffers)
		{
			const int32 FileNode = static_cast<int32>(Node->AsNumber());
			if (Nodes.IsValidIndex(FileNode))
			{
				BufferStopNodes.Add(Nodes[FileNode]);
			}
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* Visual = nullptr;
	if (TrackJson->TryGetArrayField(TEXT("visual_only"), Visual))
	{
		for (const TSharedPtr<FJsonValue>& Way : *Visual)
		{
			TArray<FVector>& Line = VisualTracks.AddDefaulted_GetRef();
			for (const TSharedPtr<FJsonValue>& Point : Way->AsObject()->GetArrayField(TEXT("points")))
			{
				Line.Add(ReadPoint(Point));
			}
		}
	}

	if (const TSharedPtr<FJsonObject> StopsJson = LoadJson(Route, TEXT("stops.json")))
	{
		for (const TSharedPtr<FJsonValue>& StopValue : StopsJson->GetArrayField(TEXT("stops")))
		{
			const TSharedPtr<FJsonObject> Stop = StopValue->AsObject();
			FPlatform& Platform = PlatformOutlines.AddDefaulted_GetRef();
			Platform.Name = Stop->GetStringField(TEXT("name"));
			Stop->TryGetStringField(TEXT("platform"), Platform.Number);
			const TSharedPtr<FJsonObject>* StopPoint = nullptr;
			if (Stop->TryGetObjectField(TEXT("stop"), StopPoint))
			{
				const FRailEdgeId Edge = FirstFileEdge + static_cast<int32>((*StopPoint)->GetNumberField(TEXT("edge")));
				if (Graph.IsValidEdge(Edge))
				{
					Platform.Stop.Edge = Edge;
					Platform.Stop.Distance = FMath::Clamp((*StopPoint)->GetNumberField(TEXT("distance")), 0.0, Graph.GetEdge(Edge).Length());
					Platform.bHasStop = true;
				}
			}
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

double AOzRailRouteTrack::GroundHeight(double X, double Y) const
{
	return Ground.IsValid() ? Ground->OnGrid(X, Y, OzRail::Scenery::TerrainStep) : 0.0;
}

void AOzRailRouteTrack::AddScenery()
{
	// The real ground, levelled under the track (rails, slab and the road they are set in
	// share the track's own smoothed heights). Wide enough that every terrain triangle a
	// rail crosses is levelled, so draped rails sit at exactly the track's height.
	Ground = MakeShared<FOzHeightmap>();
	if (Ground->Load(FPaths::Combine(FPaths::ProjectDir(), TEXT("Data"), TEXT("Processed"), Route)))
	{
		TArray<TArray<FVector>> Lines = VisualTracks;
		if (const FRailGraph* Graph = GetGraph(); Graph != nullptr && FirstEdge != INDEX_NONE)
		{
			for (FRailEdgeId EdgeId = FirstEdge; EdgeId < EndEdge; ++EdgeId)
			{
				Lines.Add(Graph->GetEdge(EdgeId).Centreline);
			}
		}
		const double Cell = Ground->GetSpacing() * OzRail::Scenery::TerrainStep;
		Ground->Flatten(Lines, 1.5 * Cell + 1.0, 16.0);
		UE_LOG(LogOzRail, Log, TEXT("%s: terrain %d x %d at %.1f m, levelled under %d lines of track"), *GetName(),
			Ground->GetWidth(), Ground->GetHeight(), Ground->GetSpacing(), Lines.Num());
	}
	else
	{
		Ground.Reset();
	}

	for (const FPlatform& Platform : PlatformOutlines)
	{
		if (Platform.Outline.Num() >= 3)
		{
			FOzRailPlatform Info;
			Platform.FitBox(Info.Centre, Info.Along, Info.Length, Info.Width);
			// "Burleigh Heads station, platform 1": the station is the part before the comma.
			Info.Station = Platform.Name;
			Info.Station.Split(TEXT(","), &Info.Station, nullptr);
			Info.Station.RemoveFromEnd(TEXT(" station"));
			Info.Number = Platform.Number;
			Info.Stop = Platform.Stop;
			Info.bHasStop = Platform.bHasStop;
			Info.BaseZ = GroundHeight(Info.Centre.X, Info.Centre.Y);
			AddPlatform(Info);
		}
	}

	// Real surroundings streamed in (Cesium photo tiles, by class name so this needs no plugin)
	// replace the ground and everything else scenery.json would build.
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->GetClass()->GetName().Contains(TEXT("Cesium3DTileset")))
		{
			bPhotoTiles = true;
			break;
		}
	}

	// The area scenery.json covers. With photo tiles they are cut away inside it (add_photo_tiles.py),
	// so the ground fills exactly that; without, the ground runs well past the track.
	SceneryJson = LoadJson(Route, TEXT("scenery.json"));
	SceneryBounds = FBox2D(ForceInit);
	const TArray<TSharedPtr<FJsonValue>>* Bounds = nullptr;
	if (SceneryJson.IsValid() && SceneryJson->TryGetArrayField(TEXT("bounds"), Bounds) && Bounds->Num() == 4)
	{
		SceneryBounds += FVector2D((*Bounds)[0]->AsNumber(), (*Bounds)[1]->AsNumber());
		SceneryBounds += FVector2D((*Bounds)[2]->AsNumber(), (*Bounds)[3]->AsNumber());
	}
	bCorridorOnly = bPhotoTiles && !SceneryBounds.bIsValid;

	// Road level, just under rail top, so street track shows only its railheads. With a
	// heightmap the scenery builds the real ground instead.
	const bool bFlatGround = bGroundPlane && !(Ground.IsValid() && bScenery);
	if (bFlatGround && bPhotoTiles && SceneryBounds.bIsValid)
	{
		SetGround(SceneryBounds.GetCenter(), SceneryBounds.GetSize(), RailTopMetres - 0.01);
	}
	else if (bFlatGround && !bPhotoTiles && TrackBounds.bIsValid)
	{
		const FVector2D Margin(300.0, 300.0);
		SetGround(TrackBounds.GetCenter(), TrackBounds.GetSize() + 2.0 * Margin, RailTopMetres - 0.01);
	}

	if (bScenery)
	{
		BuildScenery();
	}
}

void AOzRailRouteTrack::BuildScenery()
{
	const double Start = FPlatformTime::Seconds();

	OzRail::Scenery::FInputs Inputs;
	Inputs.Scenery = SceneryJson;
	Inputs.Platforms = GetPlatforms();
	Inputs.Graph = GetGraph();
	Inputs.FirstEdge = FirstEdge;
	Inputs.EndEdge = EndEdge;
	Inputs.VisualTracks = VisualTracks;
	Inputs.BufferStops = BufferStopNodes;
	Inputs.bCorridorOnly = bCorridorOnly;
	Inputs.Ground = Ground.Get();

	// Real trees and plants where their models have been imported (CC0, from Poly Haven):
	// each kind of procedural tree maps to a few models, picked by the tree's seed.
	struct FModelChoice { const TCHAR* Asset; float Weight; FFloatInterval Scale; };
	const TMap<FString, TArray<FModelChoice>> Choices =
	{
		// Scaled to Gold Coast street-tree sizes: the jacaranda model is a 19.5 m giant, the
		// "island" trees 2.6 to 5 m saplings; street trees here are mostly 8 to 13 m.
		{ TEXT("broadleaf"), {
			{ TEXT("jacaranda_tree"), 0.2f, FFloatInterval(0.45f, 0.65f) },
			{ TEXT("island_tree_01"), 0.3f, FFloatInterval(1.6f, 2.2f) },
			{ TEXT("island_tree_02"), 0.25f, FFloatInterval(2.2f, 3.0f) },
			{ TEXT("island_tree_03"), 0.25f, FFloatInterval(3.0f, 4.0f) } } },
		{ TEXT("shrub"), {
			{ TEXT("shrub_01"), 0.4f, FFloatInterval(0.8f, 1.3f) },
			{ TEXT("shrub_02"), 0.3f, FFloatInterval(0.8f, 1.2f) },
			{ TEXT("shrub_04"), 0.3f, FFloatInterval(0.8f, 1.3f) } } },
	};
	TMap<FString, UHierarchicalInstancedStaticMeshComponent*> ByAsset;
	const auto ComponentFor = [this, &ByAsset](const TCHAR* Asset) -> UHierarchicalInstancedStaticMeshComponent*
	{
		if (UHierarchicalInstancedStaticMeshComponent** Found = ByAsset.Find(Asset))
		{
			return *Found;
		}
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr,
			*FString::Printf(TEXT("/Game/OzTrains/Environment/Vegetation/%s/SM_%s.SM_%s"), Asset, Asset, Asset), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UHierarchicalInstancedStaticMeshComponent* Component = nullptr;
		if (Mesh != nullptr)
		{
			Component = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, FName(FString::Printf(TEXT("Vegetation_%s"), Asset)));
			Component->SetupAttachment(RootComponent);
			Component->SetUsingAbsoluteLocation(true);
			Component->SetUsingAbsoluteRotation(true);
			Component->SetUsingAbsoluteScale(true);
			Component->SetStaticMesh(Mesh);
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Component->RegisterComponent();
			Vegetation.Add(Component);
		}
		ByAsset.Add(Asset, Component);
		return Component;
	};
	Inputs.PlaceModel = [&Choices, &ComponentFor](const FString& Kind, const FVector& Foot, uint32 Seed)
	{
		const TArray<FModelChoice>* Options = Choices.Find(Kind);
		if (Options == nullptr)
		{
			return false;
		}
		FRandomStream Random(static_cast<int32>(Seed));
		float Pick = Random.FRand();
		const FModelChoice* Choice = &Options->Last();
		for (const FModelChoice& Option : *Options)
		{
			if ((Pick -= Option.Weight) <= 0.0f)
			{
				Choice = &Option;
				break;
			}
		}
		UHierarchicalInstancedStaticMeshComponent* Component = ComponentFor(Choice->Asset);
		if (Component == nullptr)
		{
			return false;
		}
		const float Scale = FMath::Lerp(Choice->Scale.Min, Choice->Scale.Max, Random.FRand());
		Component->AddInstance(FTransform(FRotator(0.0, Random.FRandRange(0.0, 360.0), 0.0), OzRail::SimToUnreal(Foot), FVector(Scale)), true);
		return true;
	};
	// Under photo tiles, the ground only where they are cut away.
	Inputs.TerrainBounds = bPhotoTiles ? SceneryBounds : FBox2D(ForceInit);

	FOzMeshBuilder Solid;
	FOzMeshBuilder Detail;
	OzRail::Scenery::Build(Inputs, Solid, Detail);

	UMaterialInterface* Material = SceneryMaterial.LoadSynchronous();
	if (Material == nullptr)
	{
		UE_LOG(LogOzRail, Warning, TEXT("%s: no scenery material at %s; run Tools/scripts/make_scenery_material.py"), *GetName(), *SceneryMaterial.ToString());
	}

	// Textured surfaces, from Tools/scripts/import_textures.py. Missing ones fall back to plain colour.
	const auto LoadSurface = [](const TCHAR* Name) -> UMaterialInterface*
	{
		return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/OzTrains/Environment/Surfaces/%s.%s"), Name, Name));
	};
	TArray<UMaterialInterface*> Surfaces;
	int32 Missing = 0;
	for (int32 Index = 0; Index < static_cast<int32>(EOzSurface::Count); ++Index)
	{
		const EOzSurface Surface = static_cast<EOzSurface>(Index);
		UMaterialInterface* Found = Surface == EOzSurface::Plain ? Material : LoadSurface(GetSurfaceMaterialName(Surface));
		Missing += Found == nullptr ? 1 : 0;
		Surfaces.Add(Found != nullptr ? Found : Material);
	}
	if (Missing > 0)
	{
		UE_LOG(LogOzRail, Warning, TEXT("%s: %d surface materials missing; run Tools/scripts/fetch_textures.py and import_textures.py"), *GetName(), Missing);
	}
	SetSurfaceMaterials(LoadSurface(TEXT("MI_GrassPlain")), LoadSurface(TEXT("MI_ConcretePlain")));

	// Drawn in the sim frame, fixed to the world like the track.
	const auto MakeMesh = [this, &Surfaces](const TCHAR* Name, const FOzMeshBuilder& Builder, bool bCollision)
	{
		UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this, Name);
		Mesh->SetupAttachment(RootComponent);
		Mesh->SetUsingAbsoluteLocation(true);
		Mesh->SetUsingAbsoluteRotation(true);
		Mesh->SetUsingAbsoluteScale(true);
		// Collision cooks in the background: done in place it holds the load up for 12 s or
		// more. Players start on the tram's own floor meanwhile, and anyone who steps off
		// and falls through before it is ready is put back aboard (AOzTrainsCharacter).
		Mesh->bUseAsyncCooking = true;
		Mesh->RegisterComponent();
		Builder.Flush(*Mesh, bCollision, [&Surfaces](EOzSurface Surface) { return Surfaces[static_cast<int32>(Surface)]; });
		Mesh->SetCollisionEnabled(bCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
		return Mesh;
	};
	SolidScenery = MakeMesh(TEXT("SolidScenery"), Solid, true);
	DetailScenery = MakeMesh(TEXT("DetailScenery"), Detail, false);

	int32 Plants = 0;
	for (const UHierarchicalInstancedStaticMeshComponent* Component : Vegetation)
	{
		Plants += Component->GetInstanceCount();
	}
	if (Plants > 0)
	{
		UE_LOG(LogOzRail, Log, TEXT("%s: %d trees and plants from %d models"), *GetName(), Plants, Vegetation.Num());
	}
	UE_LOG(LogOzRail, Log, TEXT("%s: scenery %s, %d + %d triangles in %.0f ms"), *GetName(),
		bCorridorOnly ? TEXT("for the corridor only (photo tiles in the map)") : (Inputs.Scenery.IsValid() ? TEXT("from scenery.json") : TEXT("(stations and overhead only)")),
		Solid.Num(), Detail.Num(),
		(FPlatformTime::Seconds() - Start) * 1000.0);
}

bool AOzRailRouteTrack::GetGeoOrigin(double& OutLatitude, double& OutLongitude) const
{
	OutLatitude = OriginLatitude;
	OutLongitude = OriginLongitude;
	return bHasOrigin;
}

float AOzRailRouteTrack::GetSpeedLimitKmh(FRailEdgeId Edge) const
{
	const float* Limit = SpeedLimits.Find(Edge);
	return Limit != nullptr ? *Limit : 0.0f;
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
