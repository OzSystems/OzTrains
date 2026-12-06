#include "OzRailTestTrack.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "OzRailCoordinates.h"
#include "OzRailWorldSubsystem.h"
#include "Track/RailTestLayouts.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// Standard gauge, and rough sizes for placeholder rails and sleepers. Metres.
	constexpr double RailGauge = 1.435;
	constexpr double SleeperSpacing = 0.7;
	constexpr double SleeperHeight = 0.15;
	constexpr double RailHeight = 0.15;

	// The platform: level with a low-floor tram's floor (rail top plus about
	// 0.4 m), its edge clear of the tram's side, beside the tram's start.
	constexpr double PlatformTop = SleeperHeight + RailHeight + 0.4;
	constexpr double PlatformEdgeFromCentre = 1.55;
	constexpr double PlatformWidth = 3.5;
	constexpr double PlatformLength = 60.0;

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

AOzRailTestTrack::AOzRailTestTrack()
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
	const auto MakeAbsolute = [](USceneComponent* Component)
	{
		Component->SetUsingAbsoluteLocation(true);
		Component->SetUsingAbsoluteRotation(true);
		Component->SetUsingAbsoluteScale(true);
	};

	Ground = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Ground"));
	Ground->SetupAttachment(RootComponent);
	Ground->SetStaticMesh(PlaneMesh.Object);
	Ground->SetMaterial(0, ShapeMaterial.Object);
	MakeAbsolute(Ground);

	Rails = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Rails"));
	Rails->SetupAttachment(RootComponent);
	Rails->SetStaticMesh(CubeMesh.Object);
	Rails->SetMaterial(0, ShapeMaterial.Object);
	Rails->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MakeAbsolute(Rails);

	Sleepers = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Sleepers"));
	Sleepers->SetupAttachment(RootComponent);
	Sleepers->SetStaticMesh(CubeMesh.Object);
	Sleepers->SetMaterial(0, ShapeMaterial.Object);
	Sleepers->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MakeAbsolute(Sleepers);

	Platform = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Platform"));
	Platform->SetupAttachment(RootComponent);
	Platform->SetStaticMesh(CubeMesh.Object);
	Platform->SetMaterial(0, ShapeMaterial.Object);
	MakeAbsolute(Platform);
}

void AOzRailTestTrack::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AOzRailTestTrack, StraightLengthMetres, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AOzRailTestTrack, RadiusMetres, COND_InitialOnly);
}

void AOzRailTestTrack::BeginPlay()
{
	Super::BeginPlay();
	EnsureBuilt();
}

FRailEdgeId AOzRailTestTrack::EnsureBuilt()
{
	if (FirstEdge != INDEX_NONE)
	{
		return FirstEdge;
	}

	UOzRailWorldSubsystem* Rail = GetWorld() ? GetWorld()->GetSubsystem<UOzRailWorldSubsystem>() : nullptr;
	if (Rail == nullptr)
	{
		return INDEX_NONE;
	}

	FRailGraph& Graph = Rail->GetSim().GetGraph();
	FirstEdge = OzRail::TestLayouts::BuildOval(Graph, StraightLengthMetres, RadiusMetres);
	BuildVisuals(FirstEdge, Graph.NumEdges());
	return FirstEdge;
}

void AOzRailTestTrack::BuildVisuals(FRailEdgeId FirstBuiltEdge, FRailEdgeId EndBuiltEdge)
{
	const FRailGraph& Graph = GetWorld()->GetSubsystem<UOzRailWorldSubsystem>()->GetSim().GetGraph();

	// Ground plane: the engine's plane is 1 m square.
	const double GroundMargin = 150.0;
	Ground->SetWorldLocation(FVector::ZeroVector);
	Ground->SetWorldScale3D(FVector(StraightLengthMetres + 2.0 * (RadiusMetres + GroundMargin), 2.0 * (RadiusMetres + GroundMargin), 1.0));
	Tint(Ground, FLinearColor(0.16f, 0.22f, 0.12f));
	Tint(Rails, FLinearColor(0.25f, 0.23f, 0.22f));
	Tint(Sleepers, FLinearColor(0.35f, 0.33f, 0.30f));
	Tint(Platform, FLinearColor(0.55f, 0.55f, 0.52f));

	// South of the southern straight, from its west end: the tram starts here
	// heading east, so this is on its right.
	const FVector PlatformCentre(
		-0.5 * StraightLengthMetres + 0.5 * PlatformLength,
		-RadiusMetres - PlatformEdgeFromCentre - 0.5 * PlatformWidth,
		0.5 * PlatformTop);
	Platform->SetWorldTransform(BoxTransform(PlatformCentre, FVector(1.0, 0.0, 0.0), FVector(PlatformLength, PlatformWidth, PlatformTop)));

	TArray<FTransform> RailInstances;
	TArray<FTransform> SleeperInstances;

	for (FRailEdgeId EdgeId = FirstBuiltEdge; EdgeId < EndBuiltEdge; ++EdgeId)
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
