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

FVector FRailGraph::Departure(FRailEdgeId EdgeId, FRailNodeId AtNode, double Reach) const
{
	check(IsValidEdge(EdgeId) && IsValidNode(AtNode));

	const FRailEdge& Edge = Edges[EdgeId];
	const double Length = Edge.Length();
	FRailPosition Far;
	Far.Edge = EdgeId;
	Far.Distance = Edge.StartNode == AtNode ? FMath::Min(Reach, Length) : FMath::Max(Length - Reach, 0.0);
	return (Locate(Far) - Nodes[AtNode].Position).GetSafeNormal();
}

bool FRailGraph::GetPoints(FRailNodeId Node, FRailPoints& OutPoints) const
{
	if (!IsValidNode(Node))
	{
		return false;
	}
	const TArray<FRailEdgeId>& Here = Nodes[Node].Edges;
	if (Here.Num() != 3)
	{
		return false;
	}

	FVector Out[3];
	for (int32 Index = 0; Index < 3; ++Index)
	{
		Out[Index] = Departure(Here[Index], Node);
	}

	// The common leg runs opposite the other two.
	int32 Common = 0;
	double Lowest = TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const double Score = (Out[Index] | Out[(Index + 1) % 3]) + (Out[Index] | Out[(Index + 2) % 3]);
		if (Score < Lowest)
		{
			Lowest = Score;
			Common = Index;
		}
	}
	if (Lowest >= 0.0)
	{
		return false; // Three ways out at wide angles: not a turnout.
	}

	const int32 A = (Common + 1) % 3;
	const int32 B = (Common + 2) % 3;
	const FVector Through = -Out[Common];
	const bool bAIsNormal = (Out[A] | Through) >= (Out[B] | Through);
	OutPoints.Node = Node;
	OutPoints.Common = Here[Common];
	OutPoints.Normal = Here[bAIsNormal ? A : B];
	OutPoints.Reverse = Here[bAIsNormal ? B : A];
	const FVector Diverging = Out[bAIsNormal ? B : A];
	OutPoints.ReverseSide = (Through.X * Diverging.Y - Through.Y * Diverging.X) >= 0.0 ? 1 : -1;
	return true;
}

bool FRailGraph::SetPoints(FRailNodeId Node, bool bReverse)
{
	FRailPoints Points;
	if (!GetPoints(Node, Points))
	{
		return false;
	}
	if (bReverse)
	{
		ReversedPoints.Add(Node);
	}
	else
	{
		ReversedPoints.Remove(Node);
	}
	return true;
}

bool FRailGraph::FindContinuation(FRailEdgeId From, FRailNodeId AtNode, FRailEdgeId& OutEdge) const
{
	check(IsValidEdge(From) && IsValidNode(AtNode));

	OutEdge = INDEX_NONE;
	const TArray<FRailEdgeId>& Here = Nodes[AtNode].Edges;

	if (Here.Num() <= 2)
	{
		for (const FRailEdgeId Candidate : Here)
		{
			if (Candidate != From)
			{
				OutEdge = Candidate;
			}
		}
		// An edge that loops back to its own start node continues onto itself.
		if (OutEdge == INDEX_NONE && Edges[From].StartNode == Edges[From].EndNode)
		{
			OutEdge = From;
		}
		return OutEdge != INDEX_NONE;
	}

	FRailPoints Points;
	if (GetPoints(AtNode, Points))
	{
		if (From == Points.Common)
		{
			OutEdge = IsPointsReversed(AtNode) ? Points.Reverse : Points.Normal;
		}
		else
		{
			OutEdge = Points.Common;
		}
		return true;
	}

	// A diamond, or anything else with more ways: straight on, if there is a way that is.
	const FVector Travel = -Departure(From, AtNode);
	double Best = 0.5;
	for (const FRailEdgeId Candidate : Here)
	{
		if (Candidate == From)
		{
			continue;
		}
		const double Alignment = Departure(Candidate, AtNode) | Travel;
		if (Alignment > Best)
		{
			Best = Alignment;
			OutEdge = Candidate;
		}
	}
	return OutEdge != INDEX_NONE;
}

double FRailGraph::DistanceToLineEnd(const FRailPosition& Position, int8 Direction, double Limit) const
{
	if (!IsValidEdge(Position.Edge))
	{
		return 0.0;
	}

	FRailEdgeId EdgeId = Position.Edge;
	bool bTowardsEnd = Direction >= 0;
	const FRailEdge& First = Edges[EdgeId];
	const double Distance = FMath::Clamp(Position.Distance, 0.0, First.Length());
	double Along = bTowardsEnd ? First.Length() - Distance : Distance;

	for (int32 Crossings = 0; Crossings < 1000 && Along < Limit; ++Crossings)
	{
		const FRailEdge& Edge = Edges[EdgeId];
		const FRailNodeId Node = bTowardsEnd ? Edge.EndNode : Edge.StartNode;
		FRailEdgeId NextId = INDEX_NONE;
		if (!FindContinuation(EdgeId, Node, NextId))
		{
			return Along;
		}
		const FRailEdge& Next = Edges[NextId];
		const bool bSelfLoop = NextId == EdgeId && Next.StartNode == Next.EndNode;
		bTowardsEnd = bSelfLoop ? bTowardsEnd : Next.StartNode == Node;
		Along += Next.Length();
		EdgeId = NextId;
	}
	return Limit;
}

bool FRailGraph::FindFacingPointsAhead(const FRailPosition& Position, int8 Direction, double Range, FRailNodeId& OutNode, double& OutDistance) const
{
	if (!IsValidEdge(Position.Edge))
	{
		return false;
	}

	FRailEdgeId EdgeId = Position.Edge;
	bool bTowardsEnd = Direction >= 0;
	const FRailEdge& First = Edges[EdgeId];
	const double Distance = FMath::Clamp(Position.Distance, 0.0, First.Length());
	double Along = bTowardsEnd ? First.Length() - Distance : Distance;

	// Bounded like Move, against loops.
	for (int32 Crossings = 0; Crossings < 1000 && Along <= Range; ++Crossings)
	{
		const FRailEdge& Edge = Edges[EdgeId];
		const FRailNodeId Node = bTowardsEnd ? Edge.EndNode : Edge.StartNode;

		FRailPoints Points;
		if (GetPoints(Node, Points) && Points.Common == EdgeId)
		{
			OutNode = Node;
			OutDistance = Along;
			return true;
		}

		FRailEdgeId NextId = INDEX_NONE;
		if (!FindContinuation(EdgeId, Node, NextId))
		{
			return false;
		}
		const FRailEdge& Next = Edges[NextId];
		const bool bSelfLoop = NextId == EdgeId && Next.StartNode == Next.EndNode;
		bTowardsEnd = bSelfLoop ? bTowardsEnd : Next.StartNode == Node;
		Along += Next.Length();
		EdgeId = NextId;
	}
	return false;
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
