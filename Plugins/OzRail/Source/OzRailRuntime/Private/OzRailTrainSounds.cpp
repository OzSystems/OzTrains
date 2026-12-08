#include "OzRailTrainSounds.h"

#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "OzRailTrainActor.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

namespace
{
	/** A piecewise-linear curve through (x, y) points, as Transport Fever's sound sets give them. */
	float Curve(std::initializer_list<FVector2f> Points, float X)
	{
		const FVector2f* Previous = nullptr;
		for (const FVector2f& Point : Points)
		{
			if (X <= Point.X)
			{
				return Previous == nullptr ? Point.Y : FMath::GetMappedRangeValueClamped(FVector2f(Previous->X, Point.X), FVector2f(Previous->Y, Point.Y), X);
			}
			Previous = &Point;
		}
		return Previous != nullptr ? Previous->Y : 0.0f;
	}

	USoundBase* LoadSound(const FSoftObjectPath& Path)
	{
		return Path.IsNull() ? nullptr : Cast<USoundBase>(Path.TryLoad());
	}

	// Metres back from the leading bogie to each of the others on a G:link Flexity 2, roughly.
	constexpr float BogieOffsets[] = { 0.0f, 11.5f, 26.0f, 37.5f };
}

UOzRailTrainSounds::UOzRailTrainSounds()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UOzRailTrainSounds::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	// Heard full strength anywhere on board (the tram is 45 m long), fading out over 80 m beyond.
	Attenuation = NewObject<USoundAttenuation>(this);
	Attenuation->Attenuation.bAttenuate = true;
	Attenuation->Attenuation.bSpatialize = true;
	Attenuation->Attenuation.AttenuationShape = EAttenuationShape::Sphere;
	Attenuation->Attenuation.AttenuationShapeExtents = FVector(2500.0f, 0.0f, 0.0f);
	Attenuation->Attenuation.FalloffDistance = 8000.0f;

	USoundBase* Drive = LoadSound(DriveSound);
	Rumble = MakeLoop(Drive, TEXT("Rumble"));
	Run = MakeLoop(Drive, TEXT("Run"));
	Whine = MakeLoop(LoadSound(SlowSound), TEXT("Whine"));
	Squeal = MakeLoop(LoadSound(SquealSound), TEXT("Squeal"));
	for (const FSoftObjectPath& Path : ClackSounds)
	{
		if (USoundBase* Clack = LoadSound(Path))
		{
			Clacks.Add(Clack);
		}
	}
	Bell = LoadSound(BellSound);
	DoorOpen = LoadSound(DoorOpenSound);
	DoorClose = LoadSound(DoorCloseSound);
}

UAudioComponent* UOzRailTrainSounds::MakeLoop(USoundBase* Sound, const TCHAR* Name)
{
	if (Sound == nullptr)
	{
		return nullptr;
	}
	UAudioComponent* Component = NewObject<UAudioComponent>(GetOwner(), Name);
	Component->SetupAttachment(GetOwner()->GetRootComponent());
	Component->SetSound(Sound);
	Component->AttenuationSettings = Attenuation;
	Component->bAutoActivate = false;
	Component->RegisterComponent();
	Component->SetVolumeMultiplier(0.0f);
	Component->Play();
	return Component;
}

void UOzRailTrainSounds::PlayAt(USoundBase* Sound, const FVector& LocalOffset, float Volume, float Pitch)
{
	if (Sound != nullptr && GetOwner() != nullptr)
	{
		UGameplayStatics::SpawnSoundAttached(Sound, GetOwner()->GetRootComponent(), NAME_None, LocalOffset,
			EAttachLocation::KeepRelativeOffset, true, Volume, Pitch, 0.0f, Attenuation);
	}
}

void UOzRailTrainSounds::RingBell()
{
	// At the leading end; the actor faces the way the tram runs.
	PlayAt(Bell, FVector(2100.0f, 0.0f, 250.0f), 1.0f, 1.0f);
}

void UOzRailTrainSounds::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const AOzRailTrainActor* Train = Cast<AOzRailTrainActor>(GetOwner());
	if (Train == nullptr || Attenuation == nullptr || DeltaTime <= 0.0f)
	{
		return;
	}
	const FOzRailVehicleNetState& State = Train->GetVehicleState();
	const float Speed = FMath::Abs(State.Speed);
	const float Speed01 = FMath::Clamp(Speed / (70.0f / 3.6f), 0.0f, 1.0f);

	// The drive, mixed as the Transport Fever G:link sound set mixes it.
	const auto Set = [](UAudioComponent* Component, float Volume, float Pitch)
	{
		if (Component != nullptr)
		{
			Component->SetVolumeMultiplier(Volume);
			Component->SetPitchMultiplier(Pitch);
		}
	};
	const bool bMoving = Speed > 0.05f || State.Power > 0.01f;
	Set(Rumble, bMoving ? Curve({ { 0.0f, 0.5f }, { 0.15f, 0.0f } }, Speed01) : 0.0f, 0.5f);
	Set(Whine, Curve({ { 0.0f, 0.0f }, { 0.15f, 1.0f }, { 0.3f, 1.2f }, { 0.6f, 1.2f }, { 0.75f, 0.5f }, { 0.8f, 0.0f } }, Speed01), 1.0f);
	Set(Run, Curve({ { 0.0f, 0.0f }, { 1.0f, 1.2f } }, Speed01), Curve({ { 0.0f, 0.6f }, { 0.6f, 0.8f }, { 1.0f, 1.0f } }, Speed01));

	// Wheel squeal on tight curves: how fast the tram turns for the distance it covers.
	const float Yaw = Train->GetActorRotation().Yaw;
	float Target = 0.0f;
	if (bHaveYaw && Speed > 1.5f)
	{
		const float Curvature = FMath::DegreesToRadians(FMath::Abs(FMath::FindDeltaAngleDegrees(LastYaw, Yaw))) / (Speed * DeltaTime);
		Target = FMath::Clamp((Curvature * 60.0f - 1.0f) * 2.0f, 0.0f, 1.0f) * FMath::Clamp(Speed / 5.0f, 0.0f, 1.0f) * 0.7f;
	}
	LastYaw = Yaw;
	bHaveYaw = true;
	SquealLevel = FMath::FInterpTo(SquealLevel, Target, DeltaTime, 3.0f);
	Set(Squeal, SquealLevel, 1.0f);

	// Clacks over each point or join (where one graph edge meets the next), one per bogie.
	if (State.Edge != LastEdge)
	{
		if (LastEdge != INDEX_NONE && Speed > 0.5f && Clacks.Num() > 0)
		{
			for (const float Offset : BogieOffsets)
			{
				PendingClacks.Add(Offset / Speed);
			}
		}
		LastEdge = State.Edge;
	}
	for (int32 Index = PendingClacks.Num() - 1; Index >= 0; --Index)
	{
		PendingClacks[Index] -= DeltaTime;
		if (PendingClacks[Index] <= 0.0f)
		{
			PendingClacks.RemoveAtSwap(Index);
			PlayAt(Clacks[FMath::RandRange(0, Clacks.Num() - 1)], FVector::ZeroVector, 0.6f, FMath::FRandRange(0.95f, 1.05f));
		}
	}

	// Doors: the sound for each side as its doors are told to open or shut.
	const bool bOpen[2] = { State.bDoorsOpenLeft, State.bDoorsOpenRight };
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (bOpen[Side] != bDoorsWereOpen[Side])
		{
			// Unreal's +Y is to the right of a vehicle facing +X.
			const FVector Where(0.0f, Side == 0 ? -140.0f : 140.0f, 150.0f);
			PlayAt(bOpen[Side] ? DoorOpen : DoorClose, Where, 1.0f, 1.0f);
			bDoorsWereOpen[Side] = bOpen[Side];
		}
	}
}
