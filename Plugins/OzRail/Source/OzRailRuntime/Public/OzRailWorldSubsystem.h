#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "World/RailSimWorld.h"
#include "OzRailWorldSubsystem.generated.h"

/**
 * Owns the simulation for a game world.
 *
 * In multiplayer only the host steps the sim. Clients hold the same track
 * graph but never advance it; they show the train, signal and points state
 * the host replicates to them, and send control inputs back as requests.
 * Actors and components read sim state through GetSim() and never keep
 * their own copy of it.
 */
UCLASS()
class OZRAILRUNTIME_API UOzRailWorldSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	FRailSimWorld& GetSim() { return Sim; }
	const FRailSimWorld& GetSim() const { return Sim; }

	/** True on the host and in single player: this machine steps the sim. */
	bool HasSimAuthority() const;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	/**
	 * Steps the sim at the start of each frame, before any actor ticks, so trains drawn
	 * this frame show where it is this frame. (A tickable subsystem ticks after the actors,
	 * which left trains a frame behind, and their motion out of step with uneven frames.)
	 */
	void OnPreActorTick(UWorld* World, ELevelTick TickType, float DeltaSeconds);

	FDelegateHandle PreActorTickHandle;
	FRailSimWorld Sim;
};
