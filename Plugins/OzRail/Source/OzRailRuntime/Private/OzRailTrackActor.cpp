#include "OzRailTrackActor.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "OzRailCoordinates.h"
#include "OzRailLog.h"
#include "OzRailWorldSubsystem.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// Standard gauge, and rough sizes for placeholder rails and sleepers. Metres.
	// Sleepers sit from the centreline up; rails on top of them.
	constexpr double RailGauge = 1.435;
	constexpr double SleeperSpacing = 0.7;
	constexpr double RailHeight = 0.15;
	constexpr double SleeperHeight = AOzRailTrackActor::RailTopMetres - RailHeight;

	/** The engine's basic cube is 1 m on each side, so its scale is its size in metres. */
	FTransform BoxTransform(const FVector& SimCentre, const FVector& SimDirection, const FVector& SizeMetres)
	{
		return FTransform(
			OzRail::SimDirectionToUnreal(SimDirection).Rotation(),
			OzRail::SimToUnreal(SimCentre),
			SizeMetres);
	}

	void Tint(UMeshComponent* Mesh, const FLinearColor& Colour)
	{
		if (UMaterialInterface* Base = Mesh->GetMaterial(0))
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, Mesh);
			Material->SetVectorParameterValue(TEXT("Color"), Colour);
			Mesh->SetMaterial(0, Material);
		}
	}
}

AOzRailTrackActor::AOzRailTrackActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneMesh(TEXT("/Engine/BasicShapes/Plane.Plane"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	// The track is drawn in the sim's frame, which is fixed to the world, so
	// these ignore wherever the actor itself is put.
	const auto Setup = [this](UStaticMeshComponent* Component, bool bCollides)
	{
		Component->SetupAttachment(RootComponent);
		Component->SetStaticMesh(CubeMesh.Object);
		Component->SetMaterial(0, ShapeMaterial.Object);
		Component->SetUsingAbsoluteLocation(true);
		Component->SetUsingAbsoluteRotation(true);
		Component->SetUsingAbsoluteScale(true);
		if (!bCollides)
		{
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	};

	Ground = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Ground"));
	Setup(Ground, true);
	Ground->SetStaticMesh(PlaneMesh.Object);
	Ground->SetVisibility(false);
	Ground->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	Rails = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Rails"));
	Setup(Rails, false);

	Sleepers = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Sleepers"));
	Setup(Sleepers, false);

	PlatformBoxes = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Platforms"));
	Setup(PlatformBoxes, true);
}

void AOzRailTrackActor::BeginPlay()
{
	Super::BeginPlay();
	EnsureBuilt();
}

void AOzRailTrackActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AOzRailTrackActor, ReversedPoints);
}

bool AOzRailTrackActor::RequestPoints(FRailNodeId Node, bool bReverse)
{
	UOzRailWorldSubsystem* Rail = GetWorld() ? GetWorld()->GetSubsystem<UOzRailWorldSubsystem>() : nullptr;
	if (!HasAuthority() || Rail == nullptr || !OwnsNode(Node))
	{
		return false;
	}
	if (!Rail->GetSim().RequestPoints(Node, bReverse))
	{
		UE_LOG(LogOzRail, Log, TEXT("%s: points at node %d not thrown: a train is standing on them"), *GetName(), Node);
		return false;
	}

	ReversedPoints.Reset();
	for (const FRailNodeId Reversed : Rail->GetSim().GetGraph().GetReversedPoints())
	{
		if (OwnsNode(Reversed))
		{
			ReversedPoints.Add(Reversed);
		}
	}
	ReversedPoints.Sort();
	UE_LOG(LogOzRail, Log, TEXT("%s: points at node %d set %s"), *GetName(), Node, bReverse ? TEXT("reverse") : TEXT("normal"));
	return true;
}

AOzRailTrackActor* AOzRailTrackActor::FindOwnerOfNode(const UWorld* World, FRailNodeId Node)
{
	if (World != nullptr)
	{
		for (TActorIterator<AOzRailTrackActor> It(World); It; ++It)
		{
			if (It->OwnsNode(Node))
			{
				return *It;
			}
		}
	}
	return nullptr;
}

void AOzRailTrackActor::OnRep_ReversedPoints()
{
	ApplyReversedPoints();
}

void AOzRailTrackActor::ApplyReversedPoints()
{
	UOzRailWorldSubsystem* Rail = GetWorld() ? GetWorld()->GetSubsystem<UOzRailWorldSubsystem>() : nullptr;
	if (Rail == nullptr || FirstNode == INDEX_NONE || HasAuthority())
	{
		return; // The host's graph is where ReversedPoints comes from.
	}
	FRailGraph& Graph = Rail->GetSim().GetGraph();
	for (FRailNodeId Node = FirstNode; Node < EndNode; ++Node)
	{
		Graph.SetPoints(Node, ReversedPoints.Contains(Node));
	}
}

const FRailGraph* AOzRailTrackActor::GetGraph() const
{
	const UOzRailWorldSubsystem* Rail = GetWorld() ? GetWorld()->GetSubsystem<UOzRailWorldSubsystem>() : nullptr;
	return Rail ? &Rail->GetSim().GetGraph() : nullptr;
}

bool AOzRailTrackActor::EnsureBuilt()
{
	if (FirstEdge != INDEX_NONE)
	{
		return true;
	}

	UOzRailWorldSubsystem* Rail = GetWorld() ? GetWorld()->GetSubsystem<UOzRailWorldSubsystem>() : nullptr;
	if (Rail == nullptr)
	{
		return false;
	}

	FRailGraph& Graph = Rail->GetSim().GetGraph();
	const FRailEdgeId Before = Graph.NumEdges();
	const FRailNodeId NodesBefore = Graph.NumNodes();
	if (!AddToGraph(Graph) || Graph.NumEdges() == Before)
	{
		return false;
	}
	FirstEdge = Before;
	EndEdge = Graph.NumEdges();
	FirstNode = NodesBefore;
	EndNode = Graph.NumNodes();
	ApplyReversedPoints();

	Tint(Ground, FLinearColor(0.16f, 0.22f, 0.12f));
	Tint(Rails, FLinearColor(0.25f, 0.23f, 0.22f));
	Tint(Sleepers, FLinearColor(0.35f, 0.33f, 0.30f));
	Tint(PlatformBoxes, FLinearColor(0.55f, 0.55f, 0.52f));
	DrawTrack();
	AddScenery();
	return true;
}

void AOzRailTrackActor::DrawTrack()
{
	const FRailGraph& Graph = *GetGraph();
	TArray<FTransform> RailInstances;
	TArray<FTransform> SleeperInstances;

	for (FRailEdgeId EdgeId = FirstEdge; EdgeId < EndEdge; ++EdgeId)
	{
		const FRailEdge& Edge = Graph.GetEdge(EdgeId);

		// Rails: one box per centreline segment, either side of it.
		for (int32 Index = 1; Index < Edge.Centreline.Num(); ++Index)
		{
			const FVector From = Edge.Centreline[Index - 1];
			const FVector To = Edge.Centreline[Index];
			const FVector Direction = (To - From).GetSafeNormal();
			const FVector Left(-Direction.Y, Direction.X, 0.0);
			const FVector Mid = 0.5 * (From + To) + FVector(0.0, 0.0, SleeperHeight + 0.5 * RailHeight);
			const FVector Size(FVector::Dist(From, To) + 0.05, 0.07, RailHeight);

			RailInstances.Add(BoxTransform(Mid + Left * (0.5 * RailGauge), Direction, Size));
			RailInstances.Add(BoxTransform(Mid - Left * (0.5 * RailGauge), Direction, Size));
		}

		// Sleepers, evenly spaced along the edge.
		const int32 SleeperCount = FMath::Max(1, FMath::FloorToInt32(Edge.Length() / SleeperSpacing));
		for (int32 Index = 0; Index < SleeperCount; ++Index)
		{
			FRailPosition Position;
			Position.Edge = EdgeId;
			Position.Distance = (Index + 0.5) * Edge.Length() / SleeperCount;

			const FVector Centre = Graph.Locate(Position) + FVector(0.0, 0.0, 0.5 * SleeperHeight);
			SleeperInstances.Add(BoxTransform(Centre, Graph.Tangent(Position), FVector(0.25, 2.5, SleeperHeight)));
		}
	}

	Rails->AddInstances(RailInstances, false, true);
	Sleepers->AddInstances(SleeperInstances, false, true);
}

void AOzRailTrackActor::AddPlatform(const FOzRailPlatform& Platform)
{
	const FVector Direction(Platform.Along.GetSafeNormal(), 0.0);
	// The box goes a metre below the track so it meets sloping ground.
	PlatformBoxes->AddInstance(BoxTransform(FVector(Platform.Centre, Platform.BaseZ + 0.5 * (PlatformTopMetres - 1.0)), Direction,
		FVector(Platform.Length, Platform.Width, PlatformTopMetres + 1.0)), true);
	Platforms.Add(Platform);
}


void AOzRailTrackActor::SetSurfaceMaterials(UMaterialInterface* GroundMaterial, UMaterialInterface* PlatformMaterial)
{
	if (GroundMaterial != nullptr)
	{
		Ground->SetMaterial(0, GroundMaterial);
	}
	if (PlatformMaterial != nullptr)
	{
		PlatformBoxes->SetMaterial(0, PlatformMaterial);
	}
}

void AOzRailTrackActor::SetGround(const FVector2D& Centre, const FVector2D& Size, double Z)
{
	// The engine's plane is 1 m square.
	Ground->SetWorldLocation(OzRail::SimToUnreal(FVector(Centre, Z)));
	Ground->SetWorldScale3D(FVector(Size.X, Size.Y, 1.0));
	Ground->SetVisibility(true);
	Ground->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
}
