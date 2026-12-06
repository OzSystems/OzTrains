#include "Track/RailGraph.h"

#include "Algo/BinarySearch.h"

FRailNodeId FRailGraph::AddNode(const FVector& Position)
{
	const FRailNodeId NodeId = Nodes.Num();
	Nodes.AddDefaulted();
	Nodes[NodeId].Position = Position;
	return NodeId;
}

FRailEdgeId FRailGraph::AddEdge(FRailNodeId StartNode, FRailNodeId EndNode, TConstArrayView<FVector> IntermediatePoints)
{
	check(IsValidNode(StartNode) && IsValidNode(EndNode));

	const FRailEdgeId EdgeId = Edges.Num();
	Edges.AddDefaulted();
	FRailEdge& Edge = Edges[EdgeId];
	Edge.StartNode = StartNode;
	Edge.EndNode = EndNode;

	Edge.Centreline.Reserve(IntermediatePoints.Num() + 2);
	Edge.Centreline.Add(Nodes[StartNode].Position);
	Edge.Centreline.Append(IntermediatePoints.GetData(), IntermediatePoints.Num());
	Edge.Centreline.Add(Nodes[EndNode].Position);

	Edge.CumulativeLength.Reserve(Edge.Centreline.Num());
	Edge.CumulativeLength.Add(0.0);
	double Running = 0.0;
	for (int32 Index = 1; Index < Edge.Centreline.Num(); ++Index)
	{
		Running += FVector::Dist(Edge.Centreline[Index - 1], Edge.Centreline[Index]);
		Edge.CumulativeLength.Add(Running);
	}

	Nodes[StartNode].Edges.AddUnique(EdgeId);
	Nodes[EndNode].Edges.AddUnique(EdgeId);
	return EdgeId;
}

FVector FRailGraph::Locate(const FRailPosition& Position) const
{
	check(IsValidEdge(Position.Edge));

	const FRailEdge& Edge = Edges[Position.Edge];
	const double Distance = FMath::Clamp(Position.Distance, 0.0, Edge.Length());

	// The segment containing Distance ends at the first centreline point beyond it.
	const int32 LastIndex = Edge.Centreline.Num() - 1;
	const int32 Beyond = static_cast<int32>(Algo::UpperBound(Edge.CumulativeLength, Distance));
	const int32 SegmentEnd = FMath::Clamp(Beyond, 1, LastIndex);

	const double SegmentStartDistance = Edge.CumulativeLength[SegmentEnd - 1];
	const double SegmentLength = Edge.CumulativeLength[SegmentEnd] - SegmentStartDistance;
	const double Alpha = SegmentLength > 1e-9 ? (Distance - SegmentStartDistance) / SegmentLength : 0.0;

	const FVector& From = Edge.Centreline[SegmentEnd - 1];
	const FVector& To = Edge.Centreline[SegmentEnd];
	return From + (To - From) * Alpha;
}
