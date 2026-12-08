#include "Scenery/OzMeshBuilder.h"

#include "OzRailCoordinates.h"
#include "ProceduralMeshComponent.h"

const TCHAR* GetSurfaceMaterialName(EOzSurface Surface)
{
	switch (Surface)
	{
	case EOzSurface::Asphalt: return TEXT("MI_Asphalt");
	case EOzSurface::TrackSlab: return TEXT("MI_TrackSlab");
	case EOzSurface::Concrete: return TEXT("MI_Concrete");
	case EOzSurface::Grass: return TEXT("MI_Grass");
	case EOzSurface::Sand: return TEXT("MI_Sand");
	case EOzSurface::Timber: return TEXT("MI_Timber");
	case EOzSurface::Metal: return TEXT("MI_Metal");
	case EOzSurface::Facade: return TEXT("MI_Facade");
	case EOzSurface::RoughConcrete: return TEXT("MI_RoughConcrete");
	case EOzSurface::Glass: return TEXT("M_OzGlass");
	default: return TEXT("M_OzVertexColour");
	}
}

int32 FOzMeshBuilder::Num() const
{
	int32 Triangles = 0;
	for (const FSection& Each : Sections)
	{
		Triangles += Each.Indices.Num() / 3;
	}
	return Triangles;
}

FColor FOzMeshBuilder::Colour(uint8 R, uint8 G, uint8 B, float Glow)
{
	// The vertex factory reads colours as they are, so store linear values.
	FColor Linear = FLinearColor::FromSRGBColor(FColor(R, G, B)).ToFColor(false);
	Linear.A = static_cast<uint8>(FMath::RoundToInt32(255.0f * (1.0f - FMath::Clamp(Glow, 0.0f, 1.0f))));
	return Linear;
}

FColor FOzMeshBuilder::Shade(const FColor& Linear, float Factor)
{
	const auto Channel = [Factor](uint8 Value)
	{
		const float V = Value / 255.0f;
		const float Out = Factor <= 1.0f ? V * Factor : V + (1.0f - V) * (Factor - 1.0f);
		return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt32(Out * 255.0f), 0, 255));
	};
	return FColor(Channel(Linear.R), Channel(Linear.G), Channel(Linear.B), Linear.A);
}

int32 FOzMeshBuilder::Vertex(const FVector& Sim, const FVector& SimNormal, const FColor& Colour)
{
	FSection& Into = Section();
	FVector Draped = Sim;
	if (Drape)
	{
		Draped.Z += Drape(Sim.X, Sim.Y);
	}
	Into.Positions.Add(OzRail::SimToUnreal(Draped));
	Into.Normals.Add(OzRail::SimDirectionToUnreal(SimNormal).GetSafeNormal());
	Into.Colours.Add(Colour);
	Into.UVs.Add(FVector2D(Sim.X, Sim.Y + Sim.Z));
	return Into.Positions.Num() - 1;
}

void FOzMeshBuilder::Indexed(int32 A, int32 B, int32 C)
{
	// Unreal's front face for (A, B, C) points along (B - C) x (A - C); turn the triangle to face its normals.
	FSection& Into = Section();
	const FVector Front = (Into.Positions[B] - Into.Positions[C]) ^ (Into.Positions[A] - Into.Positions[C]);
	if ((Front | (Into.Normals[A] + Into.Normals[B] + Into.Normals[C])) < 0.0)
	{
		Swap(B, C);
	}
	Into.Indices.Add(A);
	Into.Indices.Add(B);
	Into.Indices.Add(C);
}

void FOzMeshBuilder::Triangle(const FVector& A, const FVector& B, const FVector& C, const FColor& Colour)
{
	const FVector Normal = ((B - A) ^ (C - A)).GetSafeNormal();
	if (!Normal.IsZero())
	{
		Triangle(A, B, C, Colour, Normal);
	}
}

void FOzMeshBuilder::Triangle(const FVector& A, const FVector& B, const FVector& C, const FColor& Colour, const FVector& Normal)
{
	Indexed(Vertex(A, Normal, Colour), Vertex(B, Normal, Colour), Vertex(C, Normal, Colour));
}

void FOzMeshBuilder::Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FColor& Colour)
{
	const FVector Normal = ((C - A) ^ (D - B)).GetSafeNormal();
	if (!Normal.IsZero())
	{
		Quad(A, B, C, D, Colour, Normal);
	}
}

void FOzMeshBuilder::Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FColor& Colour, const FVector& Normal)
{
	const int32 IA = Vertex(A, Normal, Colour);
	const int32 IB = Vertex(B, Normal, Colour);
	const int32 IC = Vertex(C, Normal, Colour);
	const int32 ID = Vertex(D, Normal, Colour);
	Indexed(IA, IB, IC);
	Indexed(IA, IC, ID);
}

FOzMeshBuilder::FScopedStand::FScopedStand(FOzMeshBuilder& InBuilder, const FVector2D& Foot)
	: Builder(InBuilder), Previous(InBuilder.Drape)
{
	Hold(Previous ? Previous(Foot.X, Foot.Y) : 0.0);
}

FOzMeshBuilder::FScopedStand::FScopedStand(FOzMeshBuilder& InBuilder, TConstArrayView<FVector2D> Outline)
	: Builder(InBuilder), Previous(InBuilder.Drape)
{
	double Lowest = Outline.IsEmpty() || !Previous ? 0.0 : TNumericLimits<double>::Max();
	if (Previous)
	{
		for (const FVector2D& Point : Outline)
		{
			Lowest = FMath::Min(Lowest, Previous(Point.X, Point.Y));
		}
	}
	Hold(Lowest);
}

FOzMeshBuilder::FScopedStand::FScopedStand(FOzMeshBuilder& InBuilder, double InHeight)
	: Builder(InBuilder), Previous(InBuilder.Drape)
{
	Hold(InHeight);
}

FOzMeshBuilder::FScopedStand::~FScopedStand()
{
	Builder.Drape = MoveTemp(Previous);
}

void FOzMeshBuilder::FScopedStand::Hold(double InHeight)
{
	Height = InHeight;
	Builder.Drape = [InHeight](double, double) { return InHeight; };
}

void FOzMeshBuilder::QuadSmooth(const FVector& A, const FVector& B, const FVector& C, const FVector& D,
	const FVector& NA, const FVector& NB, const FVector& NC, const FVector& ND, const FColor& Colour)
{
	const int32 IA = Vertex(A, NA, Colour);
	const int32 IB = Vertex(B, NB, Colour);
	const int32 IC = Vertex(C, NC, Colour);
	const int32 ID = Vertex(D, ND, Colour);
	Indexed(IA, IB, IC);
	Indexed(IA, IC, ID);
}

TArray<FVector2D> FOzMeshBuilder::Densify(TConstArrayView<FVector2D> Line, double Spacing)
{
	TArray<FVector2D> Out;
	for (int32 Index = 0; Index < Line.Num(); ++Index)
	{
		if (Index > 0)
		{
			const FVector2D& A = Line[Index - 1];
			const FVector2D& B = Line[Index];
			const int32 Pieces = FMath::Max(1, FMath::CeilToInt32(FVector2D::Distance(A, B) / Spacing));
			for (int32 Piece = 1; Piece < Pieces; ++Piece)
			{
				Out.Add(FMath::Lerp(A, B, static_cast<double>(Piece) / Pieces));
			}
		}
		Out.Add(Line[Index]);
	}
	return Out;
}

void FOzMeshBuilder::Box(const FVector& Centre, const FVector& Forward, const FVector& Size, const FColor& Colour)
{
	FVector F = Forward.GetSafeNormal();
	if (F.IsZero())
	{
		F = FVector::ForwardVector;
	}
	FVector L = FMath::Abs(F.Z) > 0.99 ? FVector(0.0, 1.0, 0.0) : FVector(-F.Y, F.X, 0.0).GetSafeNormal();
	const FVector U = (F ^ L).GetSafeNormal();
	L = (U ^ F).GetSafeNormal();

	const FVector X = F * (0.5 * Size.X);
	const FVector Y = L * (0.5 * Size.Y);
	const FVector Z = U * (0.5 * Size.Z);
	const auto P = [&](double SX, double SY, double SZ) { return Centre + X * SX + Y * SY + Z * SZ; };

	Quad(P(1, -1, -1), P(1, 1, -1), P(1, 1, 1), P(1, -1, 1), Colour, F);
	Quad(P(-1, 1, -1), P(-1, -1, -1), P(-1, -1, 1), P(-1, 1, 1), Colour, -F);
	Quad(P(1, 1, -1), P(-1, 1, -1), P(-1, 1, 1), P(1, 1, 1), Colour, L);
	Quad(P(-1, -1, -1), P(1, -1, -1), P(1, -1, 1), P(-1, -1, 1), Colour, -L);
	Quad(P(-1, -1, 1), P(1, -1, 1), P(1, 1, 1), P(-1, 1, 1), Colour, U);
	Quad(P(-1, 1, -1), P(1, 1, -1), P(1, -1, -1), P(-1, -1, -1), Colour, -U);
}

void FOzMeshBuilder::Beam(const FVector& A, const FVector& B, double Width, double Height, const FColor& Colour)
{
	const double Length = FVector::Dist(A, B);
	if (Length > KINDA_SMALL_NUMBER)
	{
		Box(0.5 * (A + B), B - A, FVector(Length, Width, Height), Colour);
	}
}

void FOzMeshBuilder::Cylinder(const FVector& Base, double Height, double BottomRadius, double TopRadius, int32 Sides, const FColor& Colour, bool bCapTop)
{
	Sides = FMath::Max(3, Sides);
	const double Slope = (BottomRadius - TopRadius) / FMath::Max(Height, KINDA_SMALL_NUMBER);
	for (int32 Index = 0; Index < Sides; ++Index)
	{
		const double A0 = UE_TWO_PI * Index / Sides;
		const double A1 = UE_TWO_PI * (Index + 1) / Sides;
		const FVector D0(FMath::Cos(A0), FMath::Sin(A0), 0.0);
		const FVector D1(FMath::Cos(A1), FMath::Sin(A1), 0.0);
		const FVector N0 = (D0 + FVector(0.0, 0.0, Slope)).GetSafeNormal();
		const FVector N1 = (D1 + FVector(0.0, 0.0, Slope)).GetSafeNormal();
		const int32 B0 = Vertex(Base + D0 * BottomRadius, N0, Colour);
		const int32 B1 = Vertex(Base + D1 * BottomRadius, N1, Colour);
		const int32 T0 = Vertex(Base + D0 * TopRadius + FVector(0.0, 0.0, Height), N0, Colour);
		const int32 T1 = Vertex(Base + D1 * TopRadius + FVector(0.0, 0.0, Height), N1, Colour);
		Indexed(B0, B1, T1);
		if (TopRadius > 0.0)
		{
			Indexed(B0, T1, T0);
			if (bCapTop)
			{
				const FVector Top = Base + FVector(0.0, 0.0, Height);
				Triangle(Top, Top + D0 * TopRadius, Top + D1 * TopRadius, Colour, FVector::UpVector);
			}
		}
	}
}

void FOzMeshBuilder::Ellipsoid(const FVector& Centre, const FVector& Radii, int32 Rings, int32 Segments, const FColor& Colour)
{
	Rings = FMath::Max(2, Rings);
	Segments = FMath::Max(3, Segments);
	TArray<int32> Grid;
	for (int32 Ring = 0; Ring <= Rings; ++Ring)
	{
		const double Polar = UE_PI * Ring / Rings;
		for (int32 Segment = 0; Segment <= Segments; ++Segment)
		{
			const double Azimuth = UE_TWO_PI * Segment / Segments;
			const FVector Unit(FMath::Sin(Polar) * FMath::Cos(Azimuth), FMath::Sin(Polar) * FMath::Sin(Azimuth), FMath::Cos(Polar));
			const FVector Normal = FVector(Unit.X / Radii.X, Unit.Y / Radii.Y, Unit.Z / Radii.Z).GetSafeNormal();
			Grid.Add(Vertex(Centre + Unit * Radii, Normal, Colour));
		}
	}
	const int32 Row = Segments + 1;
	for (int32 Ring = 0; Ring < Rings; ++Ring)
	{
		for (int32 Segment = 0; Segment < Segments; ++Segment)
		{
			const int32 A = Grid[Ring * Row + Segment];
			const int32 B = Grid[Ring * Row + Segment + 1];
			const int32 C = Grid[(Ring + 1) * Row + Segment + 1];
			const int32 D = Grid[(Ring + 1) * Row + Segment];
			if (Ring > 0)
			{
				Indexed(A, B, C);
			}
			if (Ring < Rings - 1)
			{
				Indexed(A, C, D);
			}
		}
	}
}

void FOzMeshBuilder::Flat(TConstArrayView<FVector2D> Outline, TConstArrayView<int32> Triangles, double Z, const FColor& Colour)
{
	const int32 First = Section().Positions.Num();
	for (const FVector2D& Point : Outline)
	{
		Vertex(FVector(Point, Z), FVector::UpVector, Colour);
	}
	for (int32 Index = 0; Index + 2 < Triangles.Num(); Index += 3)
	{
		if (Outline.IsValidIndex(Triangles[Index]) && Outline.IsValidIndex(Triangles[Index + 1]) && Outline.IsValidIndex(Triangles[Index + 2]))
		{
			Indexed(First + Triangles[Index], First + Triangles[Index + 1], First + Triangles[Index + 2]);
		}
	}
}

void FOzMeshBuilder::Prism(TConstArrayView<FVector2D> Outline, TConstArrayView<int32> Triangles, double Bottom, double Top, const FColor& WallColour, const FColor& TopColour)
{
	for (int32 Index = 0; Index < Outline.Num(); ++Index)
	{
		const FVector2D& A = Outline[Index];
		const FVector2D& B = Outline[(Index + 1) % Outline.Num()];
		const FVector2D Along = B - A;
		if (Along.SizeSquared() < 1e-6)
		{
			continue;
		}
		// Anticlockwise outline: outside is to the right of each edge.
		const FVector Out = FVector(Along.Y, -Along.X, 0.0).GetSafeNormal();
		Quad(FVector(A, Bottom), FVector(B, Bottom), FVector(B, Top), FVector(A, Top), WallColour, Out);
	}
	Flat(Outline, Triangles, Top, TopColour);
}

void FOzMeshBuilder::Edges(TConstArrayView<FVector2D> Line, double Left, double Right, TArray<FVector2D>& OutLeft, TArray<FVector2D>& OutRight)
{
	OutLeft.Reset();
	OutRight.Reset();
	const int32 Count = Line.Num();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector2D In = Index > 0 ? (Line[Index] - Line[Index - 1]).GetSafeNormal() : FVector2D::ZeroVector;
		const FVector2D Out = Index + 1 < Count ? (Line[Index + 1] - Line[Index]).GetSafeNormal() : FVector2D::ZeroVector;
		FVector2D Direction = (In + Out).GetSafeNormal();
		if (Direction.IsZero())
		{
			Direction = !Out.IsZero() ? Out : In;
		}
		FVector2D Normal(-Direction.Y, Direction.X);

		// Mitre: widen the corner so the strip keeps its width, within reason.
		double Scale = 1.0;
		if (!In.IsZero() && !Out.IsZero())
		{
			const double Cos = FVector2D(-In.Y, In.X).Dot(Normal);
			Scale = 1.0 / FMath::Max(Cos, 0.35);
		}
		OutLeft.Add(Line[Index] + Normal * (Left * Scale));
		OutRight.Add(Line[Index] + Normal * (Right * Scale));
	}
}

void FOzMeshBuilder::Ribbon(TConstArrayView<FVector2D> Line, double Offset, double Width, double Z, const FColor& Colour)
{
	if (Line.Num() < 2)
	{
		return;
	}
	Strip(Line, Offset - 0.5 * Width, Offset + 0.5 * Width, Z, Colour);
}

void FOzMeshBuilder::Strip(TConstArrayView<FVector2D> Line, double Right, double Left, double Z, const FColor& Colour)
{
	// On draped ground, pieces no more than 3 m across, so a wide road follows its crown.
	const int32 Pieces = Drape ? FMath::Max(1, FMath::CeilToInt32(FMath::Abs(Left - Right) / 3.0)) : 1;
	TArray<FVector2D> Inner, Outer, Unused;
	Edges(Line, Right, Right, Inner, Unused);
	for (int32 Piece = 1; Piece <= Pieces; ++Piece)
	{
		Edges(Line, FMath::Lerp(Right, Left, static_cast<double>(Piece) / Pieces), Right, Outer, Unused);
		for (int32 Index = 1; Index < Line.Num(); ++Index)
		{
			Quad(FVector(Inner[Index - 1], Z), FVector(Inner[Index], Z), FVector(Outer[Index], Z), FVector(Outer[Index - 1], Z), Colour, FVector::UpVector);
		}
		Swap(Inner, Outer);
	}
}

void FOzMeshBuilder::DashedRibbon(TConstArrayView<FVector2D> Line, double Offset, double Width, double Z, double Dash, double Gap, const FColor& Colour)
{
	const double Length = LineLength(Line);
	for (double From = 0.5 * Gap; From < Length; From += Dash + Gap)
	{
		const TArray<FVector2D> Piece = SubLine(Line, From, FMath::Min(From + Dash, Length));
		Ribbon(Piece, Offset, Width, Z, Colour);
	}
}

void FOzMeshBuilder::RaisedRibbon(TConstArrayView<FVector2D> Line, double Width, double Bottom, double Top, const FColor& TopColour, const FColor& SideColour)
{
	if (Line.Num() < 2)
	{
		return;
	}
	TArray<FVector2D> LeftEdge, RightEdge;
	Edges(Line, 0.5 * Width, -0.5 * Width, LeftEdge, RightEdge);
	for (int32 Index = 1; Index < Line.Num(); ++Index)
	{
		const FVector2D& L0 = LeftEdge[Index - 1];
		const FVector2D& L1 = LeftEdge[Index];
		const FVector2D& R0 = RightEdge[Index - 1];
		const FVector2D& R1 = RightEdge[Index];
		const FVector2D Along = (Line[Index] - Line[Index - 1]).GetSafeNormal();
		const FVector LeftOut(-Along.Y, Along.X, 0.0);
		Quad(FVector(L0, Bottom), FVector(L1, Bottom), FVector(L1, Top), FVector(L0, Top), SideColour, LeftOut);
		Quad(FVector(R1, Bottom), FVector(R0, Bottom), FVector(R0, Top), FVector(R1, Top), SideColour, -LeftOut);
	}
	Strip(Line, -0.5 * Width, 0.5 * Width, Top, TopColour);
	// Ends.
	const FVector2D Start = (Line[0] - Line[1]).GetSafeNormal();
	const FVector2D End = (Line.Last() - Line[Line.Num() - 2]).GetSafeNormal();
	Quad(FVector(LeftEdge[0], Bottom), FVector(RightEdge[0], Bottom), FVector(RightEdge[0], Top), FVector(LeftEdge[0], Top), SideColour, FVector(Start, 0.0));
	Quad(FVector(RightEdge.Last(), Bottom), FVector(LeftEdge.Last(), Bottom), FVector(LeftEdge.Last(), Top), FVector(RightEdge.Last(), Top), SideColour, FVector(End, 0.0));
}

double FOzMeshBuilder::LineLength(TConstArrayView<FVector2D> Line)
{
	double Length = 0.0;
	for (int32 Index = 1; Index < Line.Num(); ++Index)
	{
		Length += FVector2D::Distance(Line[Index - 1], Line[Index]);
	}
	return Length;
}

TArray<FVector2D> FOzMeshBuilder::SubLine(TConstArrayView<FVector2D> Line, double From, double To)
{
	TArray<FVector2D> Out;
	double Along = 0.0;
	for (int32 Index = 1; Index < Line.Num() && Along < To; ++Index)
	{
		const FVector2D& A = Line[Index - 1];
		const FVector2D& B = Line[Index];
		const double Segment = FVector2D::Distance(A, B);
		if (Segment <= 0.0)
		{
			continue;
		}
		const double Start = FMath::Max(From, Along);
		const double Finish = FMath::Min(To, Along + Segment);
		if (Finish > Start)
		{
			const FVector2D P0 = A + (B - A) * ((Start - Along) / Segment);
			const FVector2D P1 = A + (B - A) * ((Finish - Along) / Segment);
			if (Out.IsEmpty() || !Out.Last().Equals(P0, 1e-4))
			{
				Out.Add(P0);
			}
			Out.Add(P1);
		}
		Along += Segment;
	}
	return Out;
}

void FOzMeshBuilder::Flush(UProceduralMeshComponent& Mesh, bool bCollision, TFunctionRef<UMaterialInterface*(EOzSurface)> MaterialFor) const
{
	int32 Next = 0;
	for (int32 Index = 0; Index < static_cast<int32>(EOzSurface::Count); ++Index)
	{
		const FSection& Each = Sections[Index];
		if (Each.Indices.IsEmpty())
		{
			continue;
		}
		Mesh.CreateMeshSection(Next, Each.Positions, Each.Indices, Each.Normals, Each.UVs, Each.Colours, TArray<FProcMeshTangent>(), bCollision);
		Mesh.SetMaterial(Next, MaterialFor(static_cast<EOzSurface>(Index)));
		++Next;
	}
}
