#include "OzTrainsHUD.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "OzRailTrainActor.h"
#include "OzTrainsCharacter.h"

namespace
{
	FString ReverserText(int8 Reverser)
	{
		return Reverser > 0 ? TEXT("Forward") : (Reverser < 0 ? TEXT("Reverse") : TEXT("Neutral"));
	}

	FString DoorText(bool bWanted, float Open)
	{
		if (Open >= 1.0f)
		{
			return TEXT("open");
		}
		if (Open > 0.0f)
		{
			return bWanted ? TEXT("opening") : TEXT("closing");
		}
		return bWanted ? TEXT("released") : TEXT("closed");
	}

	FString ControllerText(const FOzRailVehicleNetState& State)
	{
		if (State.Brake > 0.0f)
		{
			return FString::Printf(TEXT("Brake %d%%"), FMath::RoundToInt32(State.Brake * 100.0f));
		}
		if (State.Power > 0.0f)
		{
			return FString::Printf(TEXT("Power %d%%"), FMath::RoundToInt32(State.Power * 100.0f));
		}
		return TEXT("Coast");
	}
}

void AOzTrainsHUD::DrawHUD()
{
	Super::DrawHUD();

	const AOzTrainsCharacter* Player = Cast<AOzTrainsCharacter>(GetOwningPawn());
	if (Player == nullptr || GEngine == nullptr)
	{
		return;
	}

	UFont* Font = GEngine->GetMediumFont();
	UFont* Small = GEngine->GetSmallFont();
	const FLinearColor Text(0.95f, 0.95f, 0.95f);
	const FLinearColor Hint(0.7f, 0.7f, 0.7f);
	const FLinearColor Warning(1.0f, 0.3f, 0.2f);
	const float Left = 40.0f;
	float Y = 40.0f;
	const float Line = 26.0f;

	const AOzRailTrainActor* Train = Player->GetTrain();
	if (Train == nullptr)
	{
		DrawText(TEXT("Waiting for a train..."), Text, Left, Y, Font);
		return;
	}

	// On foot: say what F would do here.
	if (Player->GetSeat() == INDEX_NONE)
	{
		float PromptY = Canvas->ClipY * 0.6f;
		const int32 InReach = Player->GetSeatInReach();
		if (InReach != INDEX_NONE)
		{
			const FString Prompt = InReach == 0 ? TEXT("F  sit in the driver's seat") : TEXT("F  sit in the second seat");
			DrawText(Prompt, Text, Canvas->ClipX * 0.5f - 110.0f, PromptY, Font);
			PromptY += Line;
		}
		const int32 Door = Player->GetCabDoorInReach();
		if (Door != INDEX_NONE)
		{
			DrawText(Train->IsCabDoorOpen(Door) ? TEXT("E  close the cab door") : TEXT("E  open the cab door"), Text, Canvas->ClipX * 0.5f - 110.0f, PromptY, Font);
		}
		DrawText(TEXT("WASD  walk    Space  jump    Mouse  look    E  cab door    F  sit, by a cab seat"), Hint, Left, Canvas->ClipY - 40.0f, Small);
		return;
	}

	// Seated: what the vehicle is doing, as the sim reports it.
	const FOzRailVehicleNetState& State = Train->GetVehicleState();
	const float SpeedKmh = FMath::Abs(State.Speed) * 3.6f;
	DrawText(FString::Printf(TEXT("%3.0f km/h"), SpeedKmh), Text, Left, Y, Font, 2.0f);
	Y += Line * 2.2f;

	// The vehicle's controls, not this player's: in a shared cab everyone sees the driver's.
	DrawText(FString::Printf(TEXT("Master controller  %s"), *ControllerText(State)), Text, Left, Y, Font);
	Y += Line;
	DrawText(FString::Printf(TEXT("Reverser           %s"), *ReverserText(State.Reverser)), Text, Left, Y, Font);
	Y += Line;
	DrawText(FString::Printf(TEXT("Doors              left %s, right %s"), *DoorText(State.bDoorsOpenLeft, State.DoorsLeft),
		*DoorText(State.bDoorsOpenRight, State.DoorsRight)), Text, Left, Y, Font);
	Y += Line;
	if (State.bEmergency)
	{
		DrawText(TEXT("EMERGENCY BRAKE"), Warning, Left, Y, Font);
		Y += Line;
	}

	Y += Line;
	if (Player->IsDriving())
	{
		DrawText(TEXT("W/S  power / brake    X  coast    R/V  reverser    E  emergency brake    Q/P  left / right doors    F  stand up"), Hint, Left, Y, Small);
	}
	else
	{
		DrawText(Train->GetDriver() ? TEXT("Second seat: someone else is driving.    F  stand up") : TEXT("Second seat.    F  stand up"), Hint, Left, Y, Small);
	}
	Y += Line;

	// Where this seat is, so the right numbers can go into config for a new model.
	const FVector Base = Train->DriverEyeMetres + (Player->GetSeat() == 1 ? FVector(0.0, -0.6, 0.0) : FVector::ZeroVector);
	const FVector Eye = Base + Player->GetSeatNudgeMetres();
	DrawText(FString::Printf(TEXT("%s eye  X %.2f  Y %.2f  Z %.2f m    Arrows, PgUp/PgDn  move    Home  reset"),
		Player->GetSeat() == 0 ? TEXT("Driver's") : TEXT("Second seat"), Eye.X, Eye.Y, Eye.Z), Hint, Left, Y, Small);
}
