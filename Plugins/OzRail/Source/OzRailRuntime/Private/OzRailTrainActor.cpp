#include "OzRailTrainActor.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "OzRailCoordinates.h"
#include "OzRailLog.h"
#include "OzRailTrainSounds.h"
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

	// Seconds for a cab door to swing fully open or shut.
	constexpr float CabDoorSwingSeconds = 1.2f;

	// Where joining players appear: back from the driver's eye, above the floor.
	constexpr double BoardingSetBack = 4.0;
	constexpr double BoardingHeight = 1.4;
}

AOzRailTrainActor::AOzRailTrainActor()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;

	// Clients work out the transform from the replicated sim state.
	SetReplicatingMovement(false);

	SeatOccupants.SetNum(NumSeats);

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

	constexpr double FloorThickness = 0.1;
	Sounds = CreateDefaultSubobject<UOzRailTrainSounds>(TEXT("Sounds"));

	PlaceholderFloor = CreateDefaultSubobject<UBoxComponent>(TEXT("PlaceholderFloor"));
	PlaceholderFloor->SetupAttachment(RootComponent);
	PlaceholderFloor->SetRelativeLocation(OzRail::SimToUnreal(FVector(0.0, 0.0, RailTop + FloorAboveRail - 0.5 * FloorThickness)));
	PlaceholderFloor->SetBoxExtent(OzRail::SimToUnreal(FVector(0.5 * Spec.LengthMetres, 0.5 * BodyWidth, 0.5 * FloorThickness)).GetAbs());
	PlaceholderFloor->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);
}

void AOzRailTrainActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AOzRailTrainActor, VehicleState);
	DOREPLIFETIME(AOzRailTrainActor, SeatOccupants);
	DOREPLIFETIME(AOzRailTrainActor, CabDoorsOpen);
	DOREPLIFETIME_CONDITION(AOzRailTrainActor, DriverEyeMetres, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AOzRailTrainActor, Model, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AOzRailTrainActor, bReverseBodyMesh, COND_InitialOnly);
}

bool AOzRailTrainActor::FindPointsAhead(double Range, FRailNodeId& OutNode, double& OutFrontDistance) const
{
	const UOzRailWorldSubsystem* Rail = GetRail();
	if (Rail == nullptr || !Rail->GetSim().GetGraph().IsValidEdge(DisplayState.Position.Edge))
	{
		return false;
	}

	int8 Travel = DisplayState.Facing;
	if (FMath::Abs(DisplayState.Speed) > 0.1)
	{
		Travel = static_cast<int8>(Travel * (DisplayState.Speed > 0.0 ? 1 : -1));
	}
	else if (DisplayState.Controls.Reverser == ERailReverser::Reverse)
	{
		Travel = static_cast<int8>(-Travel);
	}

	const double HalfLength = 0.5 * Spec.LengthMetres;
	double FromMiddle = 0.0;
	if (!Rail->GetSim().GetGraph().FindFacingPointsAhead(DisplayState.Position, Travel, Range + HalfLength, OutNode, FromMiddle))
	{
		return false;
	}
	OutFrontDistance = FromMiddle - HalfLength;
	return true;
}

UOzRailWorldSubsystem* AOzRailTrainActor::GetRail() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UOzRailWorldSubsystem>() : nullptr;
}

void AOzRailTrainActor::BeginPlay()
{
	Super::BeginPlay();

	ApplyModel();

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
	Initial.Facing = StartFacing >= 0 ? 1 : -1;
	Initial.Controls.Brake = 1.0;

	VehicleId = Rail->GetSim().AddVehicle(Spec, Initial);
	DisplayState = Initial;
	VehicleState = FOzRailVehicleNetState::FromSim(Initial);
}

APawn* AOzRailTrainActor::GetSeatOccupant(int32 Seat) const
{
	return SeatOccupants.IsValidIndex(Seat) && IsValid(SeatOccupants[Seat]) ? SeatOccupants[Seat].Get() : nullptr;
}

int32 AOzRailTrainActor::GetSeatOf(const APawn* Pawn) const
{
	for (int32 Seat = 0; Seat < SeatOccupants.Num(); ++Seat)
	{
		if (Pawn != nullptr && GetSeatOccupant(Seat) == Pawn)
		{
			return Seat;
		}
	}
	return INDEX_NONE;
}

int32 AOzRailTrainActor::FindFreeSeatNear(const FVector& WorldLocation, double MaxDistance) const
{
	// In the cab: past the front cab's door, or standing in it while it is
	// open (the cab is shallow, and the driver's chair fills most of it).
	const FVector Local = GetActorTransform().InverseTransformPosition(WorldLocation);
	for (int32 Index = 0; Index < DoorLeaves.Num(); ++Index)
	{
		if (DoorLeafCab[Index] == 0)
		{
			const FVector DoorShut = Body->GetRelativeTransform().TransformPosition(DoorLeaves[Index]->GetStaticMesh()->GetBoundingBox().GetCenter());
			const double DoorwayDepth = IsCabDoorOpen(0) ? 60.0 : 0.0;
			if (Local.X < DoorShut.X - DoorwayDepth)
			{
				return INDEX_NONE;
			}
			break;
		}
	}

	int32 Best = INDEX_NONE;
	double BestDistance = MaxDistance;
	for (int32 Seat = 0; Seat < NumSeats; ++Seat)
	{
		if (GetSeatOccupant(Seat) != nullptr)
		{
			continue;
		}
		const double Distance = FVector::Dist(GetSeatEyeTransform(Seat).GetLocation(), Local);
		if (Distance <= BestDistance)
		{
			Best = Seat;
			BestDistance = Distance;
		}
	}
	return Best;
}

bool AOzRailTrainActor::TrySit(APawn* Pawn, int32 Seat)
{
	if (!HasAuthority() || Pawn == nullptr || !SeatOccupants.IsValidIndex(Seat) || GetSeatOccupant(Seat) != nullptr)
	{
		return false;
	}

	Stand(Pawn);
	SeatOccupants[Seat] = Pawn;
	UE_LOG(LogOzRail, Log, TEXT("%s sat in the driver's seat of %s"), *Pawn->GetName(), *GetName());
	return true;
}

void AOzRailTrainActor::Stand(APawn* Pawn)
{
	const int32 Seat = GetSeatOf(Pawn);
	if (HasAuthority() && Seat != INDEX_NONE)
	{
		SeatOccupants[Seat] = nullptr;
		UE_LOG(LogOzRail, Log, TEXT("%s stood up from %s"), *Pawn->GetName(), *GetName());
	}
}

bool AOzRailTrainActor::RequestControls(const FOzRailControlRequest& Request, const APawn* Requester)
{
	UOzRailWorldSubsystem* Rail = GetRail();
	if (!HasAuthority() || VehicleId == INDEX_NONE || Rail == nullptr || Requester == nullptr || Requester != GetDriver())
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
			const FRailEdgeId EdgeBefore = DisplayState.Position.Edge;
			DisplayState = Sim.GetVehicle(VehicleId).GetState();
			VehicleState = FOzRailVehicleNetState::FromSim(DisplayState);
			if (DisplayState.Position.Edge != EdgeBefore)
			{
				UE_LOG(LogOzRail, Log, TEXT("%s now on edge %d"), *GetName(), DisplayState.Position.Edge);
			}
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
	UpdateDoors(DeltaSeconds);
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

void AOzRailTrainActor::ApplyModel()
{
	const UOzRailVehicleModel* LoadedModel = Model.IsNull() ? nullptr : Model.LoadSynchronous();
	UStaticMesh* Mesh = LoadedModel && !LoadedModel->Body.IsNull() ? LoadedModel->Body.LoadSynchronous() : nullptr;
	if (Mesh == nullptr)
	{
		if (!Model.IsNull())
		{
			UE_LOG(LogOzRail, Warning, TEXT("%s: model %s not found, showing a box instead. See SourceArt/README.md."),
				*GetName(), *Model.ToString());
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

	// The model has a floor of its own.
	PlaceholderFloor->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// Built bounds with NaN in them (as a cooked Nanite tram came out; import_flexity2.py now
	// turns Nanite off) get the model culled every frame, so it is never drawn. Rebuild them
	// from its box, which stayed sound, and keep it out of distance-field lighting, whose
	// data came out the same way.
	FStaticMeshRenderData* RenderData = Mesh->GetRenderData();
	if (Mesh->GetBounds().ContainsNaN() || (RenderData != nullptr && RenderData->Bounds.ContainsNaN()))
	{
		const FBox Box = Mesh->GetBoundingBox();
		if (!Box.Min.ContainsNaN() && !Box.Max.ContainsNaN())
		{
			Mesh->SetExtendedBounds(FBoxSphereBounds(Box));
			if (RenderData != nullptr)
			{
				RenderData->Bounds = FBoxSphereBounds(Box);
			}
		}
		Body->bAffectDistanceFieldLighting = false;
		UE_LOG(LogOzRail, Warning, TEXT("%s: model %s has NaN in its bounds (rebuilt from its box); re-import it with Tools/scripts/import_flexity2.py"), *GetName(), *Mesh->GetName());
	}

	Body->SetStaticMesh(Mesh);
	Body->EmptyOverrideMaterials();

	// A moving vehicle gains nothing from distance-field lighting, and the imported tram's
	// distance field and Lumen cards come out with NaN in them (an engine error every load).
	Body->bAffectDistanceFieldLighting = false;

	// Players walk inside it. The import gives the mesh per-polygon collision,
	// so the floor, walls and seats are solid but the doorways and aisle are not.
	Body->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);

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

	// Fittings are modelled in the body's space too: attached with no offset of their own.
	for (const TSoftObjectPtr<UStaticMesh>& Fitting : LoadedModel->Fittings)
	{
		if (UStaticMesh* FittingMesh = Fitting.LoadSynchronous())
		{
			UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
			Component->SetupAttachment(Body);
			Component->SetStaticMesh(FittingMesh);
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Component->bAffectDistanceFieldLighting = false;
			Component->RegisterComponent();
		}
	}

	// Door leaves are modelled in place in the body's space, so they hang off
	// the body with no offset of their own until they open.
	for (const FOzRailDoorLeafModel& Leaf : LoadedModel->DoorLeaves)
	{
		UStaticMesh* LeafMesh = Leaf.Mesh.LoadSynchronous();
		if (LeafMesh == nullptr)
		{
			continue;
		}

		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
		Component->SetupAttachment(Body);
		Component->SetStaticMesh(LeafMesh);
		Component->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);
		Component->bAffectDistanceFieldLighting = false;
		Component->RegisterComponent();

		// Which side it is on: Unreal's +Y is to the right of a vehicle facing +X.
		// Cab doors: which cab, by which end it is at.
		const FVector InActor = Body->GetRelativeTransform().TransformPosition(LeafMesh->GetBoundingBox().GetCenter());
		DoorLeaves.Add(Component);
		DoorLeafModels.Add(Leaf);
		DoorLeafSides.Add(InActor.Y > 0.0 ? ERailSide::Right : ERailSide::Left);
		DoorLeafCab.Add(Leaf.Kind == EOzRailDoorKind::Cab ? (InActor.X > 0.0 ? 0 : 1) : INDEX_NONE);
	}

	UE_LOG(LogOzRail, Log, TEXT("%s: using model %s, %.1f m long, scale %.3f%s, %d door leaves"), *GetName(), *LoadedModel->GetName(),
		ModelLength * Scale / 100.0, Scale, bAlongY ? TEXT(", turned to lie along the track") : TEXT(""), DoorLeaves.Num());
}

void AOzRailTrainActor::UpdateDoors(float DeltaSeconds)
{
	for (int32 Door = 0; Door < NumCabDoors; ++Door)
	{
		const float Target = IsCabDoorOpen(Door) ? 1.0f : 0.0f;
		CabDoorSwing[Door] = FMath::FInterpConstantTo(CabDoorSwing[Door], Target, DeltaSeconds, 1.0f / CabDoorSwingSeconds);
	}

	for (int32 Index = 0; Index < DoorLeaves.Num(); ++Index)
	{
		const int32 Cab = DoorLeafCab[Index];
		const float Open = Cab != INDEX_NONE ? CabDoorSwing[Cab] : static_cast<float>(DisplayState.GetDoors(DoorLeafSides[Index]));
		DoorLeaves[Index]->SetRelativeTransform(DoorLeafModels[Index].EvaluateTransform(Open));
	}
}

int32 AOzRailTrainActor::FindCabDoorNear(const FVector& WorldLocation, double MaxDistance) const
{
	int32 Best = INDEX_NONE;
	double BestDistance = MaxDistance;
	for (int32 Index = 0; Index < DoorLeaves.Num(); ++Index)
	{
		if (DoorLeafCab[Index] == INDEX_NONE)
		{
			continue;
		}
		// Measured to the door as it hangs shut, so an open door can be found to close.
		const UStaticMesh* Mesh = DoorLeaves[Index]->GetStaticMesh();
		const FVector Shut = Body->GetComponentTransform().TransformPosition(Mesh->GetBoundingBox().GetCenter());
		const double Distance = FVector::Dist(Shut, WorldLocation);
		if (Distance <= BestDistance)
		{
			Best = DoorLeafCab[Index];
			BestDistance = Distance;
		}
	}
	return Best;
}

void AOzRailTrainActor::ToggleCabDoor(int32 Door)
{
	if (HasAuthority() && Door >= 0 && Door < NumCabDoors)
	{
		CabDoorsOpen ^= (1 << Door);
		UE_LOG(LogOzRail, Log, TEXT("%s: %s cab door %s"), *GetName(), Door == 0 ? TEXT("front") : TEXT("rear"), IsCabDoorOpen(Door) ? TEXT("opened") : TEXT("closed"));
	}
}

FTransform AOzRailTrainActor::GetSeatEyeTransform(int32 Seat) const
{
	return FTransform(FRotator::ZeroRotator, OzRail::SimToUnreal(DriverEyeMetres + FVector(0.0, 0.0, RailTop)));
}

void AOzRailTrainActor::MulticastRingBell_Implementation()
{
	if (Sounds != nullptr)
	{
		Sounds->RingBell();
	}
}

FVector AOzRailTrainActor::GetBoardingLocation() const
{
	return OzRail::SimToUnreal(FVector(DriverEyeMetres.X - BoardingSetBack, 0.0, RailTop + BoardingHeight));
}
