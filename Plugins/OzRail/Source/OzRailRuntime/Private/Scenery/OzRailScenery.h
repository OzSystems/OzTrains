#pragma once

#include "CoreMinimal.h"
#include "OzRailTrackActor.h"

class FJsonObject;
class FOzHeightmap;
class FOzMeshBuilder;

/**
 * Builds what stands around a route's track out of simple shapes: the
 * stations, the overhead line, and (from a route's scenery.json) the streets,
 * buildings, parks, trees and street furniture. Used by AOzRailRouteTrack.
 *
 * Solid gets what people should bump into (buildings, kerbs, the station);
 * Detail gets the rest (road paint, wires, trees).
 */
namespace OzRail::Scenery
{
	struct FInputs
	{
		/** Data/Processed/<route>/scenery.json; may be null, leaving only the stations and overhead line. */
		TSharedPtr<FJsonObject> Scenery;
		TArray<FOzRailPlatform> Platforms;
		const FRailGraph* Graph = nullptr;
		int32 FirstEdge = INDEX_NONE;
		int32 EndEdge = INDEX_NONE;

		/** Track to draw that is not in the graph, such as crossovers. */
		TArray<TArray<FVector>> VisualTracks;

		/** Graph nodes where a line ends at a buffer stop. */
		TArray<int32> BufferStops;

		/**
		 * Real surroundings come from elsewhere (photo tiles): build only the
		 * railway corridor (track, stations, overhead, platform furniture), not
		 * the streets, ground, buildings and trees from scenery.json.
		 */
		bool bCorridorOnly = false;

		/** The real ground (heightmap.json); null or invalid for flat ground. Everything is draped on it. */
		const FOzHeightmap* Ground = nullptr;

		/** Where to build the ground itself; invalid for all of the heightmap. */
		FBox2D TerrainBounds = FBox2D(ForceInit);

		/**
		 * Puts a model in place of a simple procedural tree or plant, if there is one
		 * for Kind ("broadleaf", "pine", "shrub"): standing at Foot, in the sim frame on
		 * the ground, with Seed to vary which model and how it is turned. Returns false
		 * for the procedural one instead. Unset: procedural everywhere.
		 */
		TFunction<bool(const FString& Kind, const FVector& Foot, uint32 Seed)> PlaceModel;
	};

	/**
	 * The terrain mesh uses every TerrainStep-th heightmap sample; draping uses
	 * the same triangles (FOzHeightmap::OnGrid) so everything sits on it.
	 */
	constexpr int32 TerrainStep = 3;

	void Build(const FInputs& Inputs, FOzMeshBuilder& Solid, FOzMeshBuilder& Detail);
}
