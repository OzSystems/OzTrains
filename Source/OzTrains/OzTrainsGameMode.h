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
UCLASS(Config = Game)
class OZTRAINS_API AOzTrainsGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AOzTrainsGameMode();

	virtual void StartPlay() override;

	/** When the game starts, in UTC: StartDate and StartTime in the route's time zone. */
	FDateTime GetStartTimeUtc() const;

	/**
	 * Model for the test tram (a UOzRailVehicleModel). Set in
	 * Config/DefaultGame.ini. It points at a third-party model each developer
	 * imports for themselves; without it the tram is a box. See
	 * SourceArt/README.md.
	 */
	UPROPERTY(Config)
	FSoftObjectPath TestTrainModel;

	/**
	 * The test tram's driver's eye, in metres from its centre at rail-top
	 * height (X forward, Y left, Z up). Depends on the model; find it with the
	 * seat nudge keys in game. Zero keeps the train's default.
	 */
	UPROPERTY(Config)
	FVector TestTrainDriverEye = FVector::ZeroVector;

	/**
	 * Local time of day the game starts at, "HH:MM", with the sun where it is
	 * then over the route (for a real place). Empty: the time there now.
	 */
	UPROPERTY(Config)
	FString StartTime;

	/** The date, "YYYY-MM-DD"; empty for today there. */
	UPROPERTY(Config)
	FString StartDate;

	/** The route's time zone, hours ahead of UTC. Queensland keeps +10 all year. */
	UPROPERTY(Config)
	double UtcOffsetHours = 10.0;
};
