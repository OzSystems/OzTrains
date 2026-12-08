#include "Scenery/OzHeightmap.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "OzRailLog.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

bool FOzHeightmap::Load(const FString& Folder)
{
	Width = Height = 0;
	Heights.Reset();
	Cover.Reset();

	FString Text;
	TSharedPtr<FJsonObject> Meta;
	if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(Folder, TEXT("heightmap.json")))
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Meta) || !Meta.IsValid())
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>& OriginValues = Meta->GetArrayField(TEXT("origin"));
	const int32 W = static_cast<int32>(Meta->GetNumberField(TEXT("width")));
	const int32 H = static_cast<int32>(Meta->GetNumberField(TEXT("height")));
	const double Offset = Meta->GetNumberField(TEXT("offset_m"));

	TArray<uint8> Raw;
	if (OriginValues.Num() != 2 || W < 2 || H < 2 || !FFileHelper::LoadFileToArray(Raw, *FPaths::Combine(Folder, TEXT("heightmap.r16"))) || Raw.Num() != W * H * 2)
	{
		UE_LOG(LogOzRail, Warning, TEXT("%s: heightmap files do not match heightmap.json"), *Folder);
		return false;
	}

	Origin = FVector2D(OriginValues[0]->AsNumber(), OriginValues[1]->AsNumber());
	Spacing = Meta->GetNumberField(TEXT("spacing"));
	Heights.SetNumUninitialized(W * H);
	for (int32 Index = 0; Index < W * H; ++Index)
	{
		const uint16 Centimetres = static_cast<uint16>(Raw[2 * Index] | (Raw[2 * Index + 1] << 8));
		Heights[Index] = static_cast<float>(Centimetres / 100.0 - Offset);
	}
	if (!FFileHelper::LoadFileToArray(Cover, *FPaths::Combine(Folder, TEXT("landcover.r8"))) || Cover.Num() != W * H)
	{
		Cover.Init(0, W * H);
	}
	LineDistance.Init(TNumericLimits<float>::Max(), W * H);
	Width = W;
	Height = H;
	return true;
}

double FOzHeightmap::At(double X, double Y) const
{
	if (!IsValid())
	{
		return 0.0;
	}
	const double Column = FMath::Clamp((X - Origin.X) / Spacing, 0.0, Width - 1.001);
	const double Row = FMath::Clamp((Y - Origin.Y) / Spacing, 0.0, Height - 1.001);
	const int32 C = FMath::FloorToInt32(Column);
	const int32 R = FMath::FloorToInt32(Row);
	const double FC = Column - C;
	const double FR = Row - R;
	return Sample(C, R) * (1 - FC) * (1 - FR) + Sample(C + 1, R) * FC * (1 - FR) + Sample(C, R + 1) * (1 - FC) * FR + Sample(C + 1, R + 1) * FC * FR;
}

FVector FOzHeightmap::NormalAt(double X, double Y) const
{
	const double DX = (At(X + Spacing, Y) - At(X - Spacing, Y)) / (2.0 * Spacing);
	const double DY = (At(X, Y + Spacing) - At(X, Y - Spacing)) / (2.0 * Spacing);
	return FVector(-DX, -DY, 1.0).GetSafeNormal();
}

double FOzHeightmap::OnGrid(double X, double Y, int32 Step) const
{
	Step = FMath::Max(1, Step);
	const int32 Columns = IsValid() ? (Width - 1) / Step : 0;
	const int32 Rows = IsValid() ? (Height - 1) / Step : 0;
	if (Columns < 1 || Rows < 1)
	{
		return At(X, Y);
	}
	const double Size = Spacing * Step;
	const double Column = FMath::Clamp((X - Origin.X) / Size, 0.0, Columns - 1e-6);
	const double Row = FMath::Clamp((Y - Origin.Y) / Size, 0.0, Rows - 1e-6);
	const int32 C = FMath::FloorToInt32(Column);
	const int32 R = FMath::FloorToInt32(Row);
	const double U = Column - C;
	const double V = Row - R;
	const double A = Sample(C * Step, R * Step);
	const double B = Sample((C + 1) * Step, R * Step);
	const double D = Sample(C * Step, (R + 1) * Step);
	const double E = Sample((C + 1) * Step, (R + 1) * Step);
	// Triangles A-B-E (below the diagonal) and A-E-D (above it).
	return U >= V ? A + U * (B - A) + V * (E - B) : A + V * (D - A) + U * (E - D);
}

void FOzHeightmap::Flatten(TConstArrayView<TArray<FVector>> Lines, double HalfWidth, double Blend)
{
	if (!IsValid())
	{
		return;
	}
	const double Reach = HalfWidth + Blend;
	TArray<float> Nearest;
	Nearest.Init(TNumericLimits<float>::Max(), Width * Height);
	TArray<float> LineZ;
	LineZ.SetNumZeroed(Width * Height);
	// Where two tracks pass close by at slightly different heights (each follows the ground
	// under it), the lower one: so the ground never rises through either's slab.
	TArray<float> LowestZ;
	LowestZ.Init(TNumericLimits<float>::Max(), Width * Height);

	for (const TArray<FVector>& Line : Lines)
	{
		for (int32 Index = 1; Index < Line.Num(); ++Index)
		{
			const FVector& P = Line[Index - 1];
			const FVector& Q = Line[Index];
			const FVector2D A(P);
			const FVector2D AB = FVector2D(Q) - A;
			const double LengthSquared = AB.SizeSquared();
			const int32 C0 = FMath::Max(0, FMath::FloorToInt32((FMath::Min(P.X, Q.X) - Reach - Origin.X) / Spacing));
			const int32 C1 = FMath::Min(Width - 1, FMath::CeilToInt32((FMath::Max(P.X, Q.X) + Reach - Origin.X) / Spacing));
			const int32 R0 = FMath::Max(0, FMath::FloorToInt32((FMath::Min(P.Y, Q.Y) - Reach - Origin.Y) / Spacing));
			const int32 R1 = FMath::Min(Height - 1, FMath::CeilToInt32((FMath::Max(P.Y, Q.Y) + Reach - Origin.Y) / Spacing));
			for (int32 R = R0; R <= R1; ++R)
			{
				for (int32 C = C0; C <= C1; ++C)
				{
					const FVector2D Cell(Origin.X + C * Spacing, Origin.Y + R * Spacing);
					const double T = LengthSquared > 0.0 ? FMath::Clamp((Cell - A).Dot(AB) / LengthSquared, 0.0, 1.0) : 0.0;
					const double Distance = FVector2D::Distance(Cell, A + AB * T);
					const int32 Cell1D = R * Width + C;
					const float Z = static_cast<float>(FMath::Lerp(P.Z, Q.Z, T));
					if (Distance < Nearest[Cell1D])
					{
						Nearest[Cell1D] = static_cast<float>(Distance);
						LineZ[Cell1D] = Z;
					}
					if (Distance <= HalfWidth)
					{
						LowestZ[Cell1D] = FMath::Min(LowestZ[Cell1D], Z);
					}
				}
			}
		}
	}

	for (int32 Cell = 0; Cell < Width * Height; ++Cell)
	{
		LineDistance[Cell] = FMath::Min(LineDistance[Cell], FMath::Min(Nearest[Cell], static_cast<float>(Reach)));
		if (Nearest[Cell] < Reach)
		{
			const float Real = FMath::SmoothStep(static_cast<float>(HalfWidth), static_cast<float>(Reach), Nearest[Cell]);
			const float Level = LowestZ[Cell] < TNumericLimits<float>::Max() ? LowestZ[Cell] : LineZ[Cell];
			Heights[Cell] = FMath::Lerp(Level, Heights[Cell], Real);

		}
	}
}

double FOzHeightmap::LineDistanceAt(double X, double Y) const
{
	if (!IsValid())
	{
		return TNumericLimits<float>::Max();
	}
	const double Column = FMath::Clamp((X - Origin.X) / Spacing, 0.0, Width - 1.001);
	const double Row = FMath::Clamp((Y - Origin.Y) / Spacing, 0.0, Height - 1.001);
	const int32 C = FMath::FloorToInt32(Column);
	const int32 R = FMath::FloorToInt32(Row);
	const double FC = Column - C;
	const double FR = Row - R;
	const auto L = [this](int32 Col, int32 Rw) { return static_cast<double>(LineDistance[Rw * Width + Col]); };
	return L(C, R) * (1 - FC) * (1 - FR) + L(C + 1, R) * FC * (1 - FR) + L(C, R + 1) * (1 - FC) * FR + L(C + 1, R + 1) * FC * FR;
}

FOzHeightmap::ECover FOzHeightmap::CoverAt(double X, double Y) const
{
	if (!IsValid())
	{
		return ECover::Ground;
	}
	const int32 C = FMath::Clamp(FMath::RoundToInt32((X - Origin.X) / Spacing), 0, Width - 1);
	const int32 R = FMath::Clamp(FMath::RoundToInt32((Y - Origin.Y) / Spacing), 0, Height - 1);
	return static_cast<ECover>(Cover[R * Width + C]);
}
