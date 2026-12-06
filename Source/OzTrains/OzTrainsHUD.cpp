#include "OzTrainsHUD.h"

#include "Engine/Engine.h"
#include "OzRailTrainActor.h"
#include "OzTrainsCabPawn.h"

namespace
{
	FString ReverserText(int8 Reverser)
	{
		return Reverser > 0 ? TEXT("Forward") : (Reverser < 0 ? TEXT("Reverse") : TEXT("Neutral"));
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

	const AOzTrainsCabPawn* Cab = Cast<AOzTrainsCabPawn>(GetOwningPawn());
	if (Cab == nullptr || GEngine == nullptr)
	{
		return;
	}

	UFont* Font = GEngine->GetMediumFont();
	const FLinearColor Text(0.95f, 0.95f, 0.95f);
	const FLinearColor Warning(1.0f, 0.3f, 0.2f);
	const float Left = 40.0f;
	float Y = 40.0f;
	const float Line = 26.0f;

	const AOzRailTrainActor* Train = Cab->GetTrain();
	if (Train == nullptr)
	{
		DrawText(TEXT("Waiting for a train..."), Text, Left, Y, Font);
		return;
	}

	// What the vehicle is doing, as the sim reports it.
	const FOzRailVehicleNetState& State = Train->GetVehicleState();
	const float SpeedKmh = FMath::Abs(State.Speed) * 3.6f;
	DrawText(FString::Printf(TEXT("%3.0f km/h"), SpeedKmh), Text, Left, Y, Font, 2.0f);
	Y += Line * 2.2f;

	// The vehicle's controls, not this player's: in a shared cab everyone sees the driver's.
	DrawText(FString::Printf(TEXT("Master controller  %s"), *ControllerText(State)), Text, Left, Y, Font);
	Y += Line;
	DrawText(FString::Printf(TEXT("Reverser           %s"), *ReverserText(State.Reverser)), Text, Left, Y, Font);
	Y += Line;
	if (State.bEmergency)
	{
		DrawText(TEXT("EMERGENCY BRAKE"), Warning, Left, Y, Font);
		Y += Line;
	}

	Y += Line;
	if (!Cab->IsDriving())
	{
		DrawText(Train->GetDriver() ? TEXT("Second seat: someone else is driving") : TEXT("Driver's seat is free: use the controls to take it"),
			FLinearColor(0.7f, 0.7f, 0.7f), Left, Y, GEngine->GetSmallFont());
		Y += Line;
	}
	DrawText(TEXT("W/S  power / brake    X  coast    R/F  reverser    E  emergency brake    Mouse  look"),
		FLinearColor(0.7f, 0.7f, 0.7f), Left, Y, GEngine->GetSmallFont());
}
