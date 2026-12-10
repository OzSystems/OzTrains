#include "OzRailTrainActor.h"

#include "OzRailVehicleModel.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "OzRailCoordinates.h"
#include "OzRailLog.h"
#include "OzRailTrainSounds.h"
#include "Track/RailGraph.h"
#include "World/RailSimWorld.h"
#include "OzRailWorldSubsystem.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// Axle to axle on a Flexity 2 bogie, metres.
	constexpr double BogieWheelbaseMetres = 1.85;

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
		const FVector Eye = GetSeatParent(Seat)->GetComponentTransform().TransformPosition(GetSeatEyeTransform(Seat).GetLocation());
		const double Distance = FVector::Dist(Eye, WorldLocation);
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

			// Drawn where the sim will have it this instant, between its 60 Hz steps: at
			// speed, holding still between steps and then hopping made curves judder.
			const double Ahead = DisplayState.Speed * Sim.GetStepFraction() * FRailSimWorld::StepSeconds;
			if (FMath::Abs(Ahead) > 1e-6)
			{
				Sim.GetGraph().Move(DisplayState.Position, DisplayState.Facing, Ahead);
			}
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

	// Turned along a long chord (about where the outer bogies are), not the track piece under
	// the middle: the track is a chain of short straight pieces, and following each one in turn
	// tipped and swung the whole vehicle at every joint between them.
	const auto TrackAt = [&Graph, this](double Metres)
	{
		FRailPosition Position = DisplayState.Position;
		int8 Facing = DisplayState.Facing;
		Graph.Move(Position, Facing, Metres);
		return Graph.Locate(Position);
	};
	const FVector Chord = TrackAt(15.0) - TrackAt(-15.0);
	const FVector Forward = Chord.SizeSquared() > 1.0 ? Chord.GetSafeNormal() : Graph.Tangent(DisplayState.Position) * DisplayState.Facing;
	SetActorLocationAndRotation(OzRail::SimToUnreal(Centre), OzRail::SimDirectionToUnreal(Forward).Rotation());

	if (Sections.Num() > 0)
	{
		PoseSections(Graph);
	}
}

void AOzRailTrainActor::PoseSections(const FRailGraph& Graph)
{
	const auto TrackAt = [&Graph, this](double Metres)
	{
		FRailPosition Position = DisplayState.Position;
		int8 Facing = DisplayState.Facing;
		Graph.Move(Position, Facing, Metres);
		return Graph.Locate(Position);
	};

	// A pose places a section's pivot so its point ActorX metres along the vehicle sits at Where,
	// facing Along: the pivot is in this actor's space when the vehicle is straight.
	const auto Pose = [](double ActorX, const FVector& Where, const FVector& Along)
	{
		return FTransform(FVector(-ActorX * 100.0, 0.0, 0.0)) * FTransform(Along.Rotation(), Where);
	};

	TArray<FTransform> Poses;
	TArray<bool> Placed;
	Poses.SetNum(Sections.Num());
	Placed.Init(false, Sections.Num());

	// Sections on a bogie ride it: the bogie's two axles sit on the rails, a wheelbase apart,
	// and the section turns with the line between them, pivoting at the bogie's centre (the
	// midpoint of the axles, which on a curve sits just inside the rails' arc, as it does).
	for (int32 Index = 0; Index < Sections.Num(); ++Index)
	{
		const FSection& Section = Sections[Index];
		if (Section.bBogie)
		{
			const FVector Leading = TrackAt(Section.Bogie + 0.5 * BogieWheelbaseMetres);
			const FVector Trailing = TrackAt(Section.Bogie - 0.5 * BogieWheelbaseMetres);
			Poses[Index] = Pose(Section.Bogie, OzRail::SimToUnreal(0.5 * (Leading + Trailing)), OzRail::SimDirectionToUnreal((Leading - Trailing).GetSafeNormal()));
			Placed[Index] = true;
		}
	}

	// The rest hang between their neighbours, from the joint on each side.
	for (int32 Index = 1; Index + 1 < Sections.Num(); ++Index)
	{
		if (!Placed[Index] && Placed[Index - 1] && Placed[Index + 1])
		{
			const FSection& Section = Sections[Index];
			const FVector Back = Poses[Index - 1].TransformPosition(FVector(Section.JointBack * 100.0, 0.0, 0.0));
			const FVector Front = Poses[Index + 1].TransformPosition(FVector(Section.JointFront * 100.0, 0.0, 0.0));
			Poses[Index] = Pose(0.5 * (Section.JointBack + Section.JointFront), 0.5 * (Back + Front), (Front - Back).GetSafeNormal());
			Placed[Index] = true;
		}
	}

	double Furthest = 0.0;
	for (int32 Index = 0; Index < Sections.Num(); ++Index)
	{
		SectionPivots[Index]->SetWorldTransform(Placed[Index] ? Poses[Index] : GetActorTransform());
		Furthest = FMath::Max(Furthest, FVector::Dist(SectionPivots[Index]->GetComponentLocation(), GetActorLocation()));
	}
	// For tuning: -LogCabMotion logs the leading section's heading every frame (to measure
	// how smoothly it turns).
	static const bool bLogCabMotion = FParse::Param(FCommandLine::Get(), TEXT("LogCabMotion"));
	if (bLogCabMotion && SectionPivots.Num() > 0 && FMath::Abs(DisplayState.Speed) > 0.5)
	{
		UE_LOG(LogOzRail, Log, TEXT("CabMotion %.4f %.4f %.3f"), GetWorld()->GetTimeSeconds(), SectionPivots.Last()->GetComponentRotation().Yaw, DisplayState.Speed);
	}

	// Once: how far the sections sit from the straight vehicle where it starts (centimetres:
	// small on straight track; metres would mean a section is posed the wrong way round).
	if (!bLoggedSectionPose)
	{
		bLoggedSectionPose = true;
		UE_LOG(LogOzRail, Log, TEXT("%s: sections posed on the track, furthest %.1f cm from the straight body"), *GetName(), Furthest);
		if (FParse::Param(FCommandLine::Get(), TEXT("CheckAisle")))
		{
			LogAisleFloor(TEXT("where it starts"));
		}
	}
}

void AOzRailTrainActor::LogAisleFloor(const TCHAR* When) const
{
	if (Sections.Num() == 0)
	{
		return;
	}
	// The model's floor is 0.35 m above its base; in this actor's space, with the vehicle straight:
	const double FloorZ = Body->GetRelativeTransform().TransformPosition(FVector(0.0, 0.0, 35.0)).Z;
	const double Front = Sections.Last().Max - 2.0, Back = Sections[0].Min + 2.0;
	FCollisionQueryParams Params(TEXT("AisleFloor"), false);
	for (const double Y : { 0.0, -40.0, 40.0 })
	{
		// Runs of the same thing underfoot at the same height, front to back.
		struct FRun { double From; double To; FString What; double Height; };
		TArray<FRun> Runs;
		for (double X = Front; X >= Back; X -= 0.02)
		{
			int32 Index = 0;
			while (Index + 1 < Sections.Num() && X > Sections[Index].JointFront)
			{
				++Index;
			}
			const FTransform& Pose = SectionPivots[Index]->GetComponentTransform();
			const FVector Start = Pose.TransformPosition(FVector(X * 100.0, Y, FloorZ + 100.0));
			const FVector Stop = Pose.TransformPosition(FVector(X * 100.0, Y, FloorZ - 150.0));
			FHitResult Hit;
			FString What = TEXT("nothing");
			double Height = 0.0;
			if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Stop, ECC_Pawn, Params))
			{
				const int32 Hitting = SectionMeshes.IndexOfByKey(Hit.GetComponent());
				What = Hitting != INDEX_NONE ? FString::Printf(TEXT("section %d"), Hitting)
					: FString::Printf(TEXT("%s.%s"), *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()));
				Height = (Pose.InverseTransformPosition(Hit.ImpactPoint).Z - FloorZ) / 100.0;
			}
			if (Runs.Num() > 0 && Runs.Last().What == What && FMath::Abs(Runs.Last().Height - Height) < 0.01)
			{
				Runs.Last().To = X;
			}
			else
			{
				Runs.Add({ X, X, What, Height });
			}
		}
		FString Line;
		for (const FRun& Run : Runs)
		{
			Line += FString::Printf(TEXT(" | %.2f..%.2f %s %+.2f"), Run.From, Run.To, *Run.What, Run.Height);
		}
		UE_LOG(LogOzRail, Log, TEXT("%s: aisle floor %s, %.1f m %s of the middle:%s"), *GetName(), When, FMath::Abs(Y) / 100.0,
			Y < 0.0 ? TEXT("left") : TEXT("right"), *Line);
	}
}

void AOzRailTrainActor::BuildSections(const UOzRailVehicleModel& LoadedModel)
{
	const FTransform BodyRelative = Body->GetRelativeTransform();
	struct FBuilt { FSection Section; USceneComponent* Pivot; UStaticMeshComponent* Mesh; };
	TArray<FBuilt> Built;
	for (const FOzRailSectionModel& SectionModel : LoadedModel.Sections)
	{
		UStaticMesh* SectionMesh = SectionModel.Mesh.LoadSynchronous();
		if (SectionMesh == nullptr)
		{
			continue;
		}
		USceneComponent* Pivot = NewObject<USceneComponent>(this);
		Pivot->SetupAttachment(RootComponent);
		Pivot->RegisterComponent();

		// The same placing in its pivot as the whole body has in the actor, so the section
		// sits exactly where it does in the body while the vehicle is straight.
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this);
		Part->SetupAttachment(Pivot);
		Part->SetStaticMesh(SectionMesh);
		Part->SetRelativeTransform(BodyRelative);
		Part->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);
		Part->bAffectDistanceFieldLighting = false;
		Part->RegisterComponent();

		const FBox Box = SectionMesh->GetBoundingBox().TransformBy(BodyRelative);
		FSection Section;
		Section.Min = Box.Min.X / 100.0;
		Section.Max = Box.Max.X / 100.0;
		Section.bBogie = SectionModel.bHasBogie;
		Section.Bogie = BodyRelative.TransformPosition(SectionModel.Bogie).X / 100.0;
		Built.Add({ Section, Pivot, Part });
	}
	Built.Sort([](const FBuilt& A, const FBuilt& B) { return A.Section.Min + A.Section.Max < B.Section.Min + B.Section.Max; });

	Sections.Reset();
	SectionPivots.Reset();
	SectionMeshes.Reset();
	for (const FBuilt& Item : Built)
	{
		Sections.Add(Item.Section);
		SectionPivots.Add(Item.Pivot);
		SectionMeshes.Add(Item.Mesh);
	}
	// Joints: halfway through the overlap (the bellows) between neighbours.
	for (int32 Index = 0; Index + 1 < Sections.Num(); ++Index)
	{
		const double Joint = 0.5 * (Sections[Index].Max + Sections[Index + 1].Min);
		Sections[Index].JointFront = Joint;
		Sections[Index + 1].JointBack = Joint;
	}
	if (Sections.Num() > 0)
	{
		// The whole body stays only to size the model; the sections are what is seen and walked in.
		Body->SetVisibility(false);
		Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		int32 Bogies = 0;
		for (const FSection& Section : Sections)
		{
			Bogies += Section.bBogie ? 1 : 0;
		}
		UE_LOG(LogOzRail, Log, TEXT("%s: %d sections, %d on bogies"), *GetName(), Sections.Num(), Bogies);
	}
}

USceneComponent* AOzRailTrainActor::PartAt(double ActorX) const
{
	int32 Best = INDEX_NONE;
	double BestDistance = TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < Sections.Num(); ++Index)
	{
		const FSection& Section = Sections[Index];
		const double Distance = ActorX < Section.Min ? Section.Min - ActorX : (ActorX > Section.Max ? ActorX - Section.Max : 0.0);
		if (Distance < BestDistance)
		{
			Best = Index;
			BestDistance = Distance;
		}
	}
	return Best != INDEX_NONE ? static_cast<USceneComponent*>(SectionMeshes[Best]) : static_cast<USceneComponent*>(Body);
}

USceneComponent* AOzRailTrainActor::GetSeatParent(int32 Seat) const
{
	if (Sections.Num() == 0)
	{
		return GetRootComponent();
	}
	// The section mesh's parent: its pivot, which is in this actor's space while straight.
	const USceneComponent* Part = PartAt(DriverEyeMetres.X);
	return Part != nullptr && Part->GetAttachParent() != nullptr ? Part->GetAttachParent() : GetRootComponent();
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

	BuildSections(*LoadedModel);

	// Fittings are modelled in the body's space too: attached with no offset of their own,
	// to the section they are in.
	for (const TSoftObjectPtr<UStaticMesh>& Fitting : LoadedModel->Fittings)
	{
		if (UStaticMesh* FittingMesh = Fitting.LoadSynchronous())
		{
			UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
			Component->SetupAttachment(PartAt(Body->GetRelativeTransform().TransformPosition(FittingMesh->GetBoundingBox().GetCenter()).X / 100.0));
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
		Component->SetupAttachment(PartAt(Body->GetRelativeTransform().TransformPosition(LeafMesh->GetBoundingBox().GetCenter()).X / 100.0));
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
