#include "OzRailWorldSubsystem.h"

#include "Engine/World.h"

bool UOzRailWorldSubsystem::HasSimAuthority() const
{
	const UWorld* World = GetWorld();
	return World != nullptr && World->GetNetMode() != NM_Client;
}

void UOzRailWorldSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (HasSimAuthority())
	{
		Sim.Advance(DeltaTime);
	}
}

TStatId UOzRailWorldSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UOzRailWorldSubsystem, STATGROUP_Tickables);
}

bool UOzRailWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	// Run in game and Play In Editor, not in the editor viewport or previews.
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}
