#include "OzRailTestTrack.h"

#include "Net/UnrealNetwork.h"
#include "Track/RailTestLayouts.h"

namespace
{
	// The platform: its edge clear of the tram's side, beside the tram's start.
	constexpr double PlatformEdgeFromCentre = 1.55;
	constexpr double PlatformWidth = 3.5;
	constexpr double PlatformLength = 60.0;
}

void AOzRailTestTrack::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AOzRailTestTrack, StraightLengthMetres, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(AOzRailTestTrack, RadiusMetres, COND_InitialOnly);
}

bool AOzRailTestTrack::AddToGraph(FRailGraph& Graph)
{
	OzRail::TestLayouts::BuildOval(Graph, StraightLengthMetres, RadiusMetres);
	return true;
}

void AOzRailTestTrack::AddScenery()
{
	const double GroundMargin = 150.0;
	SetGround(FVector2D::ZeroVector, FVector2D(StraightLengthMetres + 2.0 * (RadiusMetres + GroundMargin), 2.0 * (RadiusMetres + GroundMargin)), 0.0);

	// South of the southern straight, from its west end: the train starts here
	// heading east, so this is on its right.
	FOzRailPlatform Platform;
	Platform.Station = TEXT("Test Oval");
	Platform.Number = TEXT("1");
	Platform.Centre = FVector2D(-0.5 * StraightLengthMetres + 0.5 * PlatformLength, -RadiusMetres - PlatformEdgeFromCentre - 0.5 * PlatformWidth);
	Platform.Along = FVector2D(1.0, 0.0);
	Platform.Length = PlatformLength;
	Platform.Width = PlatformWidth;
	AddPlatform(Platform);
}

bool AOzRailTestTrack::GetStartPosition(FRailPosition& OutPosition, int8& OutFacing) const
{
	if (FirstEdge == INDEX_NONE)
	{
		return false;
	}
	// The oval's first edge is the southern straight, running east.
	OutPosition.Edge = FirstEdge;
	OutPosition.Distance = 30.0;
	OutFacing = 1;
	return true;
}
