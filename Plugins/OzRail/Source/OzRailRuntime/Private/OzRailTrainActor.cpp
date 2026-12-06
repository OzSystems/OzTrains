#include "OzRailTrainActor.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "OzRailCoordinates.h"
#include "OzRailLog.h"
#include "OzRailWorldSubsystem.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// Placeholder body: a box the size of a 43 m low-floor tram. Metres.
	constexpr double BodyWidth = 2.65;
	constexpr double BodyHeight = 3.3;
	constexpr double FloorAboveRail = 0.35;

	// Rail top above the track centreline, matching AOzRailTestTrack.
	constexpr double RailTop = 0.3;

	// Driver's eye position, back from the front end and above rail top.
	constexpr double DriverSetBack = 1.6;
	constexpr double EyeAboveRail = 2.3;
}

AOzRailTrainActor::AOzRailTrainActor()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;

	// Clients work out the transform from the replicated sim state.
	SetReplicatingMovement(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(RootComponent);
	Body->SetStaticMesh(CubeMesh.Object);
	Body->SetMaterial(0, ShapeMaterial.Object);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetRelativeLocation(OzRail::SimToUnreal(FVector(0.0, 0.0, RailTop + FloorAboveRail + 0.5 * BodyHeight)));
	Body->SetRelativeScale3D(FVector(Spec.LengthMetres, BodyWidth, BodyHeight));
}

void AOzRailTrainActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AOzRailTrainActor, VehicleState);
	DOREPLIFETIME(AOzRailTrainActor, Driver);
	DOREPLIFETIME_CONDITION(AOzRailTrainActor, BodyMesh, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AOzRailTrainActor, bReverseBodyMesh, COND_InitialOnly);
}

UOzRailWorldSubsystem* AOzRailTrainActor::GetRail() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UOzRailWorldSubsystem>() : nullptr;
}

void AOzRailTrainActor::BeginPlay()
{
	Super::BeginPlay();

	ApplyBodyMesh();

	if (HasAuthority())
	{
		TryAddToSim();
	}
	UpdateTransform();
}

void AOzRailTrainActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (VehicleId != INDEX_NONE)
	{
		if (UOzRailWorldSubsystem* Rail = GetRail())
		{
			Rail->GetSim().RemoveVehicle(VehicleId);
		}
		VehicleId = INDEX_NONE;
	}

	Super::EndPlay(EndPlayReason);
}

void AOzRailTrainActor::TryAddToSim()
{
	UOzRailWorldSubsystem* Rail = GetRail();
	if (VehicleId != INDEX_NONE || Rail == nullptr || !Rail->GetSim().GetGraph().IsValidEdge(StartEdge))
	{
		return;
	}

	FRailVehicleState Initial;
	Initial.Position.Edge = StartEdge;
	Initial.Position.Distance = StartDistanceMetres;
	Initial.Controls.Brake = 1.0;

	VehicleId = Rail->GetSim().AddVehicle(Spec, Initial);
	DisplayState = Initial;
	VehicleState = FOzRailVehicleNetState::FromSim(Initial);
}

APawn* AOzRailTrainActor::GetDriver() const
{
	return IsValid(Driver) ? Driver.Get() : nullptr;
}

bool AOzRailTrainActor::RequestControls(const FOzRailControlRequest& Request, const APawn* Requester)
{
	UOzRailWorldSubsystem* Rail = GetRail();
	if (!HasAuthority() || VehicleId == INDEX_NONE || Rail == nullptr || Requester == nullptr)
	{
		return false;
	}

	if (GetDriver() == nullptr)
	{
		Driver = const_cast<APawn*>(Requester);
		UE_LOG(LogOzRail, Log, TEXT("%s is now driving %s"), *Requester->GetName(), *GetName());
	}
	if (Driver != Requester)
	{
		return false;
	}

	Rail->GetSim().RequestControls(VehicleId, Request.ToSim());
	return true;
}

void AOzRailTrainActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UOzRailWorldSubsystem* Rail = GetRail();
	if (Rail == nullptr)
	{
		return;
	}

	if (HasAuthority())
	{
		// The track may have been built after this actor began play.
		TryAddToSim();

		const FRailSimWorld& Sim = Rail->GetSim();
		if (Sim.IsValidVehicle(VehicleId))
		{
			DisplayState = Sim.GetVehicle(VehicleId).GetState();
			VehicleState = FOzRailVehicleNetState::FromSim(DisplayState);
		}
	}
	else
	{
		// Run the last state we were sent forward at its speed. This is not
		// physics, only moving along the track; the next update corrects it.
		const FRailGraph& Graph = Rail->GetSim().GetGraph();
		if (Graph.IsValidEdge(DisplayState.Position.Edge) && DisplayState.Speed != 0.0)
		{
			Graph.Move(DisplayState.Position, DisplayState.Facing, DisplayState.Speed * DeltaSeconds);
		}
	}

	UpdateTransform();
}

void AOzRailTrainActor::OnRep_VehicleState()
{
	DisplayState = VehicleState.ToSim();
}

void AOzRailTrainActor::UpdateTransform()
{
	const UOzRailWorldSubsystem* Rail = GetRail();
	const bool bOnTrack = Rail != nullptr && Rail->GetSim().GetGraph().IsValidEdge(DisplayState.Position.Edge);

	// Hidden until there is track to stand on: on a client the train can
	// arrive before the track has been built.
	if (bOnTrack == IsHidden())
	{
		UE_LOG(LogOzRail, Log, TEXT("%s %s (%s): edge %d, %.1f m"), *GetName(), bOnTrack ? TEXT("on track") : TEXT("off track"),
			HasAuthority() ? TEXT("host") : TEXT("client"), DisplayState.Position.Edge, DisplayState.Position.Distance);
	}
	SetActorHiddenInGame(!bOnTrack);
	if (!bOnTrack)
	{
		return;
	}

	const FRailGraph& Graph = Rail->GetSim().GetGraph();
	const FVector Centre = Graph.Locate(DisplayState.Position);
	const FVector Forward = Graph.Tangent(DisplayState.Position) * DisplayState.Facing;

	SetActorLocationAndRotation(OzRail::SimToUnreal(Centre), OzRail::SimDirectionToUnreal(Forward).Rotation());
}

void AOzRailTrainActor::ApplyBodyMesh()
{
	UStaticMesh* Mesh = BodyMesh.IsNull() ? nullptr : BodyMesh.LoadSynchronous();
	if (Mesh == nullptr)
	{
		if (!BodyMesh.IsNull())
		{
			UE_LOG(LogOzRail, Warning, TEXT("%s: body mesh %s not found, showing a box instead. See SourceArt/README.md."),
				*GetName(), *BodyMesh.ToString());
		}

		// The placeholder box set up in the constructor, tinted.
		if (UMaterialInterface* Base = Body->GetMaterial(0))
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, this);
			Material->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.85f, 0.85f, 0.82f));
			Body->SetMaterial(0, Material);
		}
		return;
	}

	Body->SetStaticMesh(Mesh);
	Body->EmptyOverrideMaterials();

	// Fit the model to the vehicle. Its longest horizontal side runs along the
	// track; a length far from the vehicle's means it came in at the wrong
	// units, so scale it to the vehicle's length.
	const FBox Bounds = Mesh->GetBoundingBox();
	const FVector Size = Bounds.GetSize();
	const bool bAlongY = Size.Y > Size.X;
	const double ModelLength = FMath::Max(Size.X, Size.Y);
	const double WantedLength = Spec.LengthMetres * 100.0;
	const double Scale = (ModelLength > 0.0 && FMath::Abs(ModelLength - WantedLength) > 0.2 * WantedLength)
		? WantedLength / ModelLength
		: 1.0;

	const FRotator Rotation(0.0, (bAlongY ? -90.0 : 0.0) + (bReverseBodyMesh ? 180.0 : 0.0), 0.0);
	const FVector Centre = Rotation.RotateVector(Bounds.GetCenter()) * Scale;
	const double Bottom = Bounds.Min.Z * Scale;

	Body->SetRelativeRotation(Rotation);
	Body->SetRelativeScale3D(FVector(Scale));
	Body->SetRelativeLocation(FVector(-Centre.X, -Centre.Y, RailTop * 100.0 - Bottom));

	UE_LOG(LogOzRail, Log, TEXT("%s: using body mesh %s, %.1f m long, scale %.3f%s"), *GetName(), *Mesh->GetName(),
		ModelLength * Scale / 100.0, Scale, bAlongY ? TEXT(", turned to lie along the track") : TEXT(""));
}

FTransform AOzRailTrainActor::GetCabSeatTransform(int32 Seat) const
{
	// Seat 0 is the driver, on the centreline. Seat 1 is beside and behind them.
	const double Front = 0.5 * Spec.LengthMetres - DriverSetBack;
	const FVector SeatMetres = Seat == 0
		? FVector(Front, 0.0, RailTop + EyeAboveRail)
		: FVector(Front - 0.9, -0.7, RailTop + EyeAboveRail - 0.1);

	return FTransform(FRotator::ZeroRotator, OzRail::SimToUnreal(SeatMetres));
}
