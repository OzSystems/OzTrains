#pragma once

#include "CoreMinimal.h"
#include "OzRailTrackActor.h"
#include "OzRailRouteTrack.generated.h"

class FJsonObject;
class FOzHeightmap;
class UMaterialInterface;
class UProceduralMeshComponent;

/**
 * A real route's track, from Data/Processed/<Route>: track_graph.json for the
 * track and stops.json for the platforms. The sim frame's origin is the
 * route's origin (see route.json), so the world lines up with anything else
 * placed by the same origin, such as Cesium's georeference.
 *
 * Reads the files at runtime from the project folder. That suits development;
 * an editor importer turning them into assets comes before packaging.
 */
UCLASS()
class OZRAILRUNTIME_API AOzRailRouteTrack : public AOzRailTrackActor
{
	GENERATED_BODY()

public:
	AOzRailRouteTrack();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual bool GetStartPosition(FRailPosition& OutPosition, int8& OutFacing) const override;
	virtual float GetSpeedLimitKmh(FRailEdgeId Edge) const override;
	virtual bool GetGeoOrigin(double& OutLatitude, double& OutLongitude) const override;

	/** Folder under Data/Processed. */
	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail")
	FString Route = TEXT("glink");

	/** The train starts beside this platform (its name in stops.json)... */
	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail")
	FString StartPlatform = TEXT("Burleigh Heads station, platform 1");

	/** ...facing north if true, else south. */
	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail")
	bool bStartNorthbound = true;

	/** A flat ground plane at road level under the track. Off when real terrain (Cesium) is in the map. */
	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail")
	bool bGroundPlane = true;

	/**
	 * Build the stations, the overhead line and, from scenery.json, the streets,
	 * buildings and trees around the track. Off to see the track alone.
	 */
	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail")
	bool bScenery = true;

	/**
	 * What the scenery is drawn with: lit vertex colours (Tools/scripts/make_scenery_material.py).
	 * Loaded when the scenery is built, not with the class, so tools can remake it.
	 */
	UPROPERTY(EditAnywhere, Category = "OzRail")
	TSoftObjectPtr<UMaterialInterface> SceneryMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/OzTrains/Environment/M_OzVertexColour.M_OzVertexColour")));

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual bool AddToGraph(FRailGraph& Graph) override;
	virtual void AddScenery() override;

private:
	struct FPlatform
	{
		FString Name;
		FString Number;
		TArray<FVector2D> Outline;
		FRailPosition Stop;
		bool bHasStop = false;

		/** The box that best fits the outline, along its longest direction. */
		void FitBox(FVector2D& OutCentre, FVector2D& OutAlong, double& OutLength, double& OutWidth) const;
	};
	void BuildScenery();

	/** Things to walk into, and things not to. */
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> SolidScenery;

	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> DetailScenery;

	/** Trees and plants from models (Tools/scripts/import_models.ps1), one instanced component per model. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UHierarchicalInstancedStaticMeshComponent>> Vegetation;

	TArray<FPlatform> PlatformOutlines;

	/** The map streams real surroundings (a Cesium tileset). */
	bool bPhotoTiles = false;

	/** Photo tiles with no scenery area to cut out of them: build only the railway corridor. */
	bool bCorridorOnly = false;

	TSharedPtr<FJsonObject> SceneryJson;

	/** The area scenery.json covers, where photo tiles are cut away. Invalid if it gives none. */
	FBox2D SceneryBounds = FBox2D(ForceInit);

	/** The real ground (heightmap.json), levelled under the track; null if the route has none. */
	TSharedPtr<FOzHeightmap> Ground;

	/** Height of the ground at (X, Y) in the sim frame, on the terrain mesh's triangles; 0 with no heightmap. */
	double GroundHeight(double X, double Y) const;

	/**
	 * Raises or lowers the map's Cesium georeference until the tiles' ground
	 * meets ours (the LiDAR terrain, or rail top beside the track), by tracing
	 * down onto the tiles as they stream in. Reflection only, so the plugin is
	 * not a dependency.
	 */
	void AlignPhotoTiles();

	/**
	 * Hides photo tiles that lie wholly inside SceneryBounds, where our own
	 * scenery is, and stops them colliding. Uses "hidden in game", which
	 * Cesium leaves alone (it shows and hides tiles with visibility).
	 */
	void HideTilesOverScenery();
	FTimerHandle HideTilesTimer;
	FTimerHandle AlignTimer;
	int32 AlignAttempts = 0;
	int32 AlignSteady = 0;
	double AlignFirstHeight = TNumericLimits<double>::Lowest();

	/** route.json's origin, in degrees. */
	double OriginLatitude = 0.0;
	double OriginLongitude = 0.0;
	bool bHasOrigin = false;

	/** Line speeds by graph edge, from OpenStreetMap's maxspeed. */
	TMap<FRailEdgeId, float> SpeedLimits;

	/** Track drawn but not in the graph (crossovers, until points are modelled). */
	TArray<TArray<FVector>> VisualTracks;

	/** Graph nodes where the line ends at a buffer stop. */
	TArray<FRailNodeId> BufferStopNodes;
	FBox2D TrackBounds = FBox2D(ForceInit);
};
