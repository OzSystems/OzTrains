#include "World/RailSimWorld.h"

void FRailSimWorld::Advance(double DeltaSeconds)
{
	if (DeltaSeconds <= 0.0)
	{
		return;
	}

	Accumulator += DeltaSeconds;

	int32 StepsRun = 0;
	while (Accumulator >= StepSeconds && StepsRun < MaxStepsPerAdvance)
	{
		Step();
		Accumulator -= StepSeconds;
		++StepsRun;
	}

	// After a long hitch, drop the backlog instead of trying to catch up.
	if (Accumulator >= StepSeconds)
	{
		Accumulator = 0.0;
	}
}

void FRailSimWorld::Step()
{
	// Vehicles, signalling and traffic are stepped from here as they are added.
	++StepCount;
}
