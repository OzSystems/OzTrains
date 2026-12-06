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

int32 FRailGraph::FindSegmentEnd(const FRailEdge& Edge, double Distance)
{
	// The segment containing Distance ends at the first centreline point beyond it.
	const int32 LastIndex = Edge.Centreline.Num() - 1;
	const int32 Beyond = static_cast<int32>(Algo::UpperBound(Edge.CumulativeLength, Distance));
	return FMath::Clamp(Beyond, 1, LastIndex);
}

FVector FRailGraph::Locate(const FRailPosition& Position) const
{
	check(IsValidEdge(Position.Edge));

	const FRailEdge& Edge = Edges[Position.Edge];
	const double Distance = FMath::Clamp(Position.Distance, 0.0, Edge.Length());
	const int32 SegmentEnd = FindSegmentEnd(Edge, Distance);

	const double SegmentStartDistance = Edge.CumulativeLength[SegmentEnd - 1];
	const double SegmentLength = Edge.CumulativeLength[SegmentEnd] - SegmentStartDistance;
	const double Alpha = SegmentLength > 1e-9 ? (Distance - SegmentStartDistance) / SegmentLength : 0.0;

	const FVector& From = Edge.Centreline[SegmentEnd - 1];
	const FVector& To = Edge.Centreline[SegmentEnd];
	return From + (To - From) * Alpha;
}

FVector FRailGraph::Tangent(const FRailPosition& Position) const
{
	check(IsValidEdge(Position.Edge));

	const FRailEdge& Edge = Edges[Position.Edge];
	const double Distance = FMath::Clamp(Position.Distance, 0.0, Edge.Length());
	const int32 SegmentEnd = FindSegmentEnd(Edge, Distance);
	return (Edge.Centreline[SegmentEnd] - Edge.Centreline[SegmentEnd - 1]).GetSafeNormal();
}

bool FRailGraph::FindContinuation(FRailEdgeId From, FRailNodeId AtNode, FRailEdgeId& OutEdge) const
{
	check(IsValidEdge(From) && IsValidNode(AtNode));

	OutEdge = INDEX_NONE;
	for (const FRailEdgeId Candidate : Nodes[AtNode].Edges)
	{
		if (Candidate == From)
		{
			continue;
		}
		if (OutEdge != INDEX_NONE)
		{
			// More than one way on: points. Not modelled yet.
			OutEdge = INDEX_NONE;
			return false;
		}
		OutEdge = Candidate;
	}

	// An edge that loops back to its own start node continues onto itself.
	if (OutEdge == INDEX_NONE && Edges[From].StartNode == Edges[From].EndNode)
	{
		OutEdge = From;
	}
	return OutEdge != INDEX_NONE;
}

bool FRailGraph::Move(FRailPosition& Position, int8& Facing, double Metres) const
{
	check(IsValidEdge(Position.Edge));

	// Signed distance still to travel along the current edge.
	double Remaining = Metres * Facing;

	// Bounded so a bad graph (zero-length loops) cannot hang the sim.
	for (int32 Crossings = 0; Crossings < 1000; ++Crossings)
	{
		const FRailEdge& Edge = Edges[Position.Edge];
		const double Length = Edge.Length();
		const double Target = Position.Distance + Remaining;

		if (Target >= 0.0 && Target <= Length)
		{
			Position.Distance = Target;
			return true;
		}

		const bool bOffEnd = Target > Length;
		const FRailNodeId Node = bOffEnd ? Edge.EndNode : Edge.StartNode;
		const double Overshoot = bOffEnd ? Target - Length : -Target;

		FRailEdgeId NextId = INDEX_NONE;
		if (!FindContinuation(Position.Edge, Node, NextId))
		{
			Position.Distance = bOffEnd ? Length : 0.0;
			return false;
		}

		const FRailEdge& Next = Edges[NextId];
		const bool bSelfLoop = NextId == Position.Edge && Next.StartNode == Next.EndNode;
		const bool bEntersAtStart = bSelfLoop ? bOffEnd : Next.StartNode == Node;

		const int8 OldTravel = Remaining > 0.0 ? 1 : -1;
		const int8 NewTravel = bEntersAtStart ? 1 : -1;
		if (OldTravel != NewTravel)
		{
			Facing = static_cast<int8>(-Facing);
		}

		Position.Edge = NextId;
		Position.Distance = bEntersAtStart ? 0.0 : Next.Length();
		Remaining = NewTravel * Overshoot;
	}

	return false;
}
