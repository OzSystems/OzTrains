#include "OzTrainsGameMode.h"

#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "EngineUtils.h"
#include "OzRailLog.h"
#include "OzRailTestTrack.h"
#include "OzRailTrackActor.h"
#include "OzRailTrainActor.h"
#include "OzTrainsCharacter.h"
#include "OzTrainsHUD.h"
#include "World/OzTrainsLook.h"
#include "World/OzTrainsSun.h"

AOzTrainsGameMode::AOzTrainsGameMode()
{
	DefaultPawnClass = AOzTrainsCharacter::StaticClass();
	HUDClass = AOzTrainsHUD::StaticClass();
}

FDateTime AOzTrainsGameMode::GetStartTimeUtc() const
{
	const FTimespan Offset = FTimespan::FromHours(UtcOffsetHours);
	const FDateTime LocalNow = FDateTime::UtcNow() + Offset;

	// -StartTime=HH:MM on the command line beats the config.
	FString Time = StartTime;
	FParse::Value(FCommandLine::Get(), TEXT("StartTime="), Time);
	FString Date = StartDate;
	FParse::Value(FCommandLine::Get(), TEXT("StartDate="), Date);

	int32 Year = LocalNow.GetYear(), Month = LocalNow.GetMonth(), Day = LocalNow.GetDay();
	int32 Hour = LocalNow.GetHour(), Minute = LocalNow.GetMinute();
	TArray<FString> Parts;
	if (Date.ParseIntoArray(Parts, TEXT("-")) == 3)
	{
		Year = FCString::Atoi(*Parts[0]);
		Month = FCString::Atoi(*Parts[1]);
		Day = FCString::Atoi(*Parts[2]);
	}
	if (Time.ParseIntoArray(Parts, TEXT(":")) == 2)
	{
		Hour = FCString::Atoi(*Parts[0]);
		Minute = FCString::Atoi(*Parts[1]);
	}
	if (!FDateTime::Validate(Year, Month, Day, Hour, Minute, 0, 0))
	{
		return FDateTime::UtcNow();
	}
	return FDateTime(Year, Month, Day, Hour, Minute) - Offset;
}

void AOzTrainsGameMode::StartPlay()
{
	UWorld* World = GetWorld();

	// Before Super::StartPlay, so these begin play along with everything else.
	if (!TActorIterator<AOzRailTrainActor>(World))
	{
		// The map's track, or the test oval if it has none.
		TActorIterator<AOzRailTrackActor> ExistingTrack(World);
		AOzRailTrackActor* Track = ExistingTrack ? *ExistingTrack : World->SpawnActor<AOzRailTestTrack>();

		FRailPosition Start;
		int8 Facing = 1;
		double Latitude = 0.0;
		double Longitude = 0.0;
		if (Track && Track->EnsureBuilt() && Track->GetGeoOrigin(Latitude, Longitude))
		{
			OzTrains::Sun::Place(World, Latitude, Longitude, GetStartTimeUtc());
		}
		// -NoLook: the engine's defaults, to compare against.
		if (!FParse::Param(FCommandLine::Get(), TEXT("NoLook")))
		{
			OzTrains::Look::Apply(World);
		}

		if (Track && Track->EnsureBuilt() && Track->GetStartPosition(Start, Facing))
		{
			FActorSpawnParameters Params;
			Params.bDeferConstruction = true;
			if (AOzRailTrainActor* Train = World->SpawnActor<AOzRailTrainActor>(AOzRailTrainActor::StaticClass(), FTransform::Identity, Params))
			{
				Train->StartEdge = Start.Edge;
				Train->StartDistanceMetres = Start.Distance;
				Train->StartFacing = Facing;
				Train->Model = TSoftObjectPtr<UOzRailVehicleModel>(TestTrainModel);
				if (!TestTrainDriverEye.IsZero())
				{
					Train->DriverEyeMetres = TestTrainDriverEye;
				}
				Train->FinishSpawning(FTransform::Identity);
				UE_LOG(LogOzRail, Log, TEXT("Train starts on %s, edge %d at %.1f m, facing %s"), *Track->GetName(), Start.Edge, Start.Distance,
					Facing > 0 ? TEXT("along the edge") : TEXT("against the edge"));
			}
		}
	}

	Super::StartPlay();
}
