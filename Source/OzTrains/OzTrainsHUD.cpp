#include "OzTrainsHUD.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"
#include "OzRailTrackActor.h"
#include "OzRailTrainActor.h"
#include "OzRailWorldSubsystem.h"
#include "OzTrainsCharacter.h"
#include "UI/SOzTrainsOverlay.h"
#include "Widgets/SWeakWidget.h"

namespace
{
	/** How far ahead to look for the next platform, and how often. */
	constexpr double NextStopRangeMetres = 3000.0;
	constexpr double NextStopStepMetres = 2.0;
	constexpr float NextStopInterval = 0.2f;

	/** How far behind the train an overshot platform still counts as the next stop. */
	constexpr double OvershootMetres = 20.0;

	/** Stopped within this of a platform's middle counts as having called there. */
	constexpr double CalledWithinMetres = 20.0;
}

AOzTrainsHUD::AOzTrainsHUD()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AOzTrainsHUD::BeginPlay()
{
	Super::BeginPlay();

	if (GEngine != nullptr && GEngine->GameViewport != nullptr)
	{
		Overlay = SNew(SOzTrainsOverlay).HUD(this);
		OverlayContainer = SNew(SWeakWidget).PossiblyNullContent(Overlay);
		GEngine->GameViewport->AddViewportWidgetContent(OverlayContainer.ToSharedRef(), 10);
	}
}

void AOzTrainsHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (OverlayContainer.IsValid() && GEngine != nullptr && GEngine->GameViewport != nullptr)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(OverlayContainer.ToSharedRef());
	}
	OverlayContainer.Reset();
	Overlay.Reset();
	Super::EndPlay(EndPlayReason);
}

void AOzTrainsHUD::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	static const bool bIgnoreKeys = FParse::Param(FCommandLine::Get(), TEXT("IgnoreKeys"));
	if (!bIgnoreKeys && PlayerOwner != nullptr && PlayerOwner->WasInputKeyJustPressed(EKeys::H))
	{
		Data.bShowKeys = !Data.bShowKeys;
	}
	Gather(DeltaSeconds);
}

void AOzTrainsHUD::Gather(float DeltaSeconds)
{
	const AOzTrainsCharacter* Player = Cast<AOzTrainsCharacter>(GetOwningPawn());
	const AOzRailTrainActor* Train = Player != nullptr ? Player->GetTrain() : nullptr;

	Data.bHasTrain = Train != nullptr;
	if (Train == nullptr)
	{
		Data.bSeated = Data.bDriving = Data.bSeatInReach = Data.bCabDoorInReach = false;
		return;
	}

	Data.bSeated = Player->GetSeat() != INDEX_NONE;
	Data.bDriving = Player->IsDriving();

	const int32 Door = Data.bSeated ? INDEX_NONE : Player->GetCabDoorInReach();
	Data.bSeatInReach = !Data.bSeated && Player->GetSeatInReach() != INDEX_NONE;
	Data.bCabDoorInReach = Door != INDEX_NONE;
	Data.bCabDoorOpen = Door != INDEX_NONE && Train->IsCabDoorOpen(Door);

	const FOzRailVehicleNetState& State = Train->GetVehicleState();
	Data.SpeedKmh = FMath::Abs(State.Speed) * 3.6f;
	Data.MaxSpeedKmh = static_cast<float>(Train->GetSpec().MaxSpeedMps * 3.6);
	Data.SpeedLimitKmh = 0.0f;
	for (TActorIterator<AOzRailTrackActor> It(GetWorld()); It && Data.SpeedLimitKmh <= 0.0f; ++It)
	{
		Data.SpeedLimitKmh = It->GetSpeedLimitKmh(State.Edge);
	}
	Data.Power = State.Power;
	Data.Brake = State.Brake;
	Data.bEmergency = State.bEmergency;
	Data.Reverser = State.Reverser;
	Data.bDoorsWantedLeft = State.bDoorsOpenLeft;
	Data.bDoorsWantedRight = State.bDoorsOpenRight;
	Data.DoorsLeft = State.DoorsLeft;
	Data.DoorsRight = State.DoorsRight;
	Data.Lever = Player->GetMasterController();

	// Acceleration along the direction of travel, smoothed so the reading is steady.
	const float Speed = FMath::Abs(State.Speed);
	if (bHasLastSpeed && DeltaSeconds > 0.0f)
	{
		const float Raw = (Speed - LastSpeed) / DeltaSeconds;
		Data.AccelerationMps2 = FMath::Lerp(Data.AccelerationMps2, Raw, FMath::Clamp(DeltaSeconds * 4.0f, 0.0f, 1.0f));
	}
	LastSpeed = Speed;
	bHasLastSpeed = true;

	Data.DriverEyeMetres = Train->DriverEyeMetres + Player->GetSeatNudgeMetres();
	Data.bSeatNudged = !Player->GetSeatNudgeMetres().IsNearlyZero();

	Data.bHasPoints = false;
	FRailNodeId PointsNode = INDEX_NONE;
	double PointsMetres = 0.0;
	const UOzRailWorldSubsystem* Rail = GetWorld()->GetSubsystem<UOzRailWorldSubsystem>();
	FRailPoints Points;
	if (Rail != nullptr && Train->FindPointsAhead(AOzRailTrainActor::PointsControlRange, PointsNode, PointsMetres)
		&& Rail->GetSim().GetGraph().GetPoints(PointsNode, Points))
	{
		Data.bHasPoints = true;
		Data.PointsMetres = static_cast<float>(PointsMetres);
		Data.bPointsReversed = Rail->GetSim().GetGraph().IsPointsReversed(PointsNode);
		Data.PointsReverseSide = Points.ReverseSide;
		Data.bPointsLocked = PointsMetres < 3.0;
	}

	NextStopTimer -= DeltaSeconds;
	if (NextStopTimer <= 0.0f)
	{
		NextStopTimer = NextStopInterval;
		UpdateNextStop(*Train);
	}
}

void AOzTrainsHUD::UpdateNextStop(const AOzRailTrainActor& Train)
{
	Data.bHasNextStop = false;

	const UOzRailWorldSubsystem* Rail = GetWorld() ? GetWorld()->GetSubsystem<UOzRailWorldSubsystem>() : nullptr;
	if (Rail == nullptr)
	{
		return;
	}
	const FRailGraph& Graph = Rail->GetSim().GetGraph();
	const FOzRailVehicleNetState& State = Train.GetVehicleState();
	if (!Graph.IsValidEdge(State.Edge))
	{
		return;
	}

	TArray<const FOzRailPlatform*> Platforms;
	for (TActorIterator<AOzRailTrackActor> It(GetWorld()); It; ++It)
	{
		for (const FOzRailPlatform& Platform : It->GetPlatforms())
		{
			Platforms.Add(&Platform);
		}
	}
	if (Platforms.IsEmpty())
	{
		return;
	}

	// Start a little behind the train, so an overshoot still shows (as a negative distance).
	FRailPosition Position;
	Position.Edge = State.Edge;
	Position.Distance = State.Distance;
	int8 Facing = State.Facing;
	double Along = 0.0;
	for (double Back = 0.0; Back < OvershootMetres; Back += NextStopStepMetres)
	{
		if (!Graph.Move(Position, Facing, -NextStopStepMetres))
		{
			break;
		}
		Along -= NextStopStepMetres;
	}

	const auto Key = [](const FOzRailPlatform& Platform) { return Platform.Station + TEXT("|") + Platform.Number; };
	const bool bStopped = FMath::Abs(State.Speed) < FRailVehicle::StandstillSpeed;
	bool bServedSeen = false;

	// Walk forward until the track passes level with a platform's middle, close beside it.
	while (Along < NextStopRangeMetres)
	{
		FRailPosition Next = Position;
		int8 NextFacing = Facing;
		const bool bMoved = Graph.Move(Next, NextFacing, NextStopStepMetres);
		const FVector2D A(Graph.Locate(Position));
		const FVector2D B(Graph.Locate(Next));
		const FVector2D Step = B - A;
		const double StepLength = Step.Size();
		if (StepLength < KINDA_SMALL_NUMBER)
		{
			return;
		}

		const FOzRailPlatform* Best = nullptr;
		double BestLateral = TNumericLimits<double>::Max();
		double BestAt = 0.0;
		for (const FOzRailPlatform* Platform : Platforms)
		{
			const double T = (Platform->Centre - A).Dot(Step) / (StepLength * StepLength);
			if (T < 0.0 || T >= 1.0)
			{
				continue;
			}
			const double Lateral = FVector2D::Distance(A + Step * T, Platform->Centre);
			if (Lateral < 0.5 * Platform->Width + 3.0 && Lateral < BestLateral)
			{
				Best = Platform;
				BestLateral = Lateral;
				BestAt = Along + StepLength * T;
			}
		}
		// The platform just called at drops out until the train has left it behind.
		if (Best != nullptr && bStopped && FMath::Abs(BestAt) <= CalledWithinMetres)
		{
			ServedPlatform = Key(*Best);
		}
		if (Best != nullptr && Key(*Best) == ServedPlatform)
		{
			bServedSeen = true;
			Best = nullptr;
		}
		if (Best != nullptr)
		{
			if (!bServedSeen)
			{
				ServedPlatform.Reset();
			}
			Data.bHasNextStop = true;
			Data.NextStation = Best->Station;
			Data.NextPlatform = Best->Number;
			Data.NextStopMetres = static_cast<float>(BestAt);
			return;
		}

		if (!bMoved)
		{
			break;
		}
		Position = Next;
		Facing = NextFacing;
		Along += StepLength;
	}
	if (!bServedSeen)
	{
		ServedPlatform.Reset();
	}
}
