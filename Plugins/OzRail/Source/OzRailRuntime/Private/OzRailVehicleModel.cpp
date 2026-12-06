#include "OzRailVehicleModel.h"

FVector FOzRailDoorLeafModel::Evaluate(float Fraction) const
{
	if (OpenPath.Num() == 0)
	{
		return FVector::ZeroVector;
	}
	if (OpenPath.Num() == 1)
	{
		return OpenPath[0] * FMath::Clamp(Fraction, 0.0f, 1.0f);
	}

	const float Position = FMath::Clamp(Fraction, 0.0f, 1.0f) * (OpenPath.Num() - 1);
	const int32 Index = FMath::Min(FMath::FloorToInt32(Position), OpenPath.Num() - 2);
	return FMath::Lerp(OpenPath[Index], OpenPath[Index + 1], Position - Index);
}
