#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Net/OzRailNetTypes.h"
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

	/** Where the vehicle is put on the track, on the host. Set before BeginPlay. */
	UPROPERTY(EditAnywhere, Category = "OzRail")
	int32 StartEdge = 0;

	UPROPERTY(EditAnywhere, Category = "OzRail")
	double StartDistanceMetres = 30.0;

	/**
	 * The vehicle's model. Fitted automatically: laid along the track, centred
	 * on the vehicle, wheels on the rail, and scaled to the vehicle's length if
	 * it was imported at the wrong scale. If unset or missing, a box stands in.
	 * Set before BeginPlay; replicated so clients show the same model.
	 */
	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail|Appearance")
	TSoftObjectPtr<UStaticMesh> BodyMesh;

	/** Turns the model end for end, if it was built facing backwards. */
	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail|Appearance")
	bool bReverseBodyMesh = false;

	/**
	 * Host only: passes a control request to this vehicle in the sim.
	 *
	 * One player drives each vehicle. The first to send a request while the
	 * driver's seat is empty takes it; requests from anyone else are ignored.
	 * Returns whether the request was applied.
	 */
	bool RequestControls(const FOzRailControlRequest& Request, const APawn* Requester);

	/** Whoever is in the driver's seat, or null. Replicated, so every player knows. */
	APawn* GetDriver() const;

	/** Latest state: from the sim on the host, as replicated on clients. */
	const FOzRailVehicleNetState& GetVehicleState() const { return VehicleState; }

	const FRailVehicleSpec& GetSpec() const { return Spec; }

	/** Where a player sits, relative to this actor. Seat 0 is the driver's. */
	FTransform GetCabSeatTransform(int32 Seat) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UOzRailWorldSubsystem* GetRail() const;

	/** Host: puts the vehicle in the sim once the track it starts on exists. */
	void TryAddToSim();

	void UpdateTransform();

	/** Puts BodyMesh on the Body component, or the placeholder box if there is none. */
	void ApplyBodyMesh();

	UFUNCTION()
	void OnRep_VehicleState();

	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(ReplicatedUsing = OnRep_VehicleState)
	FOzRailVehicleNetState VehicleState;

	UPROPERTY(Replicated)
	TObjectPtr<APawn> Driver;

	/** What is drawn. The sim's state on the host; extrapolated from VehicleState on clients. */
	FRailVehicleState DisplayState;

	FRailVehicleSpec Spec;
	FRailVehicleId VehicleId = INDEX_NONE;
};
