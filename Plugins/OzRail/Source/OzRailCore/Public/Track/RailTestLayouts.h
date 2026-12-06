#pragma once

#include "CoreMinimal.h"
#include "Track/RailGraph.h"

/**
 * Hand-built track layouts for tests and the dev map. Real routes come from
 * Data/Processed through the editor importers, not from here.
 */
namespace OzRail::TestLayouts
{
	/**
	 * A closed oval centred on the origin: two straights along X joined by two
	 * semicircles. Four edges and four nodes, running anticlockwise seen from
	 * above. The first edge is the southern straight, running east.
	 *
	 * Total length is 2 * StraightLength + 2 * PI * Radius.
	 *
	 * @param PointSpacing  Approximate spacing of centreline points on the curves.
	 * @return The first edge.
	 */
	OZRAILCORE_API FRailEdgeId BuildOval(FRailGraph& Graph, double StraightLength, double Radius, double PointSpacing = 5.0);
}
