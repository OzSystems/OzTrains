#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "OzTrainsGameMode.generated.h"

/**
 * Default game mode. Set in Config/DefaultEngine.ini.
 *
 * Until routes can be imported, a map with no train in it gets the test oval
 * and one tram on it, so there is always something to drive.
 */
UCLASS()
class OZTRAINS_API AOzTrainsGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AOzTrainsGameMode();

	virtual void StartPlay() override;
};
