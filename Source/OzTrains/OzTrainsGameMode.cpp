#include "OzTrainsGameMode.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "OzRailTestTrack.h"
#include "OzRailTrainActor.h"
#include "OzTrainsCabPawn.h"
#include "OzTrainsHUD.h"
#include "Engine/StaticMesh.h"

AOzTrainsGameMode::AOzTrainsGameMode()
{
	DefaultPawnClass = AOzTrainsCabPawn::StaticClass();
	HUDClass = AOzTrainsHUD::StaticClass();
}

void AOzTrainsGameMode::StartPlay()
{
	UWorld* World = GetWorld();

	// Before Super::StartPlay, so these begin play along with everything else.
	if (!TActorIterator<AOzRailTrainActor>(World))
	{
		TActorIterator<AOzRailTestTrack> ExistingTrack(World);
		AOzRailTestTrack* Track = ExistingTrack ? *ExistingTrack : World->SpawnActor<AOzRailTestTrack>();

		const FRailEdgeId StartEdge = Track ? Track->EnsureBuilt() : INDEX_NONE;
		if (StartEdge != INDEX_NONE)
		{
			FActorSpawnParameters Params;
			Params.bDeferConstruction = true;
			if (AOzRailTrainActor* Train = World->SpawnActor<AOzRailTrainActor>(AOzRailTrainActor::StaticClass(), FTransform::Identity, Params))
			{
				Train->StartEdge = StartEdge;
				Train->BodyMesh = TSoftObjectPtr<UStaticMesh>(TestTrainMesh);
				Train->FinishSpawning(FTransform::Identity);
			}
		}
	}

	Super::StartPlay();
}
