#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Net/OzRailNetTypes.h"
#include "OzTrainsCharacter.generated.h"

class AOzRailTrainActor;
class UCameraComponent;

/**
 * A player, in first person. Walks around inside the train (or anywhere
 * else), and presses F by a cab seat to sit in it. Sitting in the driver's
 * seat gives the controls; F again stands up.
 *
 * Controls never touch the train directly: lever and switch positions are
 * sent to the host as a request, and the host applies them to the sim if this
 * player is in the driver's seat.
 *
 * Keys are read straight from the player controller for now, so this works
 * without input assets. Move to Enhanced Input when the controls are worth
 * rebinding.
 */
UCLASS()
class OZTRAINS_API AOzTrainsCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AOzTrainsCharacter();

	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	AOzRailTrainActor* GetTrain() const { return Train.Get(); }

	/** The cab seat this player is in, or INDEX_NONE when on foot. */
	int32 GetSeat() const { return Seat; }

	/** In the driver's seat, with the controls. */
	bool IsDriving() const;

	/** The free seat F would sit in from here, or INDEX_NONE. */
	int32 GetSeatInReach() const;

	/** The cab door E would open or close from here, or INDEX_NONE. */
	int32 GetCabDoorInReach() const;

	/** This player's own nudge to the seat position, in metres (X forward, Y left, Z up). Local only. */
	FVector GetSeatNudgeMetres() const { return SeatNudge; }

	/** Combined power/brake lever as this player has it: +1 full power, 0 coast, -1 full service brake. */
	float GetMasterController() const { return MasterController; }

private:
	void FindTrain();
	void BoardOnce();

	/** Puts this character in the state its Seat calls for: walking, or fixed in a seat. Runs everywhere. */
	void ApplySeat();
	FVector SeatedRelativeLocation() const;

	void ReadWalkingInput(APlayerController* PlayerController);
	void ReadSeatedInput(APlayerController* PlayerController, float DeltaSeconds);
	void ReadDrivingInput(APlayerController* PlayerController, float DeltaSeconds);
	void SendControlsIfChanged();
	void ApplyStartLever();

	/**
	 * -PlayTest: a scripted run through what a player does, using the same controls,
	 * with no keyboard: walk towards the cab, take the driver's seat, set the reverser,
	 * power away, brake to a stand, open the doors, ring the bell, stand up and walk.
	 * Each step is logged, so a tram can be tested from the log alone.
	 */
	void RunPlayTest(float DeltaSeconds);
	float PlayTestTime = 0.0f;
	int32 PlayTestStep = 0;

	/**
	 * The play-test's last part: walk the length of the tram, to the back of the rear cab
	 * and then to the back of the front cab, down the middle of whichever section is
	 * underfoot. Where something stops the walk it logs what, then steps round it as a
	 * player would. Returns true once both walks are done (or one is given up).
	 */
	bool WalkTheLength(float DeltaSeconds);
	int32 WalkLeg = 0;
	float WalkLegTime = 0.0f;
	float WalkStalled = 0.0f;
	float WalkStalledTotal = 0.0f;
	double WalkBest = -1e9;
	int32 WalkStops = 0;
	double WalkAimY = 0.0;
	TWeakObjectPtr<const UPrimitiveComponent> WalkFloor;

	UFUNCTION(Server, Reliable)
	void ServerToggleSeat();

	UFUNCTION(Server, Reliable)
	void ServerToggleCabDoor(int32 Door);

	/** Throws the next points ahead of the train the other way. The host finds them itself. */
	UFUNCTION(Server, Reliable)
	void ServerTogglePoints();

	/** The driver rings the bell. */
	UFUNCTION(Server, Unreliable)
	void ServerRingBell();

	UFUNCTION(Server, Reliable)
	void ServerRequestControls(const FOzRailControlRequest& Request);

	UFUNCTION()
	void OnRep_Seat();

	UPROPERTY(VisibleAnywhere, Category = "Player")
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(ReplicatedUsing = OnRep_Seat)
	int32 Seat = INDEX_NONE;

	/** The seat ApplySeat last set this character up for. */
	int32 AppliedSeat = INDEX_NONE;

	TWeakObjectPtr<AOzRailTrainActor> Train;
	bool bBoarded = false;

	/** -LogPlayer: seconds until the next line of where the player is and what they stand on. */
	float PlayerLogCountdown = 0.0f;

	// The driver's controls, as this player has them.
	float MasterController = -1.0f;
	int8 Reverser = 0;
	bool bEmergency = false;
	bool bDoorsOpenLeft = false;
	bool bDoorsOpenRight = false;
	bool bStartLeverApplied = false;
	bool bThrowPointsSoon = false;
	FOzRailControlRequest LastSent;
	bool bHasSent = false;

	// Looking around while seated, relative to the seat.
	float SeatedYaw = 0.0f;
	float SeatedPitch = -5.0f;

	FVector SeatNudge = FVector::ZeroVector;
};
