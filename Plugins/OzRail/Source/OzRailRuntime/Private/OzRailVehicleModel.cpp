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

FTransform FOzRailDoorLeafModel::EvaluateTransform(float Fraction) const
{
	const FVector Offset = Evaluate(Fraction);
	if (OpenAngleDegrees == 0.0f)
	{
		return FTransform(Offset);
	}

	// Ease in and out, as a door on a closer would.
	const float Swing = FMath::SmoothStep(0.0f, 1.0f, FMath::Clamp(Fraction, 0.0f, 1.0f));
	const FQuat Turn(HingeAxis.GetSafeNormal(), FMath::DegreesToRadians(OpenAngleDegrees * Swing));
	return FTransform(Turn, HingePivot - Turn.RotateVector(HingePivot) + Offset);
}
