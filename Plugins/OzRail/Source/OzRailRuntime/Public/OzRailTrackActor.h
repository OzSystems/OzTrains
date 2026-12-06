#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Track/RailGraph.h"
#include "OzRailTrackActor.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMeshComponent;

/**
 * Track in a world: adds its piece of track to the sim's graph and draws it.
 * Subclasses say where the track comes from; this draws rails, sleepers,
 * platforms and a ground plane with basic shapes.
 *
 * Every machine builds the same graph from the same inputs, so edge ids match
 * between host and clients without sending the track.
 */
UCLASS(Abstract)
class OZRAILRUNTIME_API AOzRailTrackActor : public AActor
{
	GENERATED_BODY()

public:
	AOzRailTrackActor();

	/** Adds the track to the sim graph if not done yet. Returns false if there is no sim or no track. */
	bool EnsureBuilt();

	/** Where the game's first train starts, and which way it faces (+1 towards increasing distance). */
	virtual bool GetStartPosition(FRailPosition& OutPosition, int8& OutFacing) const { return false; }

	/** Rail top above the track centreline, and a low-floor tram's floor above that. Metres. */
	static constexpr double RailTopMetres = 0.3;
	static constexpr double PlatformTopMetres = RailTopMetres + 0.4;

protected:
	virtual void BeginPlay() override;

	/** Adds this actor's track to Graph. Returns false if there is none. */
	virtual bool AddToGraph(FRailGraph& Graph) { return false; }

	/** Called once the track is drawn, to add platforms and the ground. */
	virtual void AddScenery() {}

	/** A platform as a box: centre and direction along it in the sim frame, length and width in metres. */
	void AddPlatform(const FVector2D& Centre, const FVector2D& Along, double Length, double Width);

	/** A flat ground plane: centre and size in the sim frame, at height Z. */
	void SetGround(const FVector2D& Centre, const FVector2D& Size, double Z);

	/** Edges this actor added: [FirstEdge, EndEdge). */
	FRailEdgeId FirstEdge = INDEX_NONE;
	FRailEdgeId EndEdge = INDEX_NONE;

	const FRailGraph* GetGraph() const;

private:
	void DrawTrack();

	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UStaticMeshComponent> Ground;

	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UInstancedStaticMeshComponent> Rails;

	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UInstancedStaticMeshComponent> Sleepers;

	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UInstancedStaticMeshComponent> Platforms;
};
