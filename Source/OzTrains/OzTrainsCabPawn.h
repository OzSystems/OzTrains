#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Net/OzRailNetTypes.h"
#include "OzTrainsCabPawn.generated.h"

class AOzRailTrainActor;
class UCameraComponent;

/**
 * A player sitting in a cab. Rides along with the train and drives it.
 *
 * Controls never touch the train directly: the local player's lever and
 * switch positions are sent to the host as a request, and the host applies
 * them to the sim. That is the same path whether this player is hosting, a
 * client in the same cab, or a client in another train.
 *
 * Keys are read straight from the player controller for now, so the cab works
 * without any input assets. Move to Enhanced Input when there are cab
 * controls worth rebinding.
 */
UCLASS()
class OZTRAINS_API AOzTrainsCabPawn : public APawn
{
	GENERATED_BODY()

public:
	AOzTrainsCabPawn();

	virtual void Tick(float DeltaSeconds) override;

	AOzRailTrainActor* GetTrain() const { return Train.Get(); }

	/** Combined power/brake lever: +1 full power, 0 coast, -1 full service brake. */
	float GetMasterController() const { return MasterController; }

	/** True if this player is in the driver's seat of their train. */
	bool IsDriving() const;

private:
	void BoardTrain();
	void TakeSeat();
	void ReadDriverInput(APlayerController* PlayerController, float DeltaSeconds);
	void SendControlsIfChanged();

	UFUNCTION(Server, Reliable)
	void ServerRequestControls(const FOzRailControlRequest& Request);

	UPROPERTY(VisibleAnywhere, Category = "Cab")
	TObjectPtr<UCameraComponent> Camera;

	TWeakObjectPtr<AOzRailTrainActor> Train;

	/** 0 is the driver's seat. INDEX_NONE until seated. */
	int32 Seat = INDEX_NONE;

	float MasterController = -1.0f;
	int8 Reverser = 0;
	bool bEmergency = false;

	FOzRailControlRequest LastSent;
	bool bHasSent = false;

	float LookYaw = 0.0f;
	float LookPitch = -5.0f;
};
