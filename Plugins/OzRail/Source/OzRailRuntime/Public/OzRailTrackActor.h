#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Track/RailGraph.h"
#include "OzRailTrackActor.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMeshComponent;

/** A platform beside the track, for drawing and for the driver's next-stop display. Sim frame, metres. */
struct FOzRailPlatform
{
	/** Station name, such as "Burleigh Heads". */
	FString Station;

	/** Platform number as signed, such as "1". Empty if it has none. */
	FString Number;

	/** The platform as a box: middle, unit direction along it, length and width. */
	FVector2D Centre = FVector2D::ZeroVector;
	FVector2D Along = FVector2D(1.0, 0.0);
	double Length = 0.0;
	double Width = 0.0;

	/** Height of the track beside it (the platform's top is PlatformTopMetres above this). */
	double BaseZ = 0.0;

	/**
	 * The stop position on the track serving it, if known (OpenStreetMap puts
	 * it where the front of the train stops). Drivers aim to stop with the
	 * train's middle level with Centre, so all its doors are on the platform.
	 */
	FRailPosition Stop;
	bool bHasStop = false;
};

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

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Adds the track to the sim graph if not done yet. Returns false if there is no sim or no track. */
	bool EnsureBuilt();

	/** Whether Node is one this actor added to the graph. */
	bool OwnsNode(FRailNodeId Node) const { return FirstNode != INDEX_NONE && Node >= FirstNode && Node < EndNode; }

	/**
	 * Host only: throws the points at Node, one of this actor's, through the
	 * sim (which refuses while a train stands on them). Clients get the
	 * result by replication. Returns whether they now lie as asked.
	 */
	bool RequestPoints(FRailNodeId Node, bool bReverse);

	/** The track actor that added Node to World's graph, if any. */
	static AOzRailTrackActor* FindOwnerOfNode(const UWorld* World, FRailNodeId Node);

	/** Where the game's first train starts, and which way it faces (+1 towards increasing distance). */
	virtual bool GetStartPosition(FRailPosition& OutPosition, int8& OutFacing) const { return false; }

	/** Rail top above the track centreline, and a low-floor tram's floor above that. Metres. */
	static constexpr double RailTopMetres = 0.3;
	static constexpr double PlatformTopMetres = RailTopMetres + 0.4;

	/** Where the sim frame's origin is on Earth, if this track is a real place. Degrees. */
	virtual bool GetGeoOrigin(double& OutLatitude, double& OutLongitude) const { return false; }

	/** The line speed on an edge this actor added, in km/h; 0 if not known. */
	virtual float GetSpeedLimitKmh(FRailEdgeId Edge) const { return 0.0f; }

	/** The platforms this actor added. */
	const TArray<FOzRailPlatform>& GetPlatforms() const { return Platforms; }

protected:
	virtual void BeginPlay() override;

	/** Adds this actor's track to Graph. Returns false if there is none. */
	virtual bool AddToGraph(FRailGraph& Graph) { return false; }

	/** Called once the track is drawn, to add platforms and the ground. */
	virtual void AddScenery() {}

	/** Draws a platform as a box and records it. */
	void AddPlatform(const FOzRailPlatform& Platform);

	/** A flat ground plane: centre and size in the sim frame, at height Z. */
	void SetGround(const FVector2D& Centre, const FVector2D& Size, double Z);

	/** Draws the ground plane and platform decks in these materials instead of flat colours. Null keeps one as it is. */
	void SetSurfaceMaterials(UMaterialInterface* GroundMaterial, UMaterialInterface* PlatformMaterial);

	/** Edges and nodes this actor added: [FirstEdge, EndEdge), [FirstNode, EndNode). */
	FRailEdgeId FirstEdge = INDEX_NONE;
	FRailEdgeId EndEdge = INDEX_NONE;
	FRailNodeId FirstNode = INDEX_NONE;
	FRailNodeId EndNode = INDEX_NONE;

	const FRailGraph* GetGraph() const;

private:
	void DrawTrack();

	/** Copies ReversedPoints into this machine's graph. */
	void ApplyReversedPoints();

	UFUNCTION()
	void OnRep_ReversedPoints();

	/** This actor's points that are set reverse, as graph node ids; the rest lie normal. Written by the host. */
	UPROPERTY(ReplicatedUsing = OnRep_ReversedPoints)
	TArray<int32> ReversedPoints;

	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UStaticMeshComponent> Ground;

	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UInstancedStaticMeshComponent> Rails;

	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UInstancedStaticMeshComponent> Sleepers;

	UPROPERTY(VisibleAnywhere, Category = "OzRail")
	TObjectPtr<UInstancedStaticMeshComponent> PlatformBoxes;

	TArray<FOzRailPlatform> Platforms;
};
