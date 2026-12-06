#include "OzTrainsGameMode.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "OzRailLog.h"
#include "OzRailTestTrack.h"
#include "OzRailTrackActor.h"
#include "OzRailTrainActor.h"
#include "OzTrainsCharacter.h"
#include "OzTrainsHUD.h"

AOzTrainsGameMode::AOzTrainsGameMode()
{
	DefaultPawnClass = AOzTrainsCharacter::StaticClass();
	HUDClass = AOzTrainsHUD::StaticClass();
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
