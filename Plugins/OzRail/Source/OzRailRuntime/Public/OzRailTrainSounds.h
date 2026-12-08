#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "OzRailTrainSounds.generated.h"

class UAudioComponent;
class USoundAttenuation;
class USoundBase;

/**
 * A tram's sounds, worked from its replicated state on every machine: the
 * traction drive in three layers blended and pitched by speed, wheel squeal
 * on tight curves, clacks over points and joins, the doors, and the bell.
 *
 * The sounds are third-party and not in the repo (Tools/scripts/import_glink_sounds.py
 * brings each developer's own copy in); any that are missing stay silent.
 */
UCLASS(ClassGroup = OzRail)
class OZRAILRUNTIME_API UOzRailTrainSounds : public UActorComponent
{
	GENERATED_BODY()

public:
	UOzRailTrainSounds();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** The warning bell, at the leading end. */
	void RingBell();

	/** Where the sounds are; each a SoundWave or SoundCue. */
	UPROPERTY(EditAnywhere, Category = "OzRail|Sounds")
	FSoftObjectPath DriveSound = FSoftObjectPath(TEXT("/Game/ThirdParty/GLinkSounds/glink_drive.glink_drive"));

	UPROPERTY(EditAnywhere, Category = "OzRail|Sounds")
	FSoftObjectPath SlowSound = FSoftObjectPath(TEXT("/Game/ThirdParty/GLinkSounds/glink_slow.glink_slow"));

	UPROPERTY(EditAnywhere, Category = "OzRail|Sounds")
	FSoftObjectPath SquealSound = FSoftObjectPath(TEXT("/Game/ThirdParty/GLinkSounds/wheels_ringing.wheels_ringing"));

	UPROPERTY(EditAnywhere, Category = "OzRail|Sounds")
	FSoftObjectPath BellSound = FSoftObjectPath(TEXT("/Game/ThirdParty/GLinkSounds/glink_bell.glink_bell"));

	UPROPERTY(EditAnywhere, Category = "OzRail|Sounds")
	FSoftObjectPath DoorOpenSound = FSoftObjectPath(TEXT("/Game/ThirdParty/GLinkSounds/glink_door_open.glink_door_open"));

	UPROPERTY(EditAnywhere, Category = "OzRail|Sounds")
	FSoftObjectPath DoorCloseSound = FSoftObjectPath(TEXT("/Game/ThirdParty/GLinkSounds/glink_door_close.glink_door_close"));

	UPROPERTY(EditAnywhere, Category = "OzRail|Sounds")
	TArray<FSoftObjectPath> ClackSounds = {
		FSoftObjectPath(TEXT("/Game/ThirdParty/GLinkSounds/part_1.part_1")),
		FSoftObjectPath(TEXT("/Game/ThirdParty/GLinkSounds/part_2.part_2")),
		FSoftObjectPath(TEXT("/Game/ThirdParty/GLinkSounds/part_6.part_6")),
		FSoftObjectPath(TEXT("/Game/ThirdParty/GLinkSounds/part_10.part_10")) };

private:
	UAudioComponent* MakeLoop(USoundBase* Sound, const TCHAR* Name);
	void PlayAt(USoundBase* Sound, const FVector& LocalOffset, float Volume, float Pitch);

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> Attenuation;

	/** The drive in three layers: a low rumble pulling away, the mid-speed whine, and the run. */
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Rumble;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Whine;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Run;
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Squeal;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> Clacks;
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> Bell;
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> DoorOpen;
	UPROPERTY(Transient)
	TObjectPtr<USoundBase> DoorClose;

	int32 LastEdge = INDEX_NONE;
	float LastYaw = 0.0f;
	bool bHaveYaw = false;
	float SquealLevel = 0.0f;
	bool bDoorsWereOpen[2] = { false, false };

	/** Clacks still to come as the bogies behind the first cross the same joint: seconds left. */
	TArray<float> PendingClacks;
};
