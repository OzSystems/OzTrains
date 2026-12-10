#include "OzRailWorldSubsystem.h"

#include "Engine/World.h"

bool UOzRailWorldSubsystem::HasSimAuthority() const
{
	const UWorld* World = GetWorld();
	return World != nullptr && World->GetNetMode() != NM_Client;
}

void UOzRailWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PreActorTickHandle = FWorldDelegates::OnWorldPreActorTick.AddUObject(this, &UOzRailWorldSubsystem::OnPreActorTick);
}

void UOzRailWorldSubsystem::Deinitialize()
{
	FWorldDelegates::OnWorldPreActorTick.Remove(PreActorTickHandle);
	Super::Deinitialize();
}

void UOzRailWorldSubsystem::OnPreActorTick(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	if (World == GetWorld() && TickType != LEVELTICK_PauseTick && !World->IsPaused() && HasSimAuthority())
	{
		Sim.Advance(DeltaSeconds);
	}
}

void UOzRailWorldSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	// The sim steps in OnPreActorTick.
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
