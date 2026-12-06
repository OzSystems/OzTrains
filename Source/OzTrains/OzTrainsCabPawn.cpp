#include "OzTrainsCabPawn.h"

#include "Camera/CameraComponent.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "OzRailLog.h"
#include "OzRailTrainActor.h"
#include "Vehicle/RailVehicle.h"

namespace
{
	/** How fast the master controller moves while its key is held, full range per second. */
	constexpr float LeverRate = 0.6f;

	/** Requests are sent in steps of this size, so holding a key sends a handful, not one a frame. */
	constexpr float LeverStep = 0.05f;

	constexpr float LookSensitivity = 0.25f;
}

AOzTrainsCabPawn::AOzTrainsCabPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;

	// Every machine seats its own copy of this pawn in the train.
	SetReplicatingMovement(false);

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetFieldOfView(85.0f);
}

void AOzTrainsCabPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!Train.IsValid())
	{
		BoardTrain();
	}
	TakeSeat();

	if (APlayerController* PlayerController = Cast<APlayerController>(GetController()); PlayerController && IsLocallyControlled())
	{
		ReadDriverInput(PlayerController, DeltaSeconds);

		// With someone else driving, this player only looks around. With the
		// seat empty, the next request claims it.
		if (IsDriving() || !Train.IsValid() || Train->GetDriver() == nullptr)
		{
			SendControlsIfChanged();
		}
	}
}

bool AOzTrainsCabPawn::IsDriving() const
{
	return Train.IsValid() && Train->GetDriver() == this;
}

void AOzTrainsCabPawn::TakeSeat()
{
	if (!Train.IsValid())
	{
		return;
	}

	const int32 WantedSeat = IsDriving() ? 0 : 1;
	if (WantedSeat != Seat)
	{
		Seat = WantedSeat;
		SetActorRelativeTransform(Train->GetCabSeatTransform(Seat));
	}
}

void AOzTrainsCabPawn::BoardTrain()
{
	// One train for now. Seat choice and picking a train come with the lobby.
	for (TActorIterator<AOzRailTrainActor> It(GetWorld()); It; ++It)
	{
		Train = *It;
		Seat = INDEX_NONE;
		AttachToActor(*It, FAttachmentTransformRules::KeepRelativeTransform);
		TakeSeat();
		UE_LOG(LogOzRail, Log, TEXT("%s boarded %s (%s)"), *GetName(), *It->GetName(), HasAuthority() ? TEXT("host") : TEXT("client"));
		return;
	}
}

void AOzTrainsCabPawn::ReadDriverInput(APlayerController* PlayerController, float DeltaSeconds)
{
	// Mouse look works from any seat; the controls only from the driver's.
	float MouseX = 0.0f;
	float MouseY = 0.0f;
	PlayerController->GetInputMouseDelta(MouseX, MouseY);
	LookYaw = FMath::Clamp(LookYaw + MouseX * LookSensitivity * 10.0f, -160.0f, 160.0f);
	LookPitch = FMath::Clamp(LookPitch + MouseY * LookSensitivity * 10.0f, -60.0f, 60.0f);
	Camera->SetRelativeRotation(FRotator(LookPitch, LookYaw, 0.0f));

	if (Train.IsValid() && Train->GetDriver() != nullptr && !IsDriving())
	{
		return;
	}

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

	// The sim refuses reverser moves while running; don't pretend otherwise here.
	const bool bAtStand = !Train.IsValid() || FMath::Abs(Train->GetVehicleState().Speed) < FRailVehicle::StandstillSpeed;
	if (bAtStand && PlayerController->WasInputKeyJustPressed(EKeys::R))
	{
		Reverser = static_cast<int8>(FMath::Min(Reverser + 1, 1));
	}
	if (bAtStand && PlayerController->WasInputKeyJustPressed(EKeys::F))
	{
		Reverser = static_cast<int8>(FMath::Max(Reverser - 1, -1));
	}
}

void AOzTrainsCabPawn::SendControlsIfChanged()
{
	const float Lever = FMath::RoundToFloat(MasterController / LeverStep) * LeverStep;

	FOzRailControlRequest Request;
	Request.Power = FMath::Max(Lever, 0.0f);
	Request.Brake = FMath::Max(-Lever, 0.0f);
	Request.bEmergency = bEmergency;
	Request.Reverser = Reverser;

	if (!bHasSent || Request != LastSent)
	{
		ServerRequestControls(Request);
		LastSent = Request;
		bHasSent = true;
	}
}

void AOzTrainsCabPawn::ServerRequestControls_Implementation(const FOzRailControlRequest& Request)
{
	if (!Train.IsValid())
	{
		BoardTrain();
	}
	if (Train.IsValid())
	{
		Train->RequestControls(Request, this);
	}
}
