#pragma once

#include "CoreMinimal.h"
#include "OzRailTrackActor.h"
#include "OzRailRouteTrack.generated.h"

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
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual bool GetStartPosition(FRailPosition& OutPosition, int8& OutFacing) const override;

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

protected:
	virtual bool AddToGraph(FRailGraph& Graph) override;
	virtual void AddScenery() override;

private:
	struct FPlatform
	{
		FString Name;
		TArray<FVector2D> Outline;

		/** The box that best fits the outline, along its longest direction. */
		void FitBox(FVector2D& OutCentre, FVector2D& OutAlong, double& OutLength, double& OutWidth) const;
	};
	TArray<FPlatform> PlatformOutlines;
	FBox2D TrackBounds = FBox2D(ForceInit);
};
