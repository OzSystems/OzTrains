#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "OzTrainsHUD.generated.h"

class AOzRailTrainActor;
class SOzTrainsOverlay;
class SWidget;

/** What the on-screen display shows, gathered once a frame by the HUD. */
struct FOzTrainsHUDData
{
	bool bHasTrain = false;
	bool bSeated = false;
	bool bDriving = false;

	// On foot: what the keys would do here.
	bool bSeatInReach = false;
	bool bCabDoorInReach = false;
	bool bCabDoorOpen = false;

	// The vehicle, as the sim reports it. In a shared cab everyone sees the driver's controls.
	float SpeedKmh = 0.0f;
	float MaxSpeedKmh = 70.0f;

	/** The line speed where the train is, 0 if not known. */
	float SpeedLimitKmh = 0.0f;
	float AccelerationMps2 = 0.0f;
	float Power = 0.0f;
	float Brake = 0.0f;
	bool bEmergency = false;
	int8 Reverser = 0;
	bool bDoorsWantedLeft = false;
	bool bDoorsWantedRight = false;
	float DoorsLeft = 0.0f;
	float DoorsRight = 0.0f;

	/** This player's own lever: +1 full power, 0 coast, -1 full service brake. */
	float Lever = -1.0f;

	// The next points the train would meet facing, from its leading end.
	bool bHasPoints = false;
	float PointsMetres = 0.0f;
	bool bPointsReversed = false;
	/** Which side the diverging way leaves to: +1 left, -1 right. */
	int8 PointsReverseSide = 1;
	/** The train is on them, so they cannot be changed. */
	bool bPointsLocked = false;

	// The next platform ahead, by the train's middle to the platform's middle along the track.
	bool bHasNextStop = false;
	FString NextStation;
	FString NextPlatform;
	float NextStopMetres = 0.0f;

	bool bShowKeys = true;

	/** Set while the seat has been nudged off its configured spot, for putting the numbers in config. */
	bool bSeatNudged = false;
	FVector DriverEyeMetres = FVector::ZeroVector;
};

/**
 * The on-screen display: the driver's display while seated, prompts and a
 * crosshair on foot, and a key guide (H hides it). Drawn by a Slate widget
 * over the viewport; this actor gathers the numbers for it.
 */
UCLASS()
class OZTRAINS_API AOzTrainsHUD : public AHUD
{
	GENERATED_BODY()

public:
	AOzTrainsHUD();

	virtual void Tick(float DeltaSeconds) override;

	const FOzTrainsHUDData& GetData() const { return Data; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void Gather(float DeltaSeconds);
	void UpdateNextStop(const AOzRailTrainActor& Train);

	FOzTrainsHUDData Data;

	TSharedPtr<SOzTrainsOverlay> Overlay;
	TSharedPtr<SWidget> OverlayContainer;

	/** The platform last stopped at ("station|number"), left out of the next stop until the train is clear of it. */
	FString ServedPlatform;

	float LastSpeed = 0.0f;
	bool bHasLastSpeed = false;
	float NextStopTimer = 0.0f;
};
