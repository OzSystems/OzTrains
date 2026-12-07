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

/**
 * A set of points: a node where one track (the common leg) divides in two.
 * A train approaching from the common leg makes a facing move and goes the
 * way the points are set; one coming off either other leg makes a trailing
 * move onto the common leg, whichever way they are set (light rail points
 * can be trailed through).
 */
struct FRailPoints
{
	FRailNodeId Node = INDEX_NONE;
	FRailEdgeId Common = INDEX_NONE;

	/** The straighter way on from the common leg. */
	FRailEdgeId Normal = INDEX_NONE;

	/** The diverging way. */
	FRailEdgeId Reverse = INDEX_NONE;

	/** Which side the diverging way leaves to, for a train facing the points: +1 left, -1 right. */
	int8 ReverseSide = 0;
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

	/** Unit direction of increasing distance at Position. */
	FVector Tangent(const FRailPosition& Position) const;

	/**
	 * The edge a train runs onto after leaving From at AtNode. False at the
	 * end of the line. At points, a facing move goes the way they are set and
	 * a trailing move goes onto the common leg. At a diamond (two tracks
	 * crossing, four edges) a train goes straight across.
	 */
	bool FindContinuation(FRailEdgeId From, FRailNodeId AtNode, FRailEdgeId& OutEdge) const;

	/**
	 * Unit direction in which Edge leaves AtNode, taken from the node to the
	 * point Reach metres along it (or its far end), so a curve that starts
	 * tangent to another track still shows which way it goes.
	 */
	FVector Departure(FRailEdgeId Edge, FRailNodeId AtNode, double Reach = 10.0) const;

	/**
	 * If Node is a set of points (three edges, one of them running opposite
	 * the other two), describes them. Worked out from the track's shape, so
	 * it needs no data beyond the edges.
	 */
	bool GetPoints(FRailNodeId Node, FRailPoints& OutPoints) const;

	/** Whether the points at Node are set for the diverging way. Normal unless set otherwise. */
	bool IsPointsReversed(FRailNodeId Node) const { return ReversedPoints.Contains(Node); }

	/**
	 * Sets the points at Node. Returns false if Node is not points. Changes
	 * should go through FRailSimWorld::RequestPoints, which checks no train
	 * is standing on them.
	 */
	bool SetPoints(FRailNodeId Node, bool bReverse);

	/** Every node whose points are set reverse. */
	const TSet<FRailNodeId>& GetReversedPoints() const { return ReversedPoints; }

	/**
	 * The first points a train at Position would meet facing, travelling in
	 * Direction (+1 towards increasing distance), within Range metres along
	 * the track as the points between are set. OutDistance is to the node.
	 */
	bool FindFacingPointsAhead(const FRailPosition& Position, int8 Direction, double Range, FRailNodeId& OutNode, double& OutDistance) const;

	/**
	 * How far the track goes on from Position in Direction, as the points are
	 * set, before the line ends. Stops counting at Limit and returns Limit.
	 */
	double DistanceToLineEnd(const FRailPosition& Position, int8 Direction, double Limit) const;

	/**
	 * Moves Position by Metres in the direction Facing points (+1 is towards
	 * increasing distance), crossing onto following edges as needed. Facing is
	 * updated when the next edge runs the other way. Returns false if the end
	 * of the line was reached, in which case Position stops there.
	 */
	bool Move(FRailPosition& Position, int8& Facing, double Metres) const;

private:
	/** Index of the centreline point that ends the segment containing Distance. */
	static int32 FindSegmentEnd(const FRailEdge& Edge, double Distance);

	TArray<FRailNode> Nodes;
	TArray<FRailEdge> Edges;

	/** Points set for the diverging way; all others lie normal. */
	TSet<FRailNodeId> ReversedPoints;
};
