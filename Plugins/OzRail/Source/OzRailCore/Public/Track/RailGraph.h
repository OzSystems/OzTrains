#pragma once

#include "CoreMinimal.h"

/**
 * The sim frame, used by everything in OzRailCore: metres, X east, Y north,
 * Z up, relative to the route's origin. OzRailRuntime converts to Unreal units.
 */

/** Index into FRailGraph's nodes or edges. INDEX_NONE means none. */
using FRailNodeId = int32;
using FRailEdgeId = int32;

/** Where edges meet: a plain joint, a set of points, or the end of the line. */
struct FRailNode
{
	FVector Position = FVector::ZeroVector;

	/** Every edge that starts or ends here. */
	TArray<FRailEdgeId> Edges;
};

/** One stretch of track between two nodes, with no points along it. */
struct FRailEdge
{
	FRailNodeId StartNode = INDEX_NONE;
	FRailNodeId EndNode = INDEX_NONE;

	/** Centreline from StartNode to EndNode, including both node positions. */
	TArray<FVector> Centreline;

	/** Distance of each centreline point from the start. Same length as Centreline. */
	TArray<double> CumulativeLength;

	double Length() const
	{
		return CumulativeLength.Num() > 0 ? CumulativeLength.Last() : 0.0;
	}
};

/** A place on the track: an edge, and how far along it from its start node. */
struct FRailPosition
{
	FRailEdgeId Edge = INDEX_NONE;
	double Distance = 0.0;

	bool IsValid() const
	{
		return Edge != INDEX_NONE;
	}
};

/** The track layout as nodes and edges. Trains are positions on this graph. */
class OZRAILCORE_API FRailGraph
{
public:
	FRailNodeId AddNode(const FVector& Position);

	/**
	 * Adds an edge between two existing nodes. IntermediatePoints are the
	 * centreline points between the nodes, in order from StartNode to EndNode.
	 */
	FRailEdgeId AddEdge(FRailNodeId StartNode, FRailNodeId EndNode, TConstArrayView<FVector> IntermediatePoints = TConstArrayView<FVector>());

	int32 NumNodes() const { return Nodes.Num(); }
	int32 NumEdges() const { return Edges.Num(); }

	bool IsValidNode(FRailNodeId Node) const { return Nodes.IsValidIndex(Node); }
	bool IsValidEdge(FRailEdgeId Edge) const { return Edges.IsValidIndex(Edge); }

	const FRailNode& GetNode(FRailNodeId Node) const { return Nodes[Node]; }
	const FRailEdge& GetEdge(FRailEdgeId Edge) const { return Edges[Edge]; }

	/** Point on the centreline at Position. Distance is clamped to the edge. */
	FVector Locate(const FRailPosition& Position) const;

private:
	TArray<FRailNode> Nodes;
	TArray<FRailEdge> Edges;
};
