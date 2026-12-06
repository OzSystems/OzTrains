#pragma once

#include "CoreMinimal.h"
#include "Track/RailGraph.h"

/**
 * One running simulation: the track graph and, later, the trains, signalling
 * and timetable on it.
 *
 * The sim advances in fixed steps so it behaves the same at any frame rate.
 * Whatever drives it (OzRailRuntime in game, a test, a server) calls Advance
 * with real elapsed time and the world runs as many whole steps as fit.
 */
class OZRAILCORE_API FRailSimWorld
{
public:
	/** Length of one sim step, in seconds. */
	static constexpr double StepSeconds = 1.0 / 60.0;

	/** Most steps one Advance call will run. Beyond this the backlog is dropped. */
	static constexpr int32 MaxStepsPerAdvance = 10;

	void Advance(double DeltaSeconds);

	int64 GetStepCount() const { return StepCount; }
	double GetTimeSeconds() const { return static_cast<double>(StepCount) * StepSeconds; }

	FRailGraph& GetGraph() { return Graph; }
	const FRailGraph& GetGraph() const { return Graph; }

private:
	void Step();

	FRailGraph Graph;
	double Accumulator = 0.0;
	int64 StepCount = 0;
};
