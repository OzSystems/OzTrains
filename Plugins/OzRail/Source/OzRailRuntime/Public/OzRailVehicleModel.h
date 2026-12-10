#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "OzRailVehicleModel.generated.h"

class UStaticMesh;

UENUM(BlueprintType)
enum class EOzRailDoorKind : uint8
{
	/** A passenger door, opened per side by the driver through the sim. */
	Passenger,
	/** The door in a cab's back wall, opened by whoever is next to it. */
	Cab,
};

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

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Door")
	EOzRailDoorKind Kind = EOzRailDoorKind::Passenger;

	/** For hinged doors: a point on the hinge and its direction, in the body mesh's space, and how far it swings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Door")
	FVector HingePivot = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Door")
	FVector HingeAxis = FVector::UpVector;

	/** Zero for doors that only slide. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Door")
	float OpenAngleDegrees = 0.0f;

	/** Offset along OpenPath at Fraction open, 0 to 1. */
	FVector Evaluate(float Fraction) const;

	/** The leaf's transform relative to the body at Fraction open: path offset and hinge swing. */
	FTransform EvaluateTransform(float Fraction) const;
};

/**
 * What a vehicle looks like: the body, and the parts that move. Built by an
 * import script from the vehicle's source model, so the asset itself lives
 * beside that model's other imported assets.
 */
/**
 * One section of an articulated vehicle (a G:link has seven): its own mesh, in
 * the body's space like the body, and the bogie under it if it has one. Sections
 * with a bogie follow the track at it; those without hang between their
 * neighbours on the joints, so the vehicle bends through curves.
 */
USTRUCT(BlueprintType)
struct OZRAILRUNTIME_API FOzRailSectionModel
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Model")
	TSoftObjectPtr<UStaticMesh> Mesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Model")
	bool bHasBogie = false;

	/** The bogie's centre, in the body's space (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Model")
	FVector Bogie = FVector::ZeroVector;
};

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

	/**
	 * Extra parts fixed to the body, modelled in the body's own space (so they need
	 * no placing): the G:link's detailed cab controls, say. Drawn, not walked into.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Model")
	TArray<TSoftObjectPtr<UStaticMesh>> Fittings;

	/**
	 * The body again, cut into its sections, for a vehicle that bends. Empty: the
	 * body is one rigid piece. When set, Body is kept only to size and fit the model.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Model")
	TArray<FOzRailSectionModel> Sections;
};
