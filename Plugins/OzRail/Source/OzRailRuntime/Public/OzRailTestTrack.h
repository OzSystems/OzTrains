#pragma once

#include "CoreMinimal.h"
#include "OzRailTrackActor.h"
#include "OzRailTestTrack.generated.h"

/**
 * A hand-built oval of track for trying things out: two straights joined by
 * semicircles, a ground plane, and one platform beside the start of the
 * southern straight, where the train starts.
 */
UCLASS()
class OZRAILRUNTIME_API AOzRailTestTrack : public AOzRailTrackActor
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual bool GetStartPosition(FRailPosition& OutPosition, int8& OutFacing) const override;

	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail", meta = (ClampMin = "10"))
	double StraightLengthMetres = 400.0;

	UPROPERTY(EditAnywhere, Replicated, Category = "OzRail", meta = (ClampMin = "15"))
	double RadiusMetres = 60.0;

protected:
	virtual bool AddToGraph(FRailGraph& Graph) override;
	virtual void AddScenery() override;
};
