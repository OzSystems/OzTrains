#include "Track/RailTestLayouts.h"

namespace OzRail::TestLayouts
{
	namespace
	{
		/** Points strictly between the ends of an arc, anticlockwise from StartAngle by PI. */
		TArray<FVector> SemicirclePoints(const FVector& Centre, double Radius, double StartAngle, double PointSpacing)
		{
			const int32 Segments = FMath::Max(2, FMath::CeilToInt32(UE_DOUBLE_PI * Radius / FMath::Max(PointSpacing, 0.1)));

			TArray<FVector> Points;
			Points.Reserve(Segments - 1);
			for (int32 Index = 1; Index < Segments; ++Index)
			{
				const double Angle = StartAngle + UE_DOUBLE_PI * Index / Segments;
				Points.Add(Centre + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0) * Radius);
			}
			return Points;
		}
	}

	FRailEdgeId BuildOval(FRailGraph& Graph, double StraightLength, double Radius, double PointSpacing)
	{
		const double HalfStraight = 0.5 * StraightLength;

		const FRailNodeId SouthWest = Graph.AddNode(FVector(-HalfStraight, -Radius, 0.0));
		const FRailNodeId SouthEast = Graph.AddNode(FVector(HalfStraight, -Radius, 0.0));
		const FRailNodeId NorthEast = Graph.AddNode(FVector(HalfStraight, Radius, 0.0));
		const FRailNodeId NorthWest = Graph.AddNode(FVector(-HalfStraight, Radius, 0.0));

		const FRailEdgeId First = Graph.AddEdge(SouthWest, SouthEast);
		Graph.AddEdge(SouthEast, NorthEast, SemicirclePoints(FVector(HalfStraight, 0.0, 0.0), Radius, -0.5 * UE_DOUBLE_PI, PointSpacing));
		Graph.AddEdge(NorthEast, NorthWest);
		Graph.AddEdge(NorthWest, SouthWest, SemicirclePoints(FVector(-HalfStraight, 0.0, 0.0), Radius, 0.5 * UE_DOUBLE_PI, PointSpacing));

		return First;
	}
}
