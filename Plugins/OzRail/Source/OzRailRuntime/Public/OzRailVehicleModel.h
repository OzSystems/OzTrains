#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "OzRailVehicleModel.generated.h"

class UStaticMesh;

/** One door leaf of a vehicle model: its mesh, and how it moves when it opens. */
USTRUCT(BlueprintType)
struct OZRAILRUNTIME_API FOzRailDoorLeafModel
{
	GENERATED_BODY()

	/** The leaf, modelled in place in the same space as the body mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Door")
	TSoftObjectPtr<UStaticMesh> Mesh;

	/**
	 * Offsets from closed, in the body mesh's space and units, sampled evenly
	 * from closed (first, zero) to fully open (last). Plug doors push out and
	 * then slide, so this is a path, not just an end point.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Door")
	TArray<FVector> OpenPath;

	/** Offset at Fraction open, 0 to 1. */
	FVector Evaluate(float Fraction) const;
};

/**
 * What a vehicle looks like: the body, and the parts that move. Built by an
 * import script from the vehicle's source model, so the asset itself lives
 * beside that model's other imported assets.
 */
UCLASS(BlueprintType)
class OZRAILRUNTIME_API UOzRailVehicleModel : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Everything that does not move, door openings included. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Model")
	TSoftObjectPtr<UStaticMesh> Body;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Model")
	TArray<FOzRailDoorLeafModel> DoorLeaves;
};
