#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Track/RailGraph.h"
#include "OzRailTestTrack.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMeshComponent;

/**
 * A hand-built oval of track for trying things out before real routes can be
 * imported. Adds the oval to this world's sim graph and draws it with basic
 * shapes: rails, sleepers, a ground plane underneath, and one platform.
 *
 * Every machine builds the same graph from the same two numbers, so edge ids
 * match between host and clients without sending the track.
 */
UCLASS()
class OZRAILRUNTIME_API AOzRailTestTrack : public AActor
{
	GENERATED_BODY()

public:
	AOzRailTestTrack();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Adds the oval to the sim graph if not done yet. Returns its first edge, or INDEX_NONE if there is no sim. */
	FRailEdgeId EnsureBuilt();

	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail", meta = (ClampMin = "10"))
	double StraightLengthMetres = 400.0;

	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail", meta = (ClampMin = "15"))
	double RadiusMetres = 60.0;

protected:
	virtual void BeginPlay() override;

private:
	void BuildVisuals(FRailEdgeId FirstBuiltEdge, FRailEdgeId EndBuiltEdge);

	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UStaticMeshComponent> Ground;

	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UInstancedStaticMeshComponent> Rails;

	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UInstancedStaticMeshComponent> Sleepers;

	/** A platform beside the start of the southern straight, where the test tram starts. */
	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UStaticMeshComponent> Platform;

	FRailEdgeId FirstEdge = INDEX_NONE;
};
