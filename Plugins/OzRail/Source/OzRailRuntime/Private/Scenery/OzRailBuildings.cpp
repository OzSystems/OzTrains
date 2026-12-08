#include "Scenery/OzRailBuildings.h"

#include "Dom/JsonObject.h"
#include "Math/RandomStream.h"
#include "OzRailTrackActor.h"
#include "Scenery/OzMeshBuilder.h"

namespace OzRail::Scenery
{
// Its own namespace: unity builds compile this file together with OzRailScenery.cpp,
// whose private helpers have some of the same names.
namespace Buildings
{
namespace
{
	using FMB = FOzMeshBuilder;
	using FSurface = FOzMeshBuilder::FScopedSurface;

	constexpr double GroundZ = AOzRailTrackActor::RailTopMetres - 0.01;

	// --- Reading -----------------------------------------------------------------

	TArray<FVector2D> ReadPoints(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		TArray<FVector2D> Out;
		const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
		if (Object->TryGetArrayField(Field, Points))
		{
			for (const TSharedPtr<FJsonValue>& Point : *Points)
			{
				const TArray<TSharedPtr<FJsonValue>>& XY = Point->AsArray();
				if (XY.Num() >= 2)
				{
					Out.Add(FVector2D(XY[0]->AsNumber(), XY[1]->AsNumber()));
				}
			}
		}
		return Out;
	}

	TArray<int32> ReadIndices(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		TArray<int32> Out;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Object->TryGetArrayField(Field, Values))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				Out.Add(static_cast<int32>(Value->AsNumber()));
			}
		}
		return Out;
	}

	// --- Shapes ------------------------------------------------------------------

	FVector2D Rotate90(const FVector2D& V)
	{
		return FVector2D(-V.Y, V.X);
	}

	double SignedArea(const TArray<FVector2D>& Outline)
	{
		double Twice = 0.0;
		for (int32 Index = 0; Index < Outline.Num(); ++Index)
		{
			const FVector2D& A = Outline[Index];
			const FVector2D& B = Outline[(Index + 1) % Outline.Num()];
			Twice += A.X * B.Y - B.X * A.Y;
		}
		return 0.5 * Twice;
	}

	bool Inside(const FVector2D& Point, const TArray<FVector2D>& Outline)
	{
		bool bInside = false;
		for (int32 I = 0, J = Outline.Num() - 1; I < Outline.Num(); J = I++)
		{
			const FVector2D& A = Outline[I];
			const FVector2D& B = Outline[J];
			if ((A.Y > Point.Y) != (B.Y > Point.Y) && Point.X < A.X + (Point.Y - A.Y) * (B.X - A.X) / (B.Y - A.Y))
			{
				bInside = !bInside;
			}
		}
		return bInside;
	}

	/** The smallest rectangle round an outline, along one of its edges; Axis runs along the long side. */
	struct FRect
	{
		FVector2D Centre;
		FVector2D Axis;
		double Long = 0.0;
		double Short = 0.0;

		FVector2D At(double S, double T) const { return Centre + Axis * S + Rotate90(Axis) * T; }
	};

	FRect SmallestRect(const TArray<FVector2D>& Outline)
	{
		FRect Best;
		double BestArea = TNumericLimits<double>::Max();
		for (int32 Index = 0; Index < Outline.Num(); ++Index)
		{
			const FVector2D Along = (Outline[(Index + 1) % Outline.Num()] - Outline[Index]).GetSafeNormal();
			if (Along.IsZero())
			{
				continue;
			}
			const FVector2D Across = Rotate90(Along);
			double MinS = TNumericLimits<double>::Max(), MaxS = TNumericLimits<double>::Lowest();
			double MinT = MinS, MaxT = MaxS;
			for (const FVector2D& Point : Outline)
			{
				MinS = FMath::Min(MinS, Point.Dot(Along));
				MaxS = FMath::Max(MaxS, Point.Dot(Along));
				MinT = FMath::Min(MinT, Point.Dot(Across));
				MaxT = FMath::Max(MaxT, Point.Dot(Across));
			}
			const double Area = (MaxS - MinS) * (MaxT - MinT);
			if (Area < BestArea)
			{
				BestArea = Area;
				Best.Centre = Along * (0.5 * (MinS + MaxS)) + Across * (0.5 * (MinT + MaxT));
				Best.Axis = Along;
				Best.Long = MaxS - MinS;
				Best.Short = MaxT - MinT;
			}
		}
		if (Best.Short > Best.Long)
		{
			Swap(Best.Long, Best.Short);
			Best.Axis = Rotate90(Best.Axis);
		}
		return Best;
	}

	/** One straight wall of a footprint: from A along U, with Out its outside. */
	struct FWall
	{
		FVector2D A;
		FVector2D U;
		FVector2D Out;
		double Length = 0.0;

		FVector At(double T, double Z, double Depth = 0.0) const { return FVector(A + U * T + Out * Depth, Z); }
	};

	void Panel(FMB& Mesh, const FWall& W, double T0, double T1, double Z0, double Z1, const FColor& Colour, double Depth = 0.0)
	{
		if (T1 - T0 > 1e-3 && Z1 - Z0 > 1e-3)
		{
			Mesh.Quad(W.At(T0, Z0, Depth), W.At(T1, Z0, Depth), W.At(T1, Z1, Depth), W.At(T0, Z1, Depth), Colour, FVector(W.Out, 0.0));
		}
	}

	/** A window set back into the wall, with its reveals; the glass on the glass surface. */
	void Window(FMB& Mesh, const FWall& W, double T0, double T1, double Z0, double Z1, const FColor& Wall, const FColor& Glass, double Recess)
	{
		const FVector U(W.U, 0.0);
		Mesh.Quad(W.At(T0, Z0, 0.0), W.At(T0, Z0, -Recess), W.At(T0, Z1, -Recess), W.At(T0, Z1, 0.0), Wall, U);
		Mesh.Quad(W.At(T1, Z0, -Recess), W.At(T1, Z0, 0.0), W.At(T1, Z1, 0.0), W.At(T1, Z1, -Recess), Wall, -U);
		Mesh.Quad(W.At(T0, Z0, 0.0), W.At(T1, Z0, 0.0), W.At(T1, Z0, -Recess), W.At(T0, Z0, -Recess), Wall, FVector::UpVector);
		Mesh.Quad(W.At(T0, Z1, -Recess), W.At(T1, Z1, -Recess), W.At(T1, Z1, 0.0), W.At(T0, Z1, 0.0), Wall, FVector::DownVector);
		const FSurface Pane(Mesh, EOzSurface::Glass);
		Panel(Mesh, W, T0, T1, Z0, Z1, Glass, -Recess);
	}

	/** One storey of wall with a row of punched windows. */
	void WindowRow(FMB& Mesh, const FWall& W, double Z0, double Z1, double Width, double Sill, double Head, double Spacing, const FColor& Wall, const FColor& Glass)
	{
		const int32 Count = FMath::FloorToInt32((W.Length - 0.6) / Spacing);
		if (Count < 1 || W.Length < Width + 0.8 || Z1 - Z0 < Head)
		{
			Panel(Mesh, W, 0.0, W.Length, Z0, Z1, Wall);
			return;
		}
		Panel(Mesh, W, 0.0, W.Length, Z0, Z0 + Sill, Wall);
		Panel(Mesh, W, 0.0, W.Length, Z0 + Head, Z1, Wall);
		const double Step = W.Length / Count;
		double Previous = 0.0;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const double Middle = (Index + 0.5) * Step;
			const double T0 = Middle - 0.5 * Width;
			const double T1 = Middle + 0.5 * Width;
			Panel(Mesh, W, Previous, T0, Z0 + Sill, Z0 + Head, Wall);
			Window(Mesh, W, T0, T1, Z0 + Sill, Z0 + Head, Wall, Glass, 0.14);
			Previous = T1;
		}
		Panel(Mesh, W, Previous, W.Length, Z0 + Sill, Z0 + Head, Wall);
	}

	/** A ground-floor shopfront: glass between piers, a fascia, and a street awning over the footpath. */
	void Shopfront(FMB& Mesh, const FWall& W, double Z0, double Height, const FColor& Wall, const FColor& Glass, const FColor& Awning)
	{
		constexpr double GlassTop = 3.0;
		const int32 Bays = FMath::Max(1, FMath::RoundToInt32(W.Length / 3.2));
		const double Bay = W.Length / Bays;
		Panel(Mesh, W, 0.0, W.Length, Z0, Z0 + 0.15, Wall);
		Panel(Mesh, W, 0.0, W.Length, Z0 + GlassTop, Z0 + Height, Wall);
		for (int32 Index = 0; Index < Bays; ++Index)
		{
			const double T = Index * Bay;
			Panel(Mesh, W, T, T + 0.15, Z0 + 0.15, Z0 + GlassTop, Wall);
			Panel(Mesh, W, T + Bay - 0.15, T + Bay, Z0 + 0.15, Z0 + GlassTop, Wall);
			Window(Mesh, W, T + 0.15, T + Bay - 0.15, Z0 + 0.15, Z0 + GlassTop, Wall, Glass, 0.08);
		}
		const FSurface Steel(Mesh, EOzSurface::Metal);
		Mesh.Box(W.At(0.5 * W.Length, Z0 + 3.35, 1.4), FVector(W.U, 0.0), FVector(W.Length - 0.2, 2.8, 0.22), Awning);
	}

	/** One storey of a tower: white slab edge, full-height glass, and a balcony with a glass balustrade. */
	void TowerFloor(FMB& Mesh, const FWall& W, double Z0, double Height, bool bBalcony, const FColor& Slab, const FColor& Glass, const FColor& Balustrade)
	{
		Panel(Mesh, W, 0.0, W.Length, Z0, Z0 + 0.35, Slab);
		{
			const FSurface Pane(Mesh, EOzSurface::Glass);
			Panel(Mesh, W, 0.0, W.Length, Z0 + 0.35, Z0 + Height, Glass, -0.05);
		}
		if (!bBalcony || W.Length < 6.0)
		{
			return;
		}
		constexpr double Depth = 1.7;
		const double T0 = 0.4;
		const double T1 = W.Length - 0.4;
		Mesh.Box(W.At(0.5 * (T0 + T1), Z0 + 0.11, 0.5 * Depth), FVector(W.U, 0.0), FVector(T1 - T0, Depth, 0.22), Slab);
		const FSurface Pane(Mesh, EOzSurface::Glass);
		Panel(Mesh, W, T0, T1, Z0 + 0.22, Z0 + 1.22, Balustrade, Depth);
		Mesh.Quad(W.At(T0, Z0 + 0.22, 0.0), W.At(T0, Z0 + 0.22, Depth), W.At(T0, Z0 + 1.22, Depth), W.At(T0, Z0 + 1.22, 0.0), Balustrade, -FVector(W.U, 0.0));
		Mesh.Quad(W.At(T1, Z0 + 0.22, Depth), W.At(T1, Z0 + 0.22, 0.0), W.At(T1, Z0 + 1.22, 0.0), W.At(T1, Z0 + 1.22, Depth), Balustrade, FVector(W.U, 0.0));
	}

	/** A low wall round a flat roof: the outer wall carried up, its inner face and a capping. */
	void Parapet(FMB& Mesh, const FWall& W, double Z0, double Height, const FColor& Wall)
	{
		Panel(Mesh, W, 0.0, W.Length, Z0, Z0 + Height, Wall);
		Mesh.Quad(W.At(W.Length, Z0, -0.25), W.At(0.0, Z0, -0.25), W.At(0.0, Z0 + Height, -0.25), W.At(W.Length, Z0 + Height, -0.25), Wall, -FVector(W.Out, 0.0));
		Mesh.Quad(W.At(0.0, Z0 + Height, 0.0), W.At(W.Length, Z0 + Height, 0.0), W.At(W.Length, Z0 + Height, -0.25), W.At(0.0, Z0 + Height, -0.25), FMB::Shade(Wall, 0.9f), FVector::UpVector);
	}

	/** A hipped roof over the footprint's rectangle, with eaves overhanging the walls. */
	void HippedRoof(FMB& Mesh, const FRect& Rect, double Eave, double Pitch, const FColor& Colour)
	{
		const double A = 0.5 * Rect.Long + 0.5;
		const double B = 0.5 * Rect.Short + 0.5;
		const double Rise = B * FMath::Tan(FMath::DegreesToRadians(Pitch));
		const double Ridge = FMath::Max(A - B, 0.0);
		const auto At = [&](double S, double T, double Z) { return FVector(Rect.At(S, T), Z); };
		const auto Face = [&](const FVector& P0, const FVector& P1, const FVector& P2, const FVector& P3)
		{
			FVector Normal = ((P2 - P0) ^ (P3 - P1)).GetSafeNormal();
			Mesh.Quad(P0, P1, P2, P3, Colour, Normal.Z < 0.0 ? -Normal : Normal);
		};
		const double Top = Eave + Rise;
		Face(At(-A, -B, Eave), At(A, -B, Eave), At(Ridge, 0.0, Top), At(-Ridge, 0.0, Top));
		Face(At(A, B, Eave), At(-A, B, Eave), At(-Ridge, 0.0, Top), At(Ridge, 0.0, Top));
		Face(At(A, -B, Eave), At(A, B, Eave), At(Ridge, 0.0, Top), At(Ridge, 0.0, Top) + FVector(0.0, 0.0, 1e-4));
		Face(At(-A, B, Eave), At(-A, -B, Eave), At(-Ridge, 0.0, Top), At(-Ridge, 0.0, Top) + FVector(0.0, 0.0, 1e-4));
		// The soffit under the eaves.
		Mesh.Quad(At(-A, B, Eave - 0.02), At(A, B, Eave - 0.02), At(A, -B, Eave - 0.02), At(-A, -B, Eave - 0.02), FMB::Colour(232, 230, 224), FVector::DownVector);
	}

	bool FacesStreet(const FWall& W, const TArray<FRoadLine>& Roads)
	{
		const FVector2D Middle = W.A + W.U * (0.5 * W.Length);
		for (const FRoadLine& Road : Roads)
		{
			if (!Road.Bounds.ExpandBy(25.0).IsInside(Middle))
			{
				continue;
			}
			for (int32 Index = 1; Index < Road.Line.Num(); ++Index)
			{
				const FVector2D A = Road.Line[Index - 1];
				const FVector2D AB = Road.Line[Index] - A;
				const double Length = AB.Size();
				if (Length < 1e-3 || FMath::Abs(AB.Dot(W.U)) / Length < 0.8)
				{
					continue;
				}
				const double T = FMath::Clamp((Middle - A).Dot(AB) / (Length * Length), 0.0, 1.0);
				const FVector2D Nearest = A + AB * T;
				// The road must be in front of the wall, within the footpath's reach of its kerb.
				if ((Nearest - Middle).Dot(W.Out) > 0.0 && FVector2D::Distance(Nearest, Middle) < 0.5 * Road.Width + 9.0)
				{
					return true;
				}
			}
		}
		return false;
	}

	enum class EStyle : uint8 { Shed, House, LowRise, Shop, Tower };

	EStyle StyleOf(const FString& Kind, int32 Levels, double Area)
	{
		static const TSet<FString> Sheds = { TEXT("garage"), TEXT("garages"), TEXT("shed"), TEXT("hut"), TEXT("storage_tank"), TEXT("service"), TEXT("carport"), TEXT("roof"), TEXT("shelter") };
		static const TSet<FString> Houses = { TEXT("house"), TEXT("detached"), TEXT("semidetached_house"), TEXT("bungalow"), TEXT("terrace") };
		static const TSet<FString> Shops = { TEXT("retail"), TEXT("commercial"), TEXT("supermarket"), TEXT("kiosk"), TEXT("shop") };
		if (Sheds.Contains(Kind))
		{
			return EStyle::Shed;
		}
		if (Levels >= 4)
		{
			return EStyle::Tower;
		}
		if (Houses.Contains(Kind) || (Levels <= 2 && (Kind == TEXT("residential") || Kind == TEXT("yes")) && Area < 320.0))
		{
			return EStyle::House;
		}
		return Shops.Contains(Kind) ? EStyle::Shop : EStyle::LowRise;
	}

	template <int32 N>
	FColor Pick(FRandomStream& Random, const FColor (&Palette)[N])
	{
		return Palette[Random.RandRange(0, N - 1)];
	}
}

void Build(const TSharedPtr<FJsonObject>& Root, const TArray<FRoadLine>& Roads, FOzMeshBuilder& Solid)
{
	// Gold Coast palettes, sRGB.
	const FColor HouseWalls[] = { FMB::Colour(150, 88, 68), FMB::Colour(172, 118, 94), FMB::Colour(206, 188, 162), FMB::Colour(236, 233, 226),
		FMB::Colour(214, 206, 190), FMB::Colour(126, 134, 138) };
	const FColor Roofs[] = { FMB::Colour(160, 76, 52), FMB::Colour(138, 66, 50), FMB::Colour(54, 56, 58), FMB::Colour(78, 82, 76),
		FMB::Colour(224, 224, 218), FMB::Colour(188, 188, 182), FMB::Colour(96, 99, 101) };
	const FColor Renders[] = { FMB::Colour(238, 235, 228), FMB::Colour(226, 220, 208), FMB::Colour(244, 241, 234), FMB::Colour(214, 208, 198),
		FMB::Colour(201, 190, 172), FMB::Colour(232, 226, 214) };
	const FColor Glasses[] = { FMB::Colour(38, 56, 64), FMB::Colour(34, 46, 56), FMB::Colour(50, 64, 68), FMB::Colour(44, 52, 58) };
	const FColor Awnings[] = { FMB::Colour(58, 60, 64), FMB::Colour(226, 226, 220), FMB::Colour(92, 96, 98) };
	const FColor Plant = FMB::Colour(176, 178, 180);

	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Root->TryGetArrayField(TEXT("buildings"), Values))
	{
		return;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		const TSharedPtr<FJsonObject> Building = Value->AsObject();
		const TArray<FVector2D> Outline = ReadPoints(Building, TEXT("outline"));
		const TArray<int32> Triangles = ReadIndices(Building, TEXT("triangles"));
		if (Outline.Num() < 3)
		{
			continue;
		}
		const FOzMeshBuilder::FScopedStand Stand(Solid, Outline);
		const double Height = Building->GetNumberField(TEXT("height"));
		const double MinHeight = Building->GetNumberField(TEXT("min_height"));
		const int32 Levels = FMath::Max(1, static_cast<int32>(Building->GetNumberField(TEXT("levels"))));
		const FString Kind = Building->GetStringField(TEXT("kind"));
		const double Area = FMath::Abs(SignedArea(Outline));
		const EStyle Style = StyleOf(Kind, Levels, Area);
		FRandomStream Random(static_cast<int32>(HashCombine(GetTypeHash(FMath::RoundToInt32(Outline[0].X * 10.0)), GetTypeHash(FMath::RoundToInt32(Outline[0].Y * 10.0)))));

		const double Base = GroundZ + MinHeight;
		const double Top = GroundZ + Height;

		TArray<FWall> Walls;
		for (int32 Index = 0; Index < Outline.Num(); ++Index)
		{
			const FVector2D A = Outline[Index];
			const FVector2D B = Outline[(Index + 1) % Outline.Num()];
			const double Length = FVector2D::Distance(A, B);
			if (Length > 0.05)
			{
				const FVector2D U = (B - A) / Length;
				Walls.Add({ A, U, FVector2D(U.Y, -U.X), Length });
			}
		}

		// Roofs on posts, carports, sheds: plain.
		if (MinHeight > 0.0 || Style == EStyle::Shed)
		{
			const FSurface Walls0(Solid, EOzSurface::Facade);
			const FColor Colour = Pick(Random, Renders);
			Solid.Prism(Outline, Triangles, MinHeight > 0.0 ? FMath::Max(Base, Top - 0.35) : Base, Top, Colour, FMB::Shade(Colour, 0.75f));
			continue;
		}

		const FColor Glass = Pick(Random, Glasses);
		if (Style == EStyle::House)
		{
			// Raised floor, storeys of 2.9 m, a hipped roof where the footprint is near enough a rectangle.
			const FColor Wall = Pick(Random, HouseWalls);
			const double Eave = Base + 0.4 + 2.9 * FMath::Min(Levels, 2);
			{
				const FSurface Render(Solid, EOzSurface::Facade);
				for (const FWall& W : Walls)
				{
					Panel(Solid, W, 0.0, W.Length, Base, Base + 0.4, FMB::Shade(Wall, 0.8f));
					for (int32 Level = 0; Level < FMath::Min(Levels, 2); ++Level)
					{
						const double Z0 = Base + 0.4 + 2.9 * Level;
						WindowRow(Solid, W, Z0, Z0 + 2.9, 1.5, 0.9, 2.2, 3.6, Wall, Glass);
					}
				}
			}
			const FRect Rect = SmallestRect(Outline);
			const FSurface Sheet(Solid, EOzSurface::RoughConcrete);
			if (Area / FMath::Max(Rect.Long * Rect.Short, 1.0) > 0.82 && Rect.Short > 4.0)
			{
				HippedRoof(Solid, Rect, Eave, Random.FRandRange(20.0f, 25.0f), Pick(Random, Roofs));
			}
			else
			{
				Solid.Flat(Outline, Triangles, Eave, Pick(Random, Roofs));
			}
			continue;
		}

		const FColor Wall = Pick(Random, Renders);
		const bool bShopsBelow = Style == EStyle::Shop || Style == EStyle::LowRise || Style == EStyle::Tower;
		if (Style == EStyle::Tower)
		{
			// A podium storey, then balconied floors to the top, then a plant room.
			const double Floor = 3.1;
			const int32 Floors = FMath::Max(1, FMath::FloorToInt32((Height - MinHeight - 1.2) / Floor));
			const FColor Balustrade = FMB::Colour(150, 172, 178);
			const FSurface Render(Solid, EOzSurface::Facade);
			for (const FWall& W : Walls)
			{
				const bool bStreet = bShopsBelow && FacesStreet(W, Roads);
				if (bStreet)
				{
					Shopfront(Solid, W, Base, 4.2, Wall, Glass, Pick(Random, Awnings));
				}
				else
				{
					TowerFloor(Solid, W, Base, 4.2, false, Wall, Glass, Balustrade);
				}
				for (int32 Level = 1; Level < Floors; ++Level)
				{
					TowerFloor(Solid, W, Base + 4.2 + (Level - 1) * Floor, Floor, true, Wall, Glass, Balustrade);
				}
				const double Roofline = Base + 4.2 + (Floors - 1) * Floor;
				Panel(Solid, W, 0.0, W.Length, Roofline, Top, Wall);
				Parapet(Solid, W, Top, 1.2, Wall);
			}
			{
				const FSurface Deck(Solid, EOzSurface::RoughConcrete);
				Solid.Flat(Outline, Triangles, Top, FMB::Colour(170, 168, 162));
			}
			const FRect Rect = SmallestRect(Outline);
			if (Inside(Rect.Centre, Outline))
			{
				Solid.Box(FVector(Rect.Centre, Top + 1.6), FVector(Rect.Axis, 0.0), FVector(Rect.Long * 0.4, Rect.Short * 0.4, 3.2), Wall);
			}
			continue;
		}

		// Shops and other low-rise: a shopfront on walls facing a street, windows above, a parapet.
		{
			const FSurface Render(Solid, EOzSurface::Facade);
			const double Floor = 3.3;
			const int32 Floors = FMath::Max(1, FMath::FloorToInt32((Height - MinHeight) / Floor));
			const FColor Awning = Pick(Random, Awnings);
			for (const FWall& W : Walls)
			{
				const bool bStreet = bShopsBelow && FacesStreet(W, Roads);
				for (int32 Level = 0; Level < Floors; ++Level)
				{
					const double Z0 = Base + Level * Floor;
					if (Level == 0 && bStreet)
					{
						Shopfront(Solid, W, Z0, Floor, Wall, Glass, Awning);
					}
					else
					{
						WindowRow(Solid, W, Z0, Z0 + Floor, 1.6, 0.9, 2.4, 3.4, Wall, Glass);
					}
				}
				Panel(Solid, W, 0.0, W.Length, Base + Floors * Floor, Top, Wall);
				Parapet(Solid, W, Top, 0.8, Wall);
			}
		}
		{
			const FSurface Deck(Solid, EOzSurface::RoughConcrete);
			Solid.Flat(Outline, Triangles, Top, FMB::Colour(160, 158, 152));
		}
		// Rooftop plant: an air conditioner or two.
		const FRect Rect = SmallestRect(Outline);
		const int32 Units = Random.RandRange(0, 2);
		const FSurface Steel(Solid, EOzSurface::Metal);
		for (int32 Unit = 0; Unit < Units; ++Unit)
		{
			const FVector2D At = Rect.At(Random.FRandRange(-0.3, 0.3) * Rect.Long, Random.FRandRange(-0.3, 0.3) * Rect.Short);
			if (Inside(At, Outline))
			{
				Solid.Box(FVector(At, Top + 0.45), FVector(Rect.Axis, 0.0), FVector(1.2, 0.9, 0.9), Plant);
			}
		}
	}
}
}

void BuildBuildings(const TSharedPtr<FJsonObject>& Root, const TArray<FRoadLine>& Roads, FOzMeshBuilder& Solid)
{
	Buildings::Build(Root, Roads, Solid);
}
}
