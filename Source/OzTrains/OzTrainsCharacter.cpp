#include "OzTrainsCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"
#include "Net/UnrealNetwork.h"
#include "OzRailCoordinates.h"
#include "OzRailLog.h"
#include "OzRailTrackActor.h"
#include "OzRailTrainActor.h"
#include "OzRailWorldSubsystem.h"
#include "Vehicle/RailVehicle.h"

namespace
{
	/** How close the player's eyes must be to a seat's eye position to sit in it, in cm. */
	constexpr double SeatReach = 200.0;

	/** How close the player's eyes must be to the middle of a cab door to work it, in cm. */
	constexpr double CabDoorReach = 160.0;

	/** On standing up, the player steps this far back from the seat, in metres. */
	constexpr double StandUpStepBack = 0.8;

	/** How fast the master controller moves while its key is held, full range per second. */
	constexpr float LeverRate = 0.6f;

	/** Requests are sent in steps of this size, so holding a key sends a handful, not one a frame. */
	constexpr float LeverStep = 0.05f;

	/** Mouse to degrees. The player controller scales this again by its legacy 2.5. */
	constexpr float LookScale = 1.0f;

	/** How fast the seat nudge keys move the seat, in metres per second. */
	constexpr double NudgeRate = 0.5;
}

AOzTrainsCharacter::AOzTrainsCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	// Narrow enough for a tram aisle.
	GetCapsuleComponent()->InitCapsuleSize(25.0f, 88.0f);
	BaseEyeHeight = 70.0f;

	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->MaxWalkSpeed = 250.0f;
	Movement->JumpZVelocity = 350.0f;
	Movement->MaxStepHeight = 30.0f;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(GetCapsuleComponent());
	Camera->SetRelativeLocation(FVector(0.0, 0.0, BaseEyeHeight));
	Camera->bUsePawnControlRotation = true;
	Camera->SetFieldOfView(85.0f);
}

void AOzTrainsCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AOzTrainsCharacter, Seat);
}

bool AOzTrainsCharacter::IsDriving() const
{
	return Seat == 0 && Train.IsValid() && Train->GetDriver() == this;
}

int32 AOzTrainsCharacter::GetSeatInReach() const
{
	return Seat == INDEX_NONE && Train.IsValid() ? Train->FindFreeSeatNear(Camera->GetComponentLocation(), SeatReach) : INDEX_NONE;
}

int32 AOzTrainsCharacter::GetCabDoorInReach() const
{
	return Seat == INDEX_NONE && Train.IsValid() ? Train->FindCabDoorNear(Camera->GetComponentLocation(), CabDoorReach) : INDEX_NONE;
}

void AOzTrainsCharacter::ServerToggleCabDoor_Implementation(int32 Door)
{
	// Checked here too: only someone standing at the door can work it.
	if (Train.IsValid() && GetCabDoorInReach() == Door)
	{
		Train->ToggleCabDoor(Door);
	}
}

void AOzTrainsCharacter::ServerTogglePoints_Implementation()
{
	// Only the driver sets the road, and only for points ahead of the train.
	UOzRailWorldSubsystem* Rail = GetWorld() ? GetWorld()->GetSubsystem<UOzRailWorldSubsystem>() : nullptr;
	if (!IsDriving() || !Train.IsValid() || Rail == nullptr)
	{
		return;
	}
	FRailNodeId Node = INDEX_NONE;
	double Distance = 0.0;
	if (!Train->FindPointsAhead(AOzRailTrainActor::PointsControlRange, Node, Distance))
	{
		UE_LOG(LogOzRail, Log, TEXT("%s: no points ahead to set"), *GetName());
		return;
	}
	if (AOzRailTrackActor* Track = AOzRailTrackActor::FindOwnerOfNode(GetWorld(), Node))
	{
		Track->RequestPoints(Node, !Rail->GetSim().GetGraph().IsPointsReversed(Node));
	}
}

void AOzTrainsCharacter::ServerRingBell_Implementation()
{
	if (IsDriving() && Train.IsValid())
	{
		Train->MulticastRingBell();
	}
}

void AOzTrainsCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	FindTrain();
	if (HasAuthority())
	{
		// Nothing in the world is this low: anyone down here fell through it. Back aboard.
		constexpr double LowestGroundMetres = -60.0;
		if (bBoarded && Seat == INDEX_NONE && OzRail::UnrealToSim(GetActorLocation()).Z < LowestGroundMetres)
		{
			UE_LOG(LogOzRail, Warning, TEXT("%s fell out of the world; putting them back aboard"), *GetName());
			GetCharacterMovement()->StopMovementImmediately();
			bBoarded = false;
		}
		BoardOnce();
	}

	// For testing: -LogPlayer logs, once a second, where the player is in the train's frame,
	// how they are moving and what they stand on.
	static const bool bLogPlayer = FParse::Param(FCommandLine::Get(), TEXT("LogPlayer"));
	if (bLogPlayer && Train.IsValid() && (PlayerLogCountdown -= DeltaSeconds) <= 0.0f)
	{
		PlayerLogCountdown = 1.0f;
		const FVector InTrain = Train->GetActorTransform().InverseTransformPosition(GetActorLocation()) / 100.0;
		const UPrimitiveComponent* Floor = GetCharacterMovement()->CurrentFloor.HitResult.GetComponent();
		UE_LOG(LogOzRail, Log, TEXT("Player in train (%.2f, %.2f, %.2f) m, %s on %s, seat %d, train %.1f m/s"),
			InTrain.X, InTrain.Y, InTrain.Z, *GetCharacterMovement()->GetMovementName(),
			Floor ? *FString::Printf(TEXT("%s.%s"), *GetNameSafe(Floor->GetOwner()), *Floor->GetName()) : TEXT("nothing"),
			Seat, Train->GetVehicleState().Speed);
	}

	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (PlayerController == nullptr || !IsLocallyControlled())
	{
		return;
	}

	static const bool bPlayTest = FParse::Param(FCommandLine::Get(), TEXT("PlayTest"));
	if (bPlayTest)
	{
		RunPlayTest(DeltaSeconds);
		return;
	}

	// For scripted test runs: -IgnoreKeys keeps the keyboard and mouse out of it, so
	// typing elsewhere while the game window has focus changes nothing.
	static const bool bIgnoreKeys = FParse::Param(FCommandLine::Get(), TEXT("IgnoreKeys"));
	if (bIgnoreKeys)
	{
		if (IsDriving())
		{
			ApplyStartLever();
			if (bThrowPointsSoon && Train.IsValid() && Train->GetVehicleState().Reverser == Reverser)
			{
				bThrowPointsSoon = false;
				ServerTogglePoints();
			}
			SendControlsIfChanged();
		}
		return;
	}

	if (PlayerController->WasInputKeyJustPressed(EKeys::F))
	{
		ServerToggleSeat();
	}

	if (Seat == INDEX_NONE)
	{
		ReadWalkingInput(PlayerController);

		const int32 Door = GetCabDoorInReach();
		if (Door != INDEX_NONE && PlayerController->WasInputKeyJustPressed(EKeys::E))
		{
			ServerToggleCabDoor(Door);
		}
	}
	else
	{
		ReadSeatedInput(PlayerController, DeltaSeconds);
		if (IsDriving())
		{
			ApplyStartLever();
			ReadDrivingInput(PlayerController, DeltaSeconds);
			// Once the reverser has reached the sim, so the points looked for are the ones the right way.
			if (bThrowPointsSoon && Train.IsValid() && Train->GetVehicleState().Reverser == Reverser)
			{
				bThrowPointsSoon = false;
				ServerTogglePoints();
			}
			if (PlayerController->WasInputKeyJustPressed(EKeys::T))
			{
				ServerTogglePoints();
			}
			if (PlayerController->WasInputKeyJustPressed(EKeys::B))
			{
				ServerRingBell();
			}
			SendControlsIfChanged();
		}
	}
}

void AOzTrainsCharacter::FindTrain()
{
	if (Train.IsValid())
	{
		return;
	}

	// One train for now. Choosing between trains comes with the lobby.
	for (TActorIterator<AOzRailTrainActor> It(GetWorld()); It; ++It)
	{
		Train = *It;

		// Stand on the train where it is this frame, not where it was last frame.
		GetCharacterMovement()->AddTickPrerequisiteActor(*It);
		ApplySeat();
		return;
	}
}

void AOzTrainsCharacter::BoardOnce()
{
	// A player joining is put in the saloon, once the train is on the track.
	if (bBoarded || !Train.IsValid() || Train->IsHidden())
	{
		return;
	}
	bBoarded = true;

	const FTransform TrainTransform = Train->GetActorTransform();
	const FRotator Facing(0.0, TrainTransform.Rotator().Yaw, 0.0);
	const FVector Wanted = TrainTransform.TransformPosition(Train->GetBoardingLocation());
	TeleportTo(Wanted, Facing);
	// Teleporting into something solid moves the player to the nearest free spot instead.
	if (FVector::Dist(GetActorLocation(), Wanted) > 30.0)
	{
		UE_LOG(LogOzRail, Warning, TEXT("%s: boarding spot was blocked; put %.1f m away from it"), *GetName(), FVector::Dist(GetActorLocation(), Wanted) / 100.0);
	}

	if (APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		PlayerController->ClientSetRotation(Facing);
	}
	UE_LOG(LogOzRail, Log, TEXT("%s boarded %s"), *GetName(), *Train->GetName());

	// For testing: -StartInCab puts the host's own player straight in the driver's seat.
	if (IsLocallyControlled() && FParse::Param(FCommandLine::Get(), TEXT("StartInCab")) && Train->TrySit(this, 0))
	{
		Seat = 0;
		ApplySeat();
	}

	// For testing: -StartAt=X,Y,Z,Bearing,Pitch puts the host's own player at a viewpoint, in route
	// metres with a compass bearing in degrees. High up, they hover there.
	FString StartAt;
	if (IsLocallyControlled() && FParse::Value(FCommandLine::Get(), TEXT("StartAt="), StartAt, false))
	{
		TArray<FString> Parts;
		StartAt.ParseIntoArray(Parts, TEXT(","));
		if (Parts.Num() >= 3)
		{
			const FVector Sim(FCString::Atod(*Parts[0]), FCString::Atod(*Parts[1]), FCString::Atod(*Parts[2]));
			const double Bearing = Parts.Num() > 3 ? FCString::Atod(*Parts[3]) : 0.0;
			const double Pitch = Parts.Num() > 4 ? FCString::Atod(*Parts[4]) : 0.0;
			const FRotator View(Pitch, Bearing - 90.0, 0.0);
			TeleportTo(OzRail::SimToUnreal(Sim), FRotator(0.0, View.Yaw, 0.0));
			if (Sim.Z > 3.0)
			{
				GetCharacterMovement()->SetMovementMode(MOVE_Flying);
			}
			if (APlayerController* PlayerController = Cast<APlayerController>(GetController()))
			{
				PlayerController->ClientSetRotation(View);
			}
		}
	}
}

void AOzTrainsCharacter::RunPlayTest(float DeltaSeconds)
{
	if (!Train.IsValid() || !bBoarded)
	{
		return;
	}
	PlayTestTime += DeltaSeconds;
	const FOzRailVehicleNetState& State = Train->GetVehicleState();
	const auto Where = [this]()
	{
		const FVector InTrain = Train->GetActorTransform().InverseTransformPosition(GetActorLocation()) / 100.0;
		return FString::Printf(TEXT("(%.2f, %.2f, %.2f) m in the train"), InTrain.X, InTrain.Y, InTrain.Z);
	};
	const auto Step = [this](int32 Index, float At) { return PlayTestStep == Index && PlayTestTime >= At; };

	// Walk towards the cab until the driver's seat is in reach (or 8 s pass).
	if (PlayTestStep == 0 && PlayTestTime >= 3.0f)
	{
		if (GetSeatInReach() == INDEX_NONE && PlayTestTime < 11.0f)
		{
			AddMovementInput(Train->GetActorForwardVector(), 1.0f);
		}
		else
		{
			UE_LOG(LogOzRail, Log, TEXT("PlayTest: walked to %s; driver's seat %s"), *Where(), GetSeatInReach() != INDEX_NONE ? TEXT("in reach") : TEXT("NOT in reach"));
			ServerToggleSeat();
			PlayTestStep = 1;
			PlayTestTime = 0.0f;
		}
		return;
	}
	if (Step(1, 1.5f))
	{
		UE_LOG(LogOzRail, Log, TEXT("PlayTest: %s; seat %d, driving %s"), *Where(), Seat, IsDriving() ? TEXT("yes") : TEXT("NO"));
		Reverser = 1;
		MasterController = 0.0f;
		SendControlsIfChanged();
		PlayTestStep = 2;
	}
	else if (Step(2, 3.0f))
	{
		UE_LOG(LogOzRail, Log, TEXT("PlayTest: reverser %d; power on"), State.Reverser);
		MasterController = 0.6f;
		SendControlsIfChanged();
		PlayTestStep = 3;
	}
	else if (Step(3, 15.0f))
	{
		UE_LOG(LogOzRail, Log, TEXT("PlayTest: running at %.1f m/s (%.0f km/h); braking"), State.Speed, State.Speed * 3.6f);
		MasterController = -1.0f;
		SendControlsIfChanged();
		PlayTestStep = 4;
	}
	else if (PlayTestStep == 4 && FMath::Abs(State.Speed) < 0.05f && PlayTestTime > 16.0f)
	{
		UE_LOG(LogOzRail, Log, TEXT("PlayTest: stopped after %.0f s braking; doors left open, bell"), PlayTestTime - 15.0f);
		bDoorsOpenLeft = true;
		SendControlsIfChanged();
		ServerRingBell();
		PlayTestStep = 5;
		PlayTestTime = 0.0f;
	}
	else if (Step(5, 5.0f))
	{
		UE_LOG(LogOzRail, Log, TEXT("PlayTest: doors left %.2f open; standing up"), State.DoorsLeft);
		Train->LogAisleFloor(TEXT("stopped after the drive"));
		bDoorsOpenLeft = false;
		SendControlsIfChanged();
		ServerToggleSeat();
		PlayTestStep = 6;
		PlayTestTime = 0.0f;
	}
	else if (PlayTestStep == 6 && PlayTestTime >= 1.0f && WalkTheLength(DeltaSeconds))
	{
		UE_LOG(LogOzRail, Log, TEXT("PlayTest: done"));
		PlayTestStep = 7;
	}
}

bool AOzTrainsCharacter::WalkTheLength(float DeltaSeconds)
{
	// Where the player is along the tram as if it were straight, from the section they
	// stand on: each section's pivot lines up with the train when the train is straight.
	const UPrimitiveComponent* Floor = GetCharacterMovement()->CurrentFloor.HitResult.GetComponent();
	const bool bOnSection = Floor != nullptr && Floor->GetOwner() == Train.Get() && Floor->GetAttachParent() != nullptr
		&& Floor->GetAttachParent() != Train->GetRootComponent();
	const USceneComponent* Frame = bOnSection ? Floor->GetAttachParent() : Train->GetRootComponent();
	const FVector Straight = bOnSection
		? Floor->GetRelativeTransform().TransformPosition(Floor->GetComponentTransform().InverseTransformPosition(GetActorLocation()))
		: Train->GetActorTransform().InverseTransformPosition(GetActorLocation());

	const double Way = WalkLeg == 0 ? -1.0 : 1.0;   // first to the rear cab, then to the front
	const double End = 2035.0;                     // the cab partitions are 20.87 m out
	WalkLegTime += DeltaSeconds;

	if (Floor != WalkFloor.Get())
	{
		UE_LOG(LogOzRail, Log, TEXT("PlayTest: walk %s, at %.2f m: onto %s"), WalkLeg == 0 ? TEXT("back") : TEXT("forward"), Straight.X / 100.0,
			Floor ? *Floor->GetName() : TEXT("nothing (falling)"));
		WalkFloor = Floor;
	}

	const bool bArrived = Way * Straight.X >= End;
	if (bArrived || WalkStalledTotal > 10.0f || WalkLegTime > 90.0f)
	{
		UE_LOG(LogOzRail, Log, TEXT("PlayTest: walk %s %s at %.2f m after %.0f s, %d stops"),
			WalkLeg == 0 ? TEXT("to the rear cab") : TEXT("to the front cab"), bArrived ? TEXT("ARRIVED") : TEXT("GAVE UP"),
			Straight.X / 100.0, WalkLegTime, WalkStops);
		++WalkLeg;
		WalkLegTime = WalkStalled = WalkStalledTotal = 0.0f;
		WalkBest = -1e9;
		WalkStops = 0;
		WalkAimY = 0.0;
		return WalkLeg >= 2;
	}

	// Stopped: say what is in the way, then try going round it on one side, then the other.
	if (Way * Straight.X > WalkBest + 5.0)
	{
		WalkBest = Way * Straight.X;
		WalkStalled = 0.0f;
	}
	else
	{
		WalkStalled += DeltaSeconds;
	}
	if (WalkStalled > 0.6f)
	{
		WalkStalledTotal += DeltaSeconds;   // only time actually stuck, not between steps
		if (WalkAimY == 0.0)
		{
			++WalkStops;
			const UCapsuleComponent* Capsule = GetCapsuleComponent();
			FCollisionQueryParams Params(TEXT("PlayTestWalk"), false, this);
			FHitResult Hit;
			const FVector Ahead = Frame->GetForwardVector() * Way * 40.0;
			if (GetWorld()->SweepSingleByChannel(Hit, GetActorLocation(), GetActorLocation() + Ahead, FQuat::Identity, ECC_Pawn,
				FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight()), Params))
			{
				const UPrimitiveComponent* Blocker = Hit.GetComponent();
				const FVector At = Blocker && Blocker->GetOwner() == Train.Get()
					? Blocker->GetRelativeTransform().TransformPosition(Blocker->GetComponentTransform().InverseTransformPosition(Hit.ImpactPoint))
					: Hit.ImpactPoint;
				UE_LOG(LogOzRail, Warning, TEXT("PlayTest: walk stopped at (%.2f, %.2f) m by %s.%s at (%.2f, %.2f, %.2f) m, %.2f m above the feet"),
					Straight.X / 100.0, Straight.Y / 100.0, *GetNameSafe(Hit.GetActor()), *GetNameSafe(Blocker),
					At.X / 100.0, At.Y / 100.0, At.Z / 100.0,
					(Hit.ImpactPoint.Z - (GetActorLocation().Z - Capsule->GetScaledCapsuleHalfHeight())) / 100.0);
			}
			else
			{
				UE_LOG(LogOzRail, Warning, TEXT("PlayTest: walk stopped at (%.2f, %.2f) m with nothing ahead"), Straight.X / 100.0, Straight.Y / 100.0);
			}
			WalkAimY = 45.0;
		}
		else if (WalkStalled > 2.0f)
		{
			WalkAimY = WalkAimY > 0.0 ? -45.0 : 45.0;
			WalkStalled = 0.6f;
		}
	}
	else if (WalkStalled == 0.0f && WalkAimY != 0.0 && FMath::Abs(Straight.Y - WalkAimY) < 10.0)
	{
		WalkAimY = 0.0;   // round it: back to the middle
	}

	// Down the section underfoot, steering towards the aim across it.
	const double Steer = FMath::Clamp((WalkAimY - Straight.Y) / 40.0, -0.8, 0.8);
	AddMovementInput((Frame->GetForwardVector() * Way + Frame->GetRightVector() * Steer).GetSafeNormal(), 1.0f);
	return false;
}

void AOzTrainsCharacter::ApplyStartLever()
{
	// For testing, with -StartInCab: -StartLever=0.5 sets the reverser forward (or as
	// -StartReverser=-1 says) and the lever there; -StartPoints throws the points ahead.
	if (bStartLeverApplied)
	{
		return;
	}
	bStartLeverApplied = true;
	float Lever = 0.0f;
	if (FParse::Value(FCommandLine::Get(), TEXT("StartLever="), Lever))
	{
		MasterController = FMath::Clamp(Lever, -1.0f, 1.0f);
		int32 Direction = 1;
		FParse::Value(FCommandLine::Get(), TEXT("StartReverser="), Direction);
		Reverser = static_cast<int8>(FMath::Clamp(Direction, -1, 1));
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("StartPoints")))
	{
		bThrowPointsSoon = true;
	}
}

void AOzTrainsCharacter::ServerToggleSeat_Implementation()
{
	if (!Train.IsValid())
	{
		return;
	}

	if (Seat != INDEX_NONE)
	{
		Train->Stand(this);
		Seat = INDEX_NONE;
	}
	else
	{
		const int32 Wanted = Train->FindFreeSeatNear(Camera->GetComponentLocation(), SeatReach);
		if (Wanted != INDEX_NONE && Train->TrySit(this, Wanted))
		{
			Seat = Wanted;
		}
	}
	ApplySeat();
}

void AOzTrainsCharacter::OnRep_Seat()
{
	ApplySeat();
}

FVector AOzTrainsCharacter::SeatedRelativeLocation() const
{
	// The actor sits so that the camera, BaseEyeHeight above it, is at the seat's eye position.
	return Train->GetSeatEyeTransform(Seat).GetLocation() + OzRail::SimToUnreal(SeatNudge) - FVector(0.0, 0.0, BaseEyeHeight);
}

void AOzTrainsCharacter::ApplySeat()
{
	if (Seat == AppliedSeat || !Train.IsValid())
	{
		return;
	}
	AppliedSeat = Seat;

	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (Seat != INDEX_NONE)
	{
		// Fixed in the seat: no walking, no collision, turning with the train.
		Movement->DisableMovement();
		GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		bUseControllerRotationYaw = false;

		// On the cab's own section, which swings on curves apart from the rest of the vehicle.
		AttachToComponent(Train->GetSeatParent(Seat), FAttachmentTransformRules::KeepWorldTransform);
		SetActorRelativeTransform(FTransform(FRotator::ZeroRotator, SeatedRelativeLocation()));

		// Look straight ahead out of the cab.
		Camera->bUsePawnControlRotation = false;
		SeatedYaw = 0.0f;
		SeatedPitch = -5.0f;
		Camera->SetRelativeRotation(FRotator(SeatedPitch, SeatedYaw, 0.0f));

		// Take the controls as they are, so sitting down does not move anything.
		const FOzRailVehicleNetState& State = Train->GetVehicleState();
		MasterController = State.Brake > 0.0f ? -State.Brake : State.Power;
		Reverser = State.Reverser;
		bEmergency = State.bEmergency;
		bDoorsOpenLeft = State.bDoorsOpenLeft;
		bDoorsOpenRight = State.bDoorsOpenRight;
		bHasSent = false;
	}
	else
	{
		// Step back from the seat, facing the way the camera was looking.
		const FTransform TrainTransform = Train->GetActorTransform();
		const FRotator View = Camera->GetComponentRotation();
		const FVector StandAt = GetActorLocation() - TrainTransform.GetRotation().GetForwardVector() * (StandUpStepBack * 100.0);

		DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		TeleportTo(StandAt, FRotator(0.0, View.Yaw, 0.0));
		Movement->SetMovementMode(MOVE_Falling);

		bUseControllerRotationYaw = true;
		Camera->bUsePawnControlRotation = true;
		Camera->SetRelativeRotation(FRotator::ZeroRotator);
		if (AController* PlayerController = GetController())
		{
			PlayerController->SetControlRotation(FRotator(View.Pitch, View.Yaw, 0.0));
		}
	}
}

void AOzTrainsCharacter::ReadWalkingInput(APlayerController* PlayerController)
{
	const FRotator Yaw(0.0, PlayerController->GetControlRotation().Yaw, 0.0);
	const FVector Forward = Yaw.Vector();
	const FVector Right = FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y);

	const auto Axis = [PlayerController](const FKey& Positive, const FKey& Negative)
	{
		return (PlayerController->IsInputKeyDown(Positive) ? 1.0f : 0.0f) - (PlayerController->IsInputKeyDown(Negative) ? 1.0f : 0.0f);
	};
	AddMovementInput(Forward, Axis(EKeys::W, EKeys::S));
	AddMovementInput(Right, Axis(EKeys::D, EKeys::A));

	if (PlayerController->WasInputKeyJustPressed(EKeys::SpaceBar))
	{
		Jump();
	}

	float MouseX = 0.0f;
	float MouseY = 0.0f;
	PlayerController->GetInputMouseDelta(MouseX, MouseY);
	AddControllerYawInput(MouseX * LookScale);
	AddControllerPitchInput(-MouseY * LookScale);
}

void AOzTrainsCharacter::ReadSeatedInput(APlayerController* PlayerController, float DeltaSeconds)
{
	float MouseX = 0.0f;
	float MouseY = 0.0f;
	PlayerController->GetInputMouseDelta(MouseX, MouseY);
	SeatedYaw = FMath::Clamp(SeatedYaw + MouseX * LookScale * 2.5f, -160.0f, 160.0f);
	SeatedPitch = FMath::Clamp(SeatedPitch + MouseY * LookScale * 2.5f, -70.0f, 70.0f);
	Camera->SetRelativeRotation(FRotator(SeatedPitch, SeatedYaw, 0.0f));

	// Nudging the seat, to find where it belongs in a new model. Only this
	// player sees the result; the numbers on the HUD go into config.
	const auto Axis = [PlayerController](const FKey& Positive, const FKey& Negative)
	{
		return (PlayerController->IsInputKeyDown(Positive) ? 1.0 : 0.0) - (PlayerController->IsInputKeyDown(Negative) ? 1.0 : 0.0);
	};
	const FVector Nudge(Axis(EKeys::Up, EKeys::Down), Axis(EKeys::Left, EKeys::Right), Axis(EKeys::PageUp, EKeys::PageDown));
	if (PlayerController->WasInputKeyJustPressed(EKeys::Home))
	{
		SeatNudge = FVector::ZeroVector;
	}
	SeatNudge += Nudge * NudgeRate * DeltaSeconds;
	SetActorRelativeLocation(SeatedRelativeLocation());
}

void AOzTrainsCharacter::ReadDrivingInput(APlayerController* PlayerController, float DeltaSeconds)
{
	if (PlayerController->IsInputKeyDown(EKeys::W))
	{
		MasterController += LeverRate * DeltaSeconds;
	}
	if (PlayerController->IsInputKeyDown(EKeys::S))
	{
		MasterController -= LeverRate * DeltaSeconds;
	}
	if (PlayerController->WasInputKeyJustPressed(EKeys::X))
	{
		MasterController = 0.0f;
	}
	MasterController = FMath::Clamp(MasterController, -1.0f, 1.0f);

	if (PlayerController->WasInputKeyJustPressed(EKeys::E))
	{
		bEmergency = !bEmergency;
	}

	// Doors, by the driver's left and right. The sim only opens them at a stand.
	if (PlayerController->WasInputKeyJustPressed(EKeys::Q))
	{
		bDoorsOpenLeft = !bDoorsOpenLeft;
	}
	if (PlayerController->WasInputKeyJustPressed(EKeys::P))
	{
		bDoorsOpenRight = !bDoorsOpenRight;
	}

	// The sim refuses reverser moves while running; don't pretend otherwise here.
	const bool bAtStand = FMath::Abs(Train->GetVehicleState().Speed) < FRailVehicle::StandstillSpeed;
	if (bAtStand && PlayerController->WasInputKeyJustPressed(EKeys::R))
	{
		Reverser = static_cast<int8>(FMath::Min(Reverser + 1, 1));
	}
	if (bAtStand && PlayerController->WasInputKeyJustPressed(EKeys::V))
	{
		Reverser = static_cast<int8>(FMath::Max(Reverser - 1, -1));
	}
}

void AOzTrainsCharacter::SendControlsIfChanged()
{
	const float Lever = FMath::RoundToFloat(MasterController / LeverStep) * LeverStep;

	FOzRailControlRequest Request;
	Request.Power = FMath::Max(Lever, 0.0f);
	Request.Brake = FMath::Max(-Lever, 0.0f);
	Request.bEmergency = bEmergency;
	Request.Reverser = Reverser;
	Request.bDoorsOpenLeft = bDoorsOpenLeft;
	Request.bDoorsOpenRight = bDoorsOpenRight;

	if (!bHasSent || Request != LastSent)
	{
		ServerRequestControls(Request);
		LastSent = Request;
		bHasSent = true;
	}
}

void AOzTrainsCharacter::ServerRequestControls_Implementation(const FOzRailControlRequest& Request)
{
	if (Train.IsValid())
	{
		Train->RequestControls(Request, this);
	}
}
