#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "World/RailSimWorld.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailSimWorldFixedStepTest, "OzRail.Core.World.FixedStep",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailSimWorldFixedStepTest::RunTest(const FString& Parameters)
{
	const double Step = FRailSimWorld::StepSeconds;

	FRailSimWorld World;
	World.Advance(0.5 * Step);
	TestTrue(TEXT("Half a step runs nothing"), World.GetStepCount() == 0);

	World.Advance(2.0 * Step);
	TestTrue(TEXT("Two and a half steps of time runs two steps"), World.GetStepCount() == 2);

	World.Advance(1.0 * Step);
	TestTrue(TEXT("The leftover half step carries over"), World.GetStepCount() == 3);

	World.Advance(-1.0);
	TestTrue(TEXT("Negative time is ignored"), World.GetStepCount() == 3);

	FRailSimWorld Hitched;
	Hitched.Advance(60.0);
	TestTrue(TEXT("A long hitch is capped"), Hitched.GetStepCount() == FRailSimWorld::MaxStepsPerAdvance);

	Hitched.Advance(0.5 * Step);
	TestTrue(TEXT("The backlog from a hitch is dropped"), Hitched.GetStepCount() == FRailSimWorld::MaxStepsPerAdvance);

	return true;
}

#endif
