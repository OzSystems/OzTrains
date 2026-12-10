#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Net/OzRailNetTypes.h"
#include "OzRailVehicleModel.h"
#include "Vehicle/RailVehicle.h"
#include "OzRailTrainActor.generated.h"

class APawn;
class UStaticMesh;
class UStaticMeshComponent;
class UOzRailWorldSubsystem;

/**
 * Shows one sim vehicle in the world.
 *
 * On the host it owns a vehicle in the sim and copies that vehicle's state
 * into a replicated property every frame. On clients it only draws: it takes
 * the replicated state and runs it forward at the replicated speed until the
 * next update arrives. Either way the sim state is the truth; this actor's
 * transform is derived from it and never written back.
 */
UCLASS()
class OZRAILRUNTIME_API AOzRailTrainActor : public AActor
{
	GENERATED_BODY()

public:
	AOzRailTrainActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Tick(float DeltaSeconds) override;

	/** Rings the warning bell for everyone (called on the host). */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastRingBell();

	/** Where the vehicle is put on the track, on the host. Set before BeginPlay. */
	UPROPERTY(EditAnywhere, Category = "OzRail")
	int32 StartEdge = 0;

	UPROPERTY(EditAnywhere, Category = "OzRail")
	double StartDistanceMetres = 30.0;

	/** +1 to face towards increasing distance along StartEdge, -1 the other way. */
	UPROPERTY(EditAnywhere, Category = "OzRail")
	int8 StartFacing = 1;

	/**
	 * The vehicle's model: body and door leaves. Fitted automatically: laid
	 * along the track, centred on the vehicle, wheels on the rail, and scaled
	 * to the vehicle's length if it was imported at the wrong scale. If unset
	 * or missing, a box stands in. Set before BeginPlay; replicated so clients
	 * show the same model.
	 */
	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail|Appearance")
	TSoftObjectPtr<UOzRailVehicleModel> Model;

	/** Turns the model end for end, if it was built facing backwards. */
	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail|Appearance")
	bool bReverseBodyMesh = false;

	/**
	 * The driver's eye position, in metres from the vehicle's centre at rail-top
	 * height: X forward, Y left, Z up. Depends on the model, so set per vehicle.
	 * Set before BeginPlay.
	 */
	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail|Cab")
	FVector DriverEyeMetres = FVector(20.15, 0.0, 1.65);

	/** One seat: the driver's, in the front cab. */
	static constexpr int32 NumSeats = 1;

	/** Cab doors: 0 at the front cab, 1 at the rear. */
	static constexpr int32 NumCabDoors = 2;

	/** The cab door within MaxDistance (cm) of WorldLocation, or INDEX_NONE. Only doors the model has count. */
	int32 FindCabDoorNear(const FVector& WorldLocation, double MaxDistance) const;

	bool IsCabDoorOpen(int32 Door) const { return (CabDoorsOpen & (1 << Door)) != 0; }

	/** Host only. */
	void ToggleCabDoor(int32 Door);

	/** Where a seated player's eyes are, relative to GetSeatParent (this actor's space, with the vehicle straight). */
	FTransform GetSeatEyeTransform(int32 Seat) const;

	/** What a seated player rides on: the section the seat is in, for a vehicle that bends; else the actor itself. */
	USceneComponent* GetSeatParent(int32 Seat) const;

	/**
	 * For testing: traces down every 2 cm along the aisle, cab to cab, as the sections are
	 * posed now, and logs what is underfoot: which section, how far above or below its
	 * floor, and any gap or step a player would fall through or trip on. -CheckAisle logs
	 * it once where the train starts.
	 */
	void LogAisleFloor(const TCHAR* When) const;

	/** Where a player joining the game is put, relative to this actor: in the saloon, behind the cab. */
	FVector GetBoardingLocation() const;

	/**
	 * The free seat whose eye position is nearest WorldLocation, within
	 * MaxDistance (cm), if WorldLocation is in the cab: through the cab door,
	 * where the model has one. Else INDEX_NONE.
	 */
	int32 FindFreeSeatNear(const FVector& WorldLocation, double MaxDistance) const;

	/** Host only. Puts Pawn in Seat if it is free. */
	bool TrySit(APawn* Pawn, int32 Seat);

	/** Host only. Takes Pawn out of whichever seat it is in. */
	void Stand(APawn* Pawn);

	/** Who is in Seat, or null. Replicated, so every player knows. */
	APawn* GetSeatOccupant(int32 Seat) const;
	int32 GetSeatOf(const APawn* Pawn) const;
	APawn* GetDriver() const { return GetSeatOccupant(0); }

	/**
	 * Host only: passes a control request to this vehicle in the sim. Only the
	 * player in the driver's seat can drive; requests from anyone else are
	 * ignored. Returns whether the request was applied.
	 */
	bool RequestControls(const FOzRailControlRequest& Request, const APawn* Requester);

	/** Latest state: from the sim on the host, as replicated on clients. */
	const FOzRailVehicleNetState& GetVehicleState() const { return VehicleState; }

	/**
	 * The next points this train would meet facing, the way it is moving (or,
	 * standing, the way its reverser is set), within Range metres of its
	 * leading end. OutFrontDistance is from the leading end; below about 3 m
	 * the train is on them, so they cannot be thrown.
	 */
	bool FindPointsAhead(double Range, FRailNodeId& OutNode, double& OutFrontDistance) const;

	/** How far ahead of its leading end a driver can set points. */
	static constexpr double PointsControlRange = 400.0;

	const FRailVehicleSpec& GetSpec() const { return Spec; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UOzRailWorldSubsystem* GetRail() const;

	/** Host: puts the vehicle in the sim once the track it starts on exists. */
	void TryAddToSim();

	void UpdateTransform();

	/** Sets up the Body component and door leaves from Model, or the placeholder box if there is none. */
	void ApplyModel();

	/** Moves the door leaves: passenger doors from the sim, cab doors towards their replicated state. */
	void UpdateDoors(float DeltaSeconds);

	UFUNCTION()
	void OnRep_VehicleState();

	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UStaticMeshComponent> Body;

	/** Its sounds: drive, squeal, clacks, doors, bell. */
	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<class UOzRailTrainSounds> Sounds;

	/** Something to stand on in the placeholder box, which has no collision of its own (players are inside it). */
	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<class UBoxComponent> PlaceholderFloor;

	/** One per door leaf in Model, attached to Body. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> DoorLeaves;

	/** For each of DoorLeaves: how it opens, which side of the vehicle it is on, and for cab doors which cab. */
	TArray<FOzRailDoorLeafModel> DoorLeafModels;
	TArray<ERailSide> DoorLeafSides;
	TArray<int32> DoorLeafCab;

	/** A section of an articulated body: where it runs along the vehicle, its bogie, its joints. Metres along the actor's X. */
	struct FSection
	{
		double Min = 0.0;
		double Max = 0.0;
		bool bBogie = false;
		double Bogie = 0.0;
		double JointBack = 0.0;
		double JointFront = 0.0;
	};

	/** The sections, back (lowest X) to front, and for each its pivot (posed on the track) and mesh. */
	TArray<FSection> Sections;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> SectionPivots;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> SectionMeshes;

	bool bLoggedSectionPose = false;

	/** Builds the sections from Model (none for a rigid model). */
	void BuildSections(const class UOzRailVehicleModel& LoadedModel);

	/** The part a piece modelled in the body's space at ActorX (metres) hangs off: its section's mesh, or Body. */
	USceneComponent* PartAt(double ActorX) const;

	/** Poses each section on the track: bogie sections at their bogies, the others between their neighbours' joints. */
	void PoseSections(const class FRailGraph& Graph);

	/** Bit per cab door: open. Replicated; each machine swings the door itself. */
	UPROPERTY(Replicated)
	uint8 CabDoorsOpen = 0;

	/** How far each cab door has swung, 0 to 1, here. */
	float CabDoorSwing[NumCabDoors] = { 0.0f, 0.0f };

	UPROPERTY(ReplicatedUsing = OnRep_VehicleState)
	FOzRailVehicleNetState VehicleState;

	/** NumSeats entries; null where a seat is empty. */
	UPROPERTY(Replicated)
	TArray<TObjectPtr<APawn>> SeatOccupants;

	/** What is drawn. The sim's state on the host; extrapolated from VehicleState on clients. */
	FRailVehicleState DisplayState;

	FRailVehicleSpec Spec;
	FRailVehicleId VehicleId = INDEX_NONE;
};
