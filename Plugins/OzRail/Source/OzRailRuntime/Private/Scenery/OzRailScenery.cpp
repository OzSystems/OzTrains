#include "Scenery/OzRailScenery.h"

#include "Dom/JsonObject.h"
#include "Math/RandomStream.h"
#include "Scenery/OzMeshBuilder.h"
#include "Scenery/OzHeightmap.h"
#include "Scenery/OzRailBuildings.h"
#include "Track/RailGraph.h"

namespace OzRail::Scenery
{
namespace
{
	using FMB = FOzMeshBuilder;
	using FSurface = FOzMeshBuilder::FScopedSurface;
	using FStand = FOzMeshBuilder::FScopedStand;

	// Heights in the sim frame, metres. Roads sit at the track's rail top, so
	// street track shows only its railheads; each layer of paint a few
	// millimetres above the one below.
	constexpr double GroundZ = AOzRailTrackActor::RailTopMetres - 0.01;
	constexpr double SeaZ = GroundZ + 0.0015;
	constexpr double AreaZ = GroundZ + 0.003;
	constexpr double FeatureZ = GroundZ + 0.004;
	constexpr double PathZ = GroundZ + 0.005;
	constexpr double RoadZ = AOzRailTrackActor::RailTopMetres - 0.003;
	constexpr double MarkZ = AOzRailTrackActor::RailTopMetres - 0.001;
	constexpr double KerbZ = GroundZ + 0.15;
	constexpr double PlatformZ = AOzRailTrackActor::PlatformTopMetres;
	constexpr double RailTopZ = AOzRailTrackActor::RailTopMetres;

	/**
	 * How far roads, paths and their paint lie clear of the terrain mesh: their
	 * strips cannot follow every fold of it. None on the track bed (within
	 * OverlayLiftFrom of a track), where they meet the slab exactly; all of it
	 * from OverlayLiftTo out.
	 */
	constexpr double OverlayLift = 0.06;
	constexpr double OverlayLiftFrom = 2.5;
	constexpr double OverlayLiftTo = 5.0;

	/** Contact wire height above rail top, and pole spacing. */
	constexpr double WireHeight = 5.8;
	constexpr double PoleSpacing = 32.0;

	// Palette, sRGB.
	const FColor Asphalt = FMB::Colour(54, 55, 58);
	const FColor AsphaltMinor = FMB::Colour(68, 68, 70);
	const FColor Paint = FMB::Colour(232, 230, 222);
	const FColor Concrete = FMB::Colour(186, 182, 172);
	const FColor KerbColour = FMB::Colour(150, 148, 142);
	const FColor PathColour = FMB::Colour(200, 190, 168);
	const FColor Steel = FMB::Colour(58, 61, 66);
	const FColor LightSteel = FMB::Colour(150, 152, 156);
	const FColor Timber = FMB::Colour(150, 102, 62);
	const FColor Glass = FMB::Colour(62, 80, 94);
	const FColor Mandarin = FMB::Colour(240, 118, 28);
	const FColor Tactile = FMB::Colour(232, 190, 40);
	const FColor LampGlow = FMB::Colour(255, 244, 222, 1.0f);
	const FColor ScreenGlow = FMB::Colour(255, 168, 60, 0.85f);
	const FColor Copper = FMB::Colour(96, 74, 56);

	// --- Reading scenery.json -------------------------------------------------

	TArray<FVector2D> ReadLine(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		TArray<FVector2D> Out;
		const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
		if (Object->TryGetArrayField(Field, Points))
		{
			Out.Reserve(Points->Num());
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

	TArray<int32> ReadInts(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		TArray<int32> Out;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Object->TryGetArrayField(Field, Values))
		{
			Out.Reserve(Values->Num());
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				Out.Add(static_cast<int32>(Value->AsNumber()));
			}
		}
		return Out;
	}

	TArray<TSharedPtr<FJsonObject>> ReadObjects(const TSharedPtr<FJsonObject>& Root, const TCHAR* Field)
	{
		TArray<TSharedPtr<FJsonObject>> Out;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Root.IsValid() && Root->TryGetArrayField(Field, Values))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				if (Value->Type == EJson::Object)
				{
					Out.Add(Value->AsObject());
				}
			}
		}
		return Out;
	}

	FColor ReadColour(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, const FColor& Fallback)
	{
		FString Hex;
		if (Object->TryGetStringField(Field, Hex) && Hex.StartsWith(TEXT("#")) && Hex.Len() == 7)
		{
			return FMB::Colour(FColor::FromHex(Hex));
		}
		return Fallback;
	}

	FRandomStream StreamAt(const FVector2D& Point)
	{
		return FRandomStream(static_cast<int32>(HashCombine(GetTypeHash(FMath::RoundToInt32(Point.X * 10.0)), GetTypeHash(FMath::RoundToInt32(Point.Y * 10.0)))));
	}

	FVector2D Rotate90(const FVector2D& V)
	{
		return FVector2D(-V.Y, V.X);
	}

	// --- Stations -------------------------------------------------------------

	/** A station's platforms merged into one deck: an island's two faces become one box. */
	struct FDeck
	{
		FVector2D Centre;
		FVector2D Along;
		double Length = 0.0;
		double Width = 0.0;

		/** Height of the track beside it. */
		double BaseZ = 0.0;

		FVector2D Across() const { return Rotate90(Along); }
		FVector2D At(double S, double T) const { return Centre + Along * S + Across() * T; }
		FVector At(double S, double T, double Z) const { return FVector(At(S, T), Z); }

		bool Contains(const FVector2D& Point, double Margin) const
		{
			const FVector2D D = Point - Centre;
			return FMath::Abs(D.Dot(Along)) <= 0.5 * Length + Margin && FMath::Abs(D.Dot(Across())) <= 0.5 * Width + Margin;
		}
	};

	TArray<FDeck> MergeDecks(const TArray<FOzRailPlatform>& Platforms)
	{
		TArray<FDeck> Decks;
		TArray<bool> Used;
		Used.Init(false, Platforms.Num());
		for (int32 First = 0; First < Platforms.Num(); ++First)
		{
			if (Used[First])
			{
				continue;
			}
			const FOzRailPlatform& Seed = Platforms[First];
			const FVector2D Along = Seed.Along.GetSafeNormal();
			const FVector2D Across = Rotate90(Along);
			double MinS = TNumericLimits<double>::Max(), MaxS = TNumericLimits<double>::Lowest();
			double MinT = MinS, MaxT = MaxS;
			double SumZ = 0.0;
			int32 Merged = 0;
			for (int32 Other = First; Other < Platforms.Num(); ++Other)
			{
				const FOzRailPlatform& P = Platforms[Other];
				const bool bSameStation = P.Station == Seed.Station && FVector2D::Distance(P.Centre, Seed.Centre) < 15.0
					&& FMath::Abs(P.Along.GetSafeNormal().Dot(Along)) > 0.97;
				if (Other != First && !bSameStation)
				{
					continue;
				}
				Used[Other] = true;
				SumZ += P.BaseZ;
				++Merged;
				const FVector2D PAlong = P.Along.GetSafeNormal();
				const FVector2D PAcross = Rotate90(PAlong);
				for (const double SS : { -0.5, 0.5 })
				{
					for (const double TT : { -0.5, 0.5 })
					{
						const FVector2D Corner = P.Centre + PAlong * (SS * P.Length) + PAcross * (TT * P.Width) - Seed.Centre;
						MinS = FMath::Min(MinS, Corner.Dot(Along));
						MaxS = FMath::Max(MaxS, Corner.Dot(Along));
						MinT = FMath::Min(MinT, Corner.Dot(Across));
						MaxT = FMath::Max(MaxT, Corner.Dot(Across));
					}
				}
			}
			FDeck& Deck = Decks.AddDefaulted_GetRef();
			Deck.Along = Along;
			Deck.Centre = Seed.Centre + Along * (0.5 * (MinS + MaxS)) + Across * (0.5 * (MinT + MaxT));
			Deck.Length = MaxS - MinS;
			Deck.Width = MaxT - MinT;
			Deck.BaseZ = SumZ / FMath::Max(1, Merged);
		}
		return Decks;
	}

	/** Posts and two rails, along a line at height Base. */
	void Railing(FMB& Solid, TConstArrayView<FVector> Line, double Height)
	{
		// Galvanised: plain grey reads better than the painted steel texture.
		const FSurface Plain(Solid, EOzSurface::Plain);
		for (int32 Index = 1; Index < Line.Num(); ++Index)
		{
			const FVector A = Line[Index - 1];
			const FVector B = Line[Index];
			const double Length = FVector::Dist(A, B);
			const int32 Posts = FMath::Max(1, FMath::CeilToInt32(Length / 1.8));
			for (int32 Post = 0; Post <= Posts; ++Post)
			{
				if (Post == 0 && Index > 1)
				{
					continue;
				}
				const FVector P = FMath::Lerp(A, B, static_cast<double>(Post) / Posts);
				Solid.Beam(P, P + FVector(0.0, 0.0, Height), 0.05, 0.05, LightSteel);
			}
			Solid.Beam(A + FVector(0.0, 0.0, Height), B + FVector(0.0, 0.0, Height), 0.06, 0.05, LightSteel);
			Solid.Beam(A + FVector(0.0, 0.0, 0.55 * Height), B + FVector(0.0, 0.0, 0.55 * Height), 0.04, 0.04, LightSteel);
		}
	}

	/**
	 * A light rail stop on an island or side platform: edge markings, a
	 * fabric canopy on a row of columns down the middle, timber screens, a
	 * ramp down to the street at one end, lights and a departures board.
	 * Laid out after the G:link Stage 3 stations (Architectus' design: orange
	 * fabric canopies, timber batten screens, hardwood seats).
	 */
	void BuildStation(const FDeck& Deck, double RampEnd, double RampLength, FMB& Solid, FMB& Detail)
	{
		const double HalfL = 0.5 * Deck.Length;
		const double HalfW = 0.5 * Deck.Width;
		const FVector Up = FVector::UpVector;
		const FVector Along3(Deck.Along, 0.0);

		// Edges: a pale coping and the yellow tactile warning strip set back from it.
		for (const double Side : { -1.0, 1.0 })
		{
			const TArray<FVector2D> Edge = { Deck.At(-HalfL, Side * (HalfW - 0.12)), Deck.At(HalfL, Side * (HalfW - 0.12)) };
			{
				const FSurface Coping(Detail, EOzSurface::Concrete);
				Detail.Ribbon(Edge, 0.0, 0.24, PlatformZ + 0.004, Concrete);
			}
			const TArray<FVector2D> Strip = { Deck.At(-HalfL + 0.3, Side * (HalfW - 0.75)), Deck.At(HalfL - 0.3, Side * (HalfW - 0.75)) };
			Detail.Ribbon(Strip, 0.0, 0.3, PlatformZ + 0.005, Tactile);
		}

		// The canopy: columns down the middle carrying a spine, and an orange
		// membrane that rises across the platform and dips between the columns.
		// The station's shelter in OpenStreetMap covers the whole platform, so the
		// canopy runs nearly its full length, leaving the ends open.
		const double CanopyLength = FMath::Max(0.5 * Deck.Length, Deck.Length - 6.0);
		const int32 Bays = FMath::Max(1, FMath::RoundToInt32(CanopyLength / 6.0));
		const double Bay = CanopyLength / Bays;
		const double Eave = 3.1;
		const double Rise = 0.45;
		const double Overhang = FMath::Min(HalfW + 0.25, HalfW * 1.05);
		const FSurface ColumnSteel(Solid, EOzSurface::Metal);
		for (int32 Column = 0; Column <= Bays; ++Column)
		{
			const double S = -0.5 * CanopyLength + Column * Bay;
			const FVector Foot = Deck.At(S, 0.0, PlatformZ);
			Solid.Cylinder(Foot, Eave + Rise - 0.05, 0.13, 0.11, 10, Steel);
			// Arms out to each eave.
			for (const double Side : { -1.0, 1.0 })
			{
				Solid.Beam(Deck.At(S, 0.0, PlatformZ + Eave + Rise - 0.2), Deck.At(S, Side * Overhang, PlatformZ + Eave), 0.09, 0.12, Steel);
			}
		}
		Solid.Beam(Deck.At(-0.5 * CanopyLength, 0.0, PlatformZ + Eave + Rise - 0.12), Deck.At(0.5 * CanopyLength, 0.0, PlatformZ + Eave + Rise - 0.12), 0.16, 0.18, Steel);

		const int32 AcrossSteps = 12;
		const int32 AlongSteps = Bays * 8;
		const auto MembraneZ = [&](double S, double T)
		{
			const double Arch = 1.0 - FMath::Square(T / Overhang);
			const double Phase = (S + 0.5 * CanopyLength) / Bay;
			const double Dip = FMath::Square(FMath::Sin(UE_PI * Phase));
			return PlatformZ + Eave + Rise * Arch - 0.18 * Dip * Arch;
		};
		for (int32 I = 0; I < AlongSteps; ++I)
		{
			const double S0 = -0.5 * CanopyLength + CanopyLength * I / AlongSteps;
			const double S1 = -0.5 * CanopyLength + CanopyLength * (I + 1) / AlongSteps;
			for (int32 J = 0; J < AcrossSteps; ++J)
			{
				const double T0 = -Overhang + 2.0 * Overhang * J / AcrossSteps;
				const double T1 = -Overhang + 2.0 * Overhang * (J + 1) / AcrossSteps;
				const FVector A = Deck.At(S0, T0, MembraneZ(S0, T0));
				const FVector B = Deck.At(S1, T0, MembraneZ(S1, T0));
				const FVector C = Deck.At(S1, T1, MembraneZ(S1, T1));
				const FVector D = Deck.At(S0, T1, MembraneZ(S0, T1));
				FVector Normal = ((C - A) ^ (D - B)).GetSafeNormal();
				if (Normal.Z < 0.0)
				{
					Normal = -Normal;
				}
				Detail.Quad(A, B, C, D, Mandarin, Normal);
			}
		}
		// Aluminium edge members along the eaves.
		const FSurface EdgeMetal(Detail, EOzSurface::Metal);
		for (const double Side : { -1.0, 1.0 })
		{
			for (int32 I = 0; I < AlongSteps; ++I)
			{
				const double S0 = -0.5 * CanopyLength + CanopyLength * I / AlongSteps;
				const double S1 = -0.5 * CanopyLength + CanopyLength * (I + 1) / AlongSteps;
				Detail.Beam(Deck.At(S0, Side * Overhang, MembraneZ(S0, Side * Overhang) - 0.03), Deck.At(S1, Side * Overhang, MembraneZ(S1, Side * Overhang) - 0.03), 0.06, 0.08, LightSteel);
			}
		}
		// Lights under the spine.
		for (int32 Column = 0; Column < Bays; ++Column)
		{
			const double S = -0.5 * CanopyLength + (Column + 0.5) * Bay;
			Detail.Box(Deck.At(S, 0.0, PlatformZ + Eave + Rise - 0.26), Along3, FVector(1.4, 0.14, 0.04), LampGlow);
		}

		// Timber batten screens down the middle, between the columns.
		for (int32 Screen = 0; Screen < Bays; ++Screen)
		{
			if (Bays > 2 && (Screen == 0 || Screen == Bays - 1))
			{
				continue; // Open at the ends of the canopy.
			}
			const double S0 = -0.5 * CanopyLength + Screen * Bay + 0.35;
			const double S1 = S0 + Bay - 0.7;
			Solid.Beam(Deck.At(S0, 0.0, PlatformZ + 0.05), Deck.At(S1, 0.0, PlatformZ + 0.05), 0.08, 0.1, Steel);
			Solid.Beam(Deck.At(S0, 0.0, PlatformZ + 2.25), Deck.At(S1, 0.0, PlatformZ + 2.25), 0.08, 0.06, Steel);
			const FSurface Battens(Solid, EOzSurface::Timber);
			for (double S = S0; S <= S1 + 1e-3; S += 0.11)
			{
				Solid.Box(Deck.At(S, 0.0, PlatformZ + 1.15), Along3, FVector(0.045, 0.06, 2.2), Timber);
			}
		}

		// The ramp down to the street, with handrails.
		if (RampLength > 0.5)
		{
			const double RampWidth = FMath::Min(Deck.Width - 0.6, 3.2);
			const double Dir = RampEnd >= 0.0 ? 1.0 : -1.0;
			const double S0 = Dir * HalfL;
			const double S1 = Dir * (HalfL + RampLength);
			const double HalfR = 0.5 * RampWidth;
			const FVector A = Deck.At(S0, -HalfR, PlatformZ);
			const FVector B = Deck.At(S0, HalfR, PlatformZ);
			const FVector C = Deck.At(S1, HalfR, GroundZ + 0.01);
			const FVector D = Deck.At(S1, -HalfR, GroundZ + 0.01);
			const FVector RampUp = ((C - A) ^ (D - B)).GetSafeNormal() * (((C - A) ^ (D - B)).Z >= 0.0 ? 1.0 : -1.0);
			const FSurface RampConcrete(Solid, EOzSurface::Concrete);
			Solid.Quad(A, B, C, D, Concrete, RampUp);
			for (const double Side : { -1.0, 1.0 })
			{
				const FVector Top0 = Deck.At(S0, Side * HalfR, PlatformZ);
				const FVector Top1 = Deck.At(S1, Side * HalfR, GroundZ + 0.01);
				const FVector Bottom0 = Deck.At(S0, Side * HalfR, GroundZ);
				const FVector Bottom1 = Deck.At(S1, Side * HalfR, GroundZ);
				Solid.Quad(Bottom0, Bottom1, Top1, Top0, KerbColour, FVector(Deck.Across() * Side, 0.0));
				Railing(Solid, { Top0, Top1 }, 1.0);
			}
			// The deck's end beside the ramp is closed by railings.
			for (const double Side : { -1.0, 1.0 })
			{
				Railing(Solid, { Deck.At(S0, Side * HalfR, PlatformZ), Deck.At(S0, Side * (HalfW - 0.9), PlatformZ) }, 1.0);
			}
			// A station totem at the top of the ramp.
			const FVector Totem = Deck.At(S0 - Dir * 1.2, HalfW - 0.6, PlatformZ);
			Solid.Box(Totem + FVector(0.0, 0.0, 1.3), Along3, FVector(0.18, 0.5, 2.6), Steel);
			Detail.Box(Totem + FVector(0.0, 0.0, 2.35), Along3, FVector(0.2, 0.52, 0.32), Mandarin);
		}
		// The far end: a railing across it.
		{
			const double Far = RampEnd >= 0.0 ? -HalfL : HalfL;
			Railing(Solid, { Deck.At(Far, -(HalfW - 0.9), PlatformZ), Deck.At(Far, HalfW - 0.9, PlatformZ) }, 1.0);
		}

		// Light poles beyond the canopy, and the departures board under it.
		const FSurface PoleSteel(Solid, EOzSurface::Metal);
		const double LightAt = 0.5 * CanopyLength + 0.5 * (HalfL - 0.5 * CanopyLength);
		for (const double S : { -LightAt, LightAt })
		{
			const FVector Foot = Deck.At(S, 0.0, PlatformZ);
			Solid.Cylinder(Foot, 5.2, 0.08, 0.06, 8, Steel);
			Detail.Box(Foot + FVector(0.0, 0.0, 5.25), Along3, FVector(0.7, 0.25, 0.12), Steel);
			Detail.Box(Foot + FVector(0.0, 0.0, 5.18), Along3, FVector(0.6, 0.2, 0.03), LampGlow);
		}
		const FVector Board = Deck.At(0.5 * Bay, 0.0, PlatformZ + Eave - 0.25);
		Detail.Box(Board, FVector(Deck.Across(), 0.0), FVector(0.12, 1.6, 0.45), Steel);
		for (const double Side : { -1.0, 1.0 })
		{
			Detail.Box(Board + FVector(Deck.Across() * (Side * 0.065), 0.0), FVector(Deck.Across(), 0.0), FVector(0.01, 1.45, 0.34), ScreenGlow);
		}
		Detail.Beam(Board + FVector(0.0, 0.0, 0.22), Deck.At(0.5 * Bay, 0.0, PlatformZ + Eave + Rise - 0.2), 0.05, 0.05, Steel);
	}

	// --- Furniture --------------------------------------------------------------

	void BuildFurniture(const FString& Kind, const FVector& Foot, const FVector2D& Facing, FMB& Solid, FMB& Detail)
	{
		const FVector F(Facing.GetSafeNormal(), 0.0);
		const FVector L(-F.Y, F.X, 0.0);
		const auto Z = [](double H) { return FVector(0.0, 0.0, H); };

		const FSurface Metal(Solid, EOzSurface::Metal);
		if (Kind == TEXT("bench"))
		{
			{
				const FSurface Seat(Solid, EOzSurface::Timber);
				Solid.Box(Foot + Z(0.44), F, FVector(1.8, 0.46, 0.06), Timber);
				Solid.Box(Foot + Z(0.7) - L * 0.21, F, FVector(1.8, 0.05, 0.38), Timber);
			}
			for (const double S : { -0.75, 0.75 })
			{
				Solid.Box(Foot + F * S + Z(0.22), F, FVector(0.06, 0.42, 0.44), Steel);
				Solid.Box(Foot + F * S + Z(0.62) + L * 0.0, F, FVector(0.05, 0.4, 0.04), Steel);
			}
		}
		else if (Kind == TEXT("validator"))
		{
			Solid.Box(Foot + Z(0.5), F, FVector(0.14, 0.12, 1.0), Steel);
			Solid.Box(Foot + Z(1.15), F, FVector(0.2, 0.16, 0.32), FMB::Colour(40, 42, 46));
			Detail.Box(Foot + Z(1.18) + L * 0.081, F, FVector(0.14, 0.005, 0.12), FMB::Colour(120, 220, 160, 0.7f));
		}
		else if (Kind == TEXT("ticket_machine"))
		{
			Solid.Box(Foot + Z(0.92), F, FVector(0.75, 0.5, 1.84), FMB::Colour(48, 50, 55));
			Detail.Box(Foot + Z(1.35) + L * 0.252, F, FVector(0.4, 0.005, 0.3), FMB::Colour(150, 200, 255, 0.6f));
			Detail.Box(Foot + Z(1.8) + L * 0.252, F, FVector(0.7, 0.005, 0.07), Mandarin);
		}
		else if (Kind == TEXT("bin"))
		{
			Solid.Cylinder(Foot, 0.9, 0.28, 0.3, 10, FMB::Colour(52, 70, 58));
		}
		else if (Kind == TEXT("fountain"))
		{
			Solid.Box(Foot + Z(0.5), F, FVector(0.3, 0.3, 1.0), LightSteel);
		}
		else if (Kind == TEXT("help_phone"))
		{
			Solid.Box(Foot + Z(0.75), F, FVector(0.25, 0.2, 1.5), Steel);
			Detail.Box(Foot + Z(1.3) + L * 0.101, F, FVector(0.18, 0.005, 0.18), FMB::Colour(255, 80, 60, 0.5f));
		}
		else if (Kind == TEXT("display"))
		{
			Solid.Cylinder(Foot, 2.4, 0.06, 0.06, 8, Steel);
			Detail.Box(Foot + Z(2.6), L, FVector(0.08, 1.2, 0.4), Steel);
			Detail.Box(Foot + Z(2.6), L, FVector(0.1, 1.1, 0.3), ScreenGlow);
		}
		else if (Kind == TEXT("signals"))
		{
			Solid.Cylinder(Foot, 3.6, 0.09, 0.08, 8, Steel);
			Detail.Box(Foot + Z(3.2), F, FVector(0.3, 0.3, 0.95), FMB::Colour(30, 30, 32));
			Detail.Box(Foot + Z(3.5) + F * 0.16, F, FVector(0.02, 0.2, 0.2), FMB::Colour(255, 40, 30, 0.8f));
			Detail.Box(Foot + Z(2.9) + F * 0.16, F, FVector(0.02, 0.2, 0.2), FMB::Colour(20, 40, 25));
		}
		else if (Kind == TEXT("bus_stop"))
		{
			Solid.Cylinder(Foot, 2.6, 0.04, 0.04, 6, LightSteel);
			Detail.Box(Foot + Z(2.4), L, FVector(0.03, 0.45, 0.35), FMB::Colour(230, 200, 40));
		}
		else if (Kind == TEXT("lamp"))
		{
			Solid.Cylinder(Foot, 6.5, 0.1, 0.07, 8, Steel);
			Detail.Box(Foot + Z(6.5), F, FVector(0.6, 0.25, 0.1), Steel);
			Detail.Box(Foot + Z(6.44), F, FVector(0.5, 0.2, 0.03), LampGlow);
		}
		else if (Kind == TEXT("bike_rack"))
		{
			Solid.Beam(Foot + Z(0.0), Foot + Z(0.8), 0.05, 0.05, LightSteel);
			Solid.Beam(Foot + F * 0.7, Foot + F * 0.7 + Z(0.8), 0.05, 0.05, LightSteel);
			Solid.Beam(Foot + Z(0.8), Foot + F * 0.7 + Z(0.8), 0.05, 0.05, LightSteel);
		}
		else if (Kind == TEXT("flagpole"))
		{
			Solid.Cylinder(Foot, 8.0, 0.06, 0.04, 6, LightSteel);
		}
	}

	// --- Trees ----------------------------------------------------------------

	void BuildTree(const FString& Kind, const FVector& Foot, FMB& Detail)
	{
		FRandomStream Random = StreamAt(FVector2D(Foot));
		const FColor Bark = FMB::Colour(96, 78, 62);
		if (Kind == TEXT("pine"))
		{
			// Norfolk Island pine: a straight trunk with whorls of near-level branches a metre
			// or so apart, each hung with drooping sprays of needles, and sky between the whorls.
			const double Height = Random.FRandRange(18.0, 28.0);
			Detail.Cylinder(Foot, Height, 0.42, 0.07, 9, Bark, false);
			const FColor Needles[] = { FMB::Colour(38, 66, 40), FMB::Colour(44, 74, 44), FMB::Colour(33, 58, 36) };
			const double FirstWhorl = Height * Random.FRandRange(0.22, 0.32);
			for (double Z = FirstWhorl; Z < Height - 0.6; Z += Random.FRandRange(1.1, 1.6))
			{
				const double T = (Z - FirstWhorl) / (Height - FirstWhorl); // 0 at the lowest whorl, 1 at the top
				const double Length = FMath::Lerp(5.2, 0.7, FMath::Pow(T, 0.85)) * Random.FRandRange(0.8, 1.1);
				const int32 Branches = Random.RandRange(5, 7);
				const double Turn = Random.FRandRange(0.0, UE_TWO_PI);
				for (int32 Branch = 0; Branch < Branches; ++Branch)
				{
					if (T < 0.6 && Random.FRand() < 0.12)
					{
						continue; // a branch lost here and there low down
					}
					const double Angle = Turn + UE_TWO_PI * (Branch + Random.FRandRange(-0.15, 0.15)) / Branches;
					const FVector Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
					const FVector Side(-Out.Y, Out.X, 0.0);
					const FVector Base = Foot + FVector(0.0, 0.0, Z);
					const FVector Tip = Base + Out * Length + FVector(0.0, 0.0, Length * 0.12); // tips turn up a little
					Detail.Beam(Base, Tip, 0.08, 0.08, Bark);

					// Sprays hang from both sides along the branch, shorter towards the tip.
					const FColor& Colour = Needles[Random.RandRange(0, UE_ARRAY_COUNT(Needles) - 1)];
					const int32 Sprays = FMath::Max(2, FMath::RoundToInt32(Length / 0.45));
					for (int32 Spray = 0; Spray < Sprays; ++Spray)
					{
						const double Along = (Spray + 0.5) / Sprays;
						const FVector On = FMath::Lerp(Base, Tip, Along);
						const double Reach = FMath::Lerp(0.9, 0.45, Along) * Random.FRandRange(0.85, 1.15);
						for (const double Hand : { -1.0, 1.0 })
						{
							const FVector Hang = On + Side * (Hand * Reach * 0.7) + Out * 0.25 - FVector(0.0, 0.0, Reach * 0.8);
							const FVector Root0 = On - Out * 0.18;
							const FVector Root1 = On + Out * 0.18;
							Detail.Triangle(Root0, Root1, Hang, Colour); // both faces: seen from above and below
							Detail.Triangle(Root1, Root0, Hang, Colour);
						}
					}
				}
			}
			Detail.Cylinder(Foot + FVector(0.0, 0.0, Height - 0.6), 1.8, 0.28, 0.0, 6, Needles[0]); // the leader
		}
		else if (Kind == TEXT("palm"))
		{
			const double Height = Random.FRandRange(7.0, 10.0);
			const FVector Lean(Random.FRandRange(-0.4, 0.4), Random.FRandRange(-0.4, 0.4), 0.0);
			const FVector Top = Foot + Lean + FVector(0.0, 0.0, Height);
			Detail.Beam(Foot, Top, 0.3, 0.3, Bark);
			const FColor Fronds = FMB::Colour(76, 112, 52);
			for (int32 Frond = 0; Frond < 9; ++Frond)
			{
				const double Angle = UE_TWO_PI * (Frond + Random.FRand() * 0.5) / 9.0;
				const FVector D(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
				const FVector Side(-D.Y, D.X, 0.0);
				const FVector Mid = Top + D * 1.8 + FVector(0.0, 0.0, 0.4);
				const FVector Tip = Top + D * 3.6 - FVector(0.0, 0.0, 1.3);
				Detail.Triangle(Top, Mid + Side * 0.45, Mid - Side * 0.45, Fronds);
				Detail.Triangle(Mid + Side * 0.45, Tip, Mid - Side * 0.45, Fronds);
			}
		}
		else
		{
			const double Trunk = Random.FRandRange(2.2, 3.6);
			const double Radius = Random.FRandRange(2.2, 3.8);
			Detail.Cylinder(Foot, Trunk + Radius * 0.6, 0.24, 0.16, 7, Bark, false);
			const FColor Leaves = FMB::Colour(Random.RandRange(58, 82), Random.RandRange(92, 116), Random.RandRange(42, 56));
			Detail.Ellipsoid(Foot + FVector(0.0, 0.0, Trunk + Radius * 0.75), FVector(Radius, Radius * Random.FRandRange(0.85, 1.0), Radius * 0.8), 5, 9, Leaves);
		}
	}

	// --- Streets and ground ----------------------------------------------------

	bool IsMajorRoad(const FString& Kind)
	{
		return Kind.StartsWith(TEXT("trunk")) || Kind.StartsWith(TEXT("primary")) || Kind.StartsWith(TEXT("secondary"))
			|| Kind.StartsWith(TEXT("tertiary")) || Kind == TEXT("motorway");
	}

	void BuildRoads(const TSharedPtr<FJsonObject>& Root, FMB& Solid, FMB& Detail)
	{
		for (const TSharedPtr<FJsonObject>& Road : ReadObjects(Root, TEXT("roads")))
		{
			const TArray<FVector2D> Line = FMB::Densify(ReadLine(Road, TEXT("points")), 4.0);
			const FString Kind = Road->GetStringField(TEXT("kind"));
			const double Width = Road->GetNumberField(TEXT("width"));
			const int32 Lanes = static_cast<int32>(Road->GetNumberField(TEXT("lanes")));
			const bool bOneWay = Road->GetBoolField(TEXT("oneway"));
			const bool bMajor = IsMajorRoad(Kind);
			{
				const FSurface Surface(Detail, EOzSurface::Asphalt);
				Detail.Ribbon(Line, 0.0, Width, RoadZ, bMajor ? Asphalt : AsphaltMinor);
			}

			// Street lights down both sides of main roads: galvanised poles with an arm out over the road.
			if (bMajor)
			{
				const FSurface LampSurface(Solid, EOzSurface::Plain);
				const FColor Galvanised = FMB::Colour(164, 168, 170);
				const double Length = FMB::LineLength(Line);
				for (double At = 12.0; At < Length; At += 35.0)
				{
					const TArray<FVector2D> Piece = FMB::SubLine(Line, At, FMath::Min(At + 1.0, Length));
					if (Piece.Num() < 2)
					{
						continue;
					}
					const FVector2D Along = (Piece.Last() - Piece[0]).GetSafeNormal();
					const FVector2D Left = Rotate90(Along);
					for (const double Side : { -1.0, 1.0 })
					{
						const FVector2D Foot = Piece[0] + Left * (Side * (0.5 * Width + 1.0));
						const FVector2D Over = Foot - Left * (Side * 2.2);
						const FStand Stand(Solid, Foot);
						Solid.Cylinder(FVector(Foot, GroundZ - 0.1), 9.1, 0.11, 0.07, 8, Galvanised);
						Solid.Beam(FVector(Foot, GroundZ + 8.8), FVector(Over, GroundZ + 9.3), 0.07, 0.07, Galvanised);
						Solid.Box(FVector(Over, GroundZ + 9.25), FVector(Left * -Side, 0.0), FVector(0.7, 0.3, 0.14), FMB::Colour(120, 124, 126));
					}
				}
			}

			if (!bMajor && Kind != TEXT("residential"))
			{
				continue;
			}
			// Lane lines: dashed between lanes one way, solid down the middle of a two-way road.
			for (int32 Lane = 1; Lane < Lanes; ++Lane)
			{
				const double Offset = -0.5 * Width + Width * Lane / Lanes;
				if (!bOneWay && Lane * 2 == Lanes)
				{
					Detail.Ribbon(Line, Offset, 0.1, MarkZ, Paint);
				}
				else
				{
					Detail.DashedRibbon(Line, Offset, 0.1, MarkZ, 3.0, 9.0, Paint);
				}
			}
			if (bMajor && Width > 5.0)
			{
				Detail.Ribbon(Line, 0.5 * Width - 0.3, 0.1, MarkZ, Paint);
				Detail.Ribbon(Line, -0.5 * Width + 0.3, 0.1, MarkZ, Paint);
			}
		}

		for (const TSharedPtr<FJsonObject>& Path : ReadObjects(Root, TEXT("paths")))
		{
			const TArray<FVector2D> Line = FMB::Densify(ReadLine(Path, TEXT("points")), 4.0);
			const FString Kind = Path->GetStringField(TEXT("kind"));
			const double Width = Path->GetNumberField(TEXT("width"));
			if (Kind == TEXT("crossing"))
			{
				// Signalised crossings: a pair of white lines either side of the walk.
				Detail.Ribbon(Line, 0.5 * Width, 0.2, MarkZ + 0.0005, Paint);
				Detail.Ribbon(Line, -0.5 * Width, 0.2, MarkZ + 0.0005, Paint);
			}
			else if (Kind == TEXT("sidewalk"))
			{
				const FSurface Surface(Solid, EOzSurface::Concrete);
				Solid.RaisedRibbon(Line, Width, GroundZ - 0.1, KerbZ, Concrete, KerbColour);
			}
			else
			{
				const FSurface Surface(Detail, Kind == TEXT("steps") ? EOzSurface::Concrete : EOzSurface::RoughConcrete);
				Detail.Ribbon(Line, 0.0, Width, PathZ, Kind == TEXT("steps") ? Concrete : PathColour);
			}
		}
	}

	void BuildAreas(const TSharedPtr<FJsonObject>& Root, FMB& Detail)
	{
		static const TMap<FString, TPair<FColor, double>> Covers =
		{
			{ TEXT("grass"), { FMB::Colour(92, 124, 62), AreaZ } },
			{ TEXT("park"), { FMB::Colour(84, 120, 58), AreaZ } },
			{ TEXT("pitch"), { FMB::Colour(76, 132, 64), FeatureZ } },
			{ TEXT("playground"), { FMB::Colour(170, 140, 110), FeatureZ } },
			{ TEXT("pool"), { FMB::Colour(70, 170, 205), FeatureZ } },
			{ TEXT("water"), { FMB::Colour(40, 96, 124), FeatureZ } },
			{ TEXT("sand"), { FMB::Colour(228, 210, 168), AreaZ } },
			{ TEXT("wood"), { FMB::Colour(50, 80, 44), AreaZ } },
			{ TEXT("scrub"), { FMB::Colour(96, 110, 64), AreaZ } },
			{ TEXT("rock"), { FMB::Colour(138, 128, 116), AreaZ } },
			{ TEXT("parking"), { FMB::Colour(78, 78, 80), FeatureZ } },
			{ TEXT("plaza"), { FMB::Colour(196, 190, 178), FeatureZ } },
		};
		for (const TSharedPtr<FJsonObject>& Area : ReadObjects(Root, TEXT("areas")))
		{
			const FString Kind = Area->GetStringField(TEXT("kind"));
			const TPair<FColor, double>* Cover = Covers.Find(Kind);
			if (Cover != nullptr)
			{
				const EOzSurface Surface = (Kind == TEXT("grass") || Kind == TEXT("park") || Kind == TEXT("pitch") || Kind == TEXT("wood") || Kind == TEXT("scrub"))
					? EOzSurface::Grass
					: Kind == TEXT("sand") ? EOzSurface::Sand
					: (Kind == TEXT("parking") || Kind == TEXT("plaza") || Kind == TEXT("rock") || Kind == TEXT("playground")) ? EOzSurface::RoughConcrete
					: EOzSurface::Plain;
				const FSurface Scope(Detail, Surface);
				Detail.Flat(ReadLine(Area, TEXT("outline")), ReadInts(Area, TEXT("triangles")), Cover->Value, Cover->Key);
			}
		}

		const TSharedPtr<FJsonObject>* Sea = nullptr;
		if (Root->TryGetObjectField(TEXT("sea"), Sea))
		{
			Detail.Flat(ReadLine(*Sea, TEXT("outline")), ReadInts(*Sea, TEXT("triangles")), SeaZ, FMB::Colour(34, 92, 122));
		}
	}

	void BuildShelters(const TSharedPtr<FJsonObject>& Root, FMB& Solid)
	{
		for (const TSharedPtr<FJsonObject>& Shelter : ReadObjects(Root, TEXT("shelters")))
		{
			if (Shelter->GetStringField(TEXT("on")) == TEXT("platform"))
			{
				continue; // The station builds its own canopy.
			}
			const TArray<FVector2D> Outline = ReadLine(Shelter, TEXT("outline"));
			const TArray<int32> Triangles = ReadInts(Shelter, TEXT("triangles"));
			const FStand Stand(Solid, Outline);
			const FSurface Metal(Solid, EOzSurface::Metal);
			Solid.Prism(Outline, Triangles, GroundZ + 2.55, GroundZ + 2.7, LightSteel, FMB::Colour(205, 205, 210));
			const int32 Step = FMath::Max(1, Outline.Num() / 4);
			for (int32 Index = 0; Index < Outline.Num(); Index += Step)
			{
				Solid.Beam(FVector(Outline[Index], KerbZ), FVector(Outline[Index], GroundZ + 2.55), 0.08, 0.08, Steel);
			}
		}
	}

	void BuildBarriers(const TSharedPtr<FJsonObject>& Root, FMB& Solid)
	{
		for (const TSharedPtr<FJsonObject>& Barrier : ReadObjects(Root, TEXT("barriers")))
		{
			const TArray<FVector2D> Line = FMB::Densify(ReadLine(Barrier, TEXT("points")), 4.0);
			const FString Kind = Barrier->GetStringField(TEXT("kind"));
			if (Kind == TEXT("wall"))
			{
				const FSurface Surface(Solid, EOzSurface::Concrete);
				Solid.RaisedRibbon(Line, 0.25, GroundZ, GroundZ + 1.2, Concrete, Concrete);
			}
			else if (Kind == TEXT("hedge"))
			{
				Solid.RaisedRibbon(Line, 0.8, GroundZ, GroundZ + 1.2, FMB::Colour(56, 92, 46), FMB::Colour(50, 84, 42));
			}
			else
			{
				TArray<FVector> Line3;
				for (const FVector2D& Point : Line)
				{
					Line3.Add(FVector(Point, GroundZ));
				}
				Railing(Solid, Line3, Kind == TEXT("fence") ? 1.5 : 1.0);
			}
		}
	}

	// --- Overhead line ----------------------------------------------------------

	struct FTrackPoint
	{
		FVector2D Position;
		int32 Edge;
	};

	/**
	 * The overhead line. Where two tracks run side by side, a pole stands
	 * between them with an arm out over each (or, where they are far apart,
	 * one pole each on the inside, so none stand in the road); a lone track
	 * has its poles on its left. The contact wire follows every track.
	 */
	void BuildOverhead(const FInputs& Inputs, const TArray<FDeck>& Decks, FMB& Solid, FMB& Detail)
	{
		const FRailGraph& Graph = *Inputs.Graph;
		constexpr double Wire = RailTopZ + WireHeight;
		constexpr double Neighbour = 12.0;
		constexpr double SharedPoleSpacing = 9.5;

		TArray<FTrackPoint> AllPoints;
		for (int32 EdgeId = Inputs.FirstEdge; EdgeId < Inputs.EndEdge; ++EdgeId)
		{
			for (const FVector& Point : Graph.GetEdge(EdgeId).Centreline)
			{
				AllPoints.Add({ FVector2D(Point), EdgeId });
			}
		}

		const auto WireAlong = [&](TConstArrayView<FVector> Line)
		{
			for (int32 Index = 1; Index < Line.Num(); ++Index)
			{
				Detail.Beam(FVector(FVector2D(Line[Index - 1]), Wire), FVector(FVector2D(Line[Index]), Wire), 0.025, 0.025, Copper);
			}
		};
		const auto Pole = [&](const FVector2D& Foot, TConstArrayView<FVector2D> Over)
		{
			const FSurface PoleMetal(Solid, EOzSurface::Metal);
			const FSurface ArmMetal(Detail, EOzSurface::Metal);
			Solid.Cylinder(FVector(Foot, GroundZ), Wire + 1.4 - GroundZ, 0.15, 0.11, 10, Steel);
			for (const FVector2D& Track : Over)
			{
				const FVector2D Across = (Track - Foot).GetSafeNormal();
				const FVector Hanger(Track + Across * 0.25, Wire + 0.45);
				Detail.Beam(FVector(Foot, Wire + 1.1), Hanger, 0.06, 0.06, Steel);
				Detail.Beam(FVector(Foot, Wire + 0.25), Hanger, 0.05, 0.05, Steel);
				Detail.Beam(Hanger, FVector(Track + Across * 0.25, Wire), 0.03, 0.03, Steel);
			}
		};
		// A pole may not stand on a platform, nor within reach of any track (crossovers included).
		const auto OnDeck = [&](const FVector2D& Point)
		{
			if (Decks.ContainsByPredicate([&](const FDeck& Deck) { return Deck.Contains(Point, 0.5); }))
			{
				return true;
			}
			for (int32 EdgeId = Inputs.FirstEdge; EdgeId < Inputs.EndEdge; ++EdgeId)
			{
				const TArray<FVector>& Line = Graph.GetEdge(EdgeId).Centreline;
				for (int32 Index = 1; Index < Line.Num(); ++Index)
				{
					const FVector2D A(Line[Index - 1]);
					const FVector2D B(Line[Index]);
					const FVector2D AB = B - A;
					const double T = AB.SizeSquared() > 0.0 ? FMath::Clamp((Point - A).Dot(AB) / AB.SizeSquared(), 0.0, 1.0) : 0.0;
					if (FVector2D::Distance(A + AB * T, Point) < 2.2)
					{
						return true;
					}
				}
			}
			return false;
		};

		for (int32 EdgeId = Inputs.FirstEdge; EdgeId < Inputs.EndEdge; ++EdgeId)
		{
			const FRailEdge& Edge = Graph.GetEdge(EdgeId);
			const double Length = Edge.Length();
			WireAlong(Edge.Centreline);

			for (double Distance = 0.5 * FMath::Fmod(Length, PoleSpacing); Distance < Length; Distance += PoleSpacing)
			{
				FRailPosition Position;
				Position.Edge = EdgeId;
				Position.Distance = Distance;
				const FVector2D Centre(Graph.Locate(Position));
				const FVector2D Left = Rotate90(FVector2D(Graph.Tangent(Position)).GetSafeNormal());

				const FTrackPoint* Nearest = nullptr;
				double NearestDistance = Neighbour;
				for (const FTrackPoint& Other : AllPoints)
				{
					const double D = FVector2D::Distance(Other.Position, Centre);
					if (Other.Edge != EdgeId && D < NearestDistance)
					{
						Nearest = &Other;
						NearestDistance = D;
					}
				}

				if (Nearest == nullptr)
				{
					const FVector2D Foot = Centre + Left * 2.7;
					if (!OnDeck(Foot))
					{
						Pole(Foot, { Centre });
					}
				}
				else if (NearestDistance <= SharedPoleSpacing)
				{
					// One pole between the pair, put up by the lower numbered edge.
					const FVector2D Foot = 0.5 * (Centre + Nearest->Position);
					if (EdgeId < Nearest->Edge && !OnDeck(Foot))
					{
						Pole(Foot, { Centre, Nearest->Position });
					}
				}
				else
				{
					const FVector2D Foot = Centre + (Nearest->Position - Centre).GetSafeNormal() * 2.7;
					if (!OnDeck(Foot))
					{
						Pole(Foot, { Centre });
					}
				}
			}
		}
		for (const TArray<FVector>& Line : Inputs.VisualTracks)
		{
			WireAlong(Line);
		}
	}

	/**
	 * Embedded track: a concrete slab the rails are set in, under every track
	 * and through junctions, with each rail's polished head and the dark
	 * flangeway groove on its inside.
	 */
	/** Height of a track at the point of it nearest (X, Y). */
	double HeightAlong(TConstArrayView<FVector> Line, double X, double Y)
	{
		const FVector2D At(X, Y);
		double Best = TNumericLimits<double>::Max();
		double Z = Line.IsEmpty() ? 0.0 : Line[0].Z;
		for (int32 Index = 1; Index < Line.Num(); ++Index)
		{
			const FVector2D A(Line[Index - 1]);
			const FVector2D AB = FVector2D(Line[Index]) - A;
			const double LengthSquared = AB.SizeSquared();
			const double T = LengthSquared > 0.0 ? FMath::Clamp((At - A).Dot(AB) / LengthSquared, 0.0, 1.0) : 0.0;
			const double Distance = FVector2D::DistSquared(At, A + AB * T);
			if (Distance < Best)
			{
				Best = Distance;
				Z = FMath::Lerp(Line[Index - 1].Z, Line[Index].Z, T);
			}
		}
		return Z;
	}

	/**
	 * While alive, builds at a track's own heights (what the sim runs on) rather
	 * than the ground's, which under two tracks side by side is the lower one's.
	 */
	struct FAlongTrack
	{
		FAlongTrack(FMB& InBuilder, TConstArrayView<FVector> Line) : Builder(InBuilder), Previous(InBuilder.Drape)
		{
			Builder.Drape = [Copy = TArray<FVector>(Line)](double X, double Y) { return HeightAlong(Copy, X, Y); };
		}
		~FAlongTrack() { Builder.Drape = MoveTemp(Previous); }
		FMB& Builder;
		TFunction<double(double, double)> Previous;
	};

	void BuildTrackForm(const FInputs& Inputs, FMB& Detail)
	{
		constexpr double HalfGauge = 0.5 * 1.435;
		const FColor Slab = FMB::Colour(122, 120, 115);
		const FColor RailSteel = FMB::Colour(112, 106, 100);
		const FColor RailHead = FMB::Colour(196, 192, 186);
		const FColor Groove = FMB::Colour(30, 30, 32);
		const auto SlabAlong = [&](TConstArrayView<FVector> Line)
		{
			TArray<FVector2D> Flat;
			for (const FVector& Point : Line)
			{
				Flat.Add(FVector2D(Point));
			}
			const FAlongTrack Along(Detail, Line);
			{
				const FSurface Surface(Detail, EOzSurface::TrackSlab);
				Detail.Ribbon(Flat, 0.0, 2.9, RailTopZ - 0.002, Slab);
			}
			for (const double Side : { -1.0, 1.0 })
			{
				Detail.Ribbon(Flat, Side * (HalfGauge - 0.06), 0.045, RailTopZ - 0.0012, Groove);
				Detail.Ribbon(Flat, Side * HalfGauge, 0.06, RailTopZ + 0.0008, RailHead);
			}
			return Flat;
		};
		if (Inputs.Graph != nullptr)
		{
			for (int32 EdgeId = Inputs.FirstEdge; EdgeId < Inputs.EndEdge; ++EdgeId)
			{
				SlabAlong(Inputs.Graph->GetEdge(EdgeId).Centreline);
			}
		}
		// Crossovers are not in the graph, so their rails are drawn here.
		for (const TArray<FVector>& Line : Inputs.VisualTracks)
		{
			const TArray<FVector2D> Flat = SlabAlong(Line);
			const FAlongTrack Along(Detail, Line);
			for (const double Side : { -0.5 * 1.435, 0.5 * 1.435 })
			{
				TArray<FVector2D> LeftEdge, RightEdge;
				for (int32 Index = 1; Index < Flat.Num(); ++Index)
				{
					const FVector2D Normal = Rotate90((Flat[Index] - Flat[Index - 1]).GetSafeNormal());
					Detail.Beam(FVector(Flat[Index - 1] + Normal * Side, RailTopZ - 0.075), FVector(Flat[Index] + Normal * Side, RailTopZ - 0.075), 0.07, 0.15, RailSteel);
				}
			}
		}
	}

	/** A buffer stop at each dead end: a steel frame over the rails with a yellow beam and a red lamp. */
	void BuildBufferStops(const FInputs& Inputs, FMB& Solid, FMB& Detail)
	{
		const FRailGraph& Graph = *Inputs.Graph;
		for (const int32 Node : Inputs.BufferStops)
		{
			for (int32 EdgeId = Inputs.FirstEdge; EdgeId < Inputs.EndEdge; ++EdgeId)
			{
				const FRailEdge& Edge = Graph.GetEdge(EdgeId);
				if ((Edge.StartNode != Node && Edge.EndNode != Node) || Edge.Centreline.Num() < 2)
				{
					continue;
				}
				const bool bAtEnd = Edge.EndNode == Node;
				const FVector End = bAtEnd ? Edge.Centreline.Last() : Edge.Centreline[0];
				const FVector Before = bAtEnd ? Edge.Centreline[Edge.Centreline.Num() - 2] : Edge.Centreline[1];
				const FVector2D Out = FVector2D(End - Before).GetSafeNormal();
				const FVector2D Across = Rotate90(Out);
				const FVector2D Face = FVector2D(End) + Out * 1.0;
				const FVector Forward(Out, 0.0);

				Solid.Box(FVector(Face, RailTopZ + 0.75), Forward, FVector(0.3, 2.3, 0.45), Tactile);
				const FSurface Frame(Solid, EOzSurface::Metal);
				for (const double Side : { -0.72, 0.72 })
				{
					const FVector2D Rail = Face + Across * Side;
					Solid.Beam(FVector(Rail, RailTopZ), FVector(Rail, RailTopZ + 0.95), 0.18, 0.18, Steel);
					Solid.Beam(FVector(Rail, RailTopZ + 0.9), FVector(Rail + Out * 1.8, RailTopZ), 0.14, 0.14, Steel);
				}
				Detail.Box(FVector(Face, RailTopZ + 1.05), Forward, FVector(0.12, 0.25, 0.12), FMB::Colour(255, 40, 30, 0.9f));
				break;
			}
		}
	}
}

namespace
{
	/**
	 * The ground itself, from the heightmap: a grid of smoothly shaded quads,
	 * each in the surface its ground cover calls for (lawn, bush, sand, paving,
	 * water). Built at ground level on flat ground; the drape raises it.
	 */
	void BuildTerrain(const FOzHeightmap& Ground, const FBox2D& Bounds, FMB& Solid)
	{
		constexpr int32 Step = TerrainStep;
		const double Size = Ground.GetSpacing() * Step;
		const FVector2D Origin = Ground.GetOrigin();
		const int32 Columns = (Ground.GetWidth() - 1) / Step;
		const int32 Rows = (Ground.GetHeight() - 1) / Step;

		struct FLook { EOzSurface Surface; FColor Colour; };
		const FLook Looks[] =
		{
			{ EOzSurface::Grass, FMB::Colour(86, 110, 56) },   // Ground: yards and verges
			{ EOzSurface::Grass, FMB::Colour(78, 112, 52) },   // Grass
			{ EOzSurface::Sand, FMB::Colour(228, 210, 168) },  // Sand
			{ EOzSurface::Grass, FMB::Colour(56, 86, 46) },    // Wood
			{ EOzSurface::RoughConcrete, FMB::Colour(150, 148, 142) }, // Paved
			{ EOzSurface::Plain, FMB::Colour(30, 86, 116) },   // Water
		};

		TArray<FVector> Normals;
		Normals.SetNum((Columns + 1) * (Rows + 1));
		for (int32 Row = 0; Row <= Rows; ++Row)
		{
			for (int32 Column = 0; Column <= Columns; ++Column)
			{
				const double X = Origin.X + Column * Size;
				const double Y = Origin.Y + Row * Size;
				const double DX = (Ground.OnGrid(X + Size, Y, Step) - Ground.OnGrid(X - Size, Y, Step)) / (2.0 * Size);
				const double DY = (Ground.OnGrid(X, Y + Size, Step) - Ground.OnGrid(X, Y - Size, Step)) / (2.0 * Size);
				Normals[Row * (Columns + 1) + Column] = FVector(-DX, -DY, 1.0).GetSafeNormal();
			}
		}
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const double X0 = Origin.X + Column * Size;
				const double Y0 = Origin.Y + Row * Size;
				if (Bounds.bIsValid && !Bounds.IsInside(FVector2D(X0 + 0.5 * Size, Y0 + 0.5 * Size)))
				{
					continue;
				}
				const uint8 Cover = static_cast<uint8>(Ground.CoverAt(X0 + 0.5 * Size, Y0 + 0.5 * Size));
				const FLook& Look = Looks[FMath::Min<int32>(Cover, UE_ARRAY_COUNT(Looks) - 1)];
				const FSurface Scope(Solid, Look.Surface);
				const auto N = [&](int32 DC, int32 DR) { return Normals[(Row + DR) * (Columns + 1) + Column + DC]; };
				Solid.QuadSmooth(FVector(X0, Y0, GroundZ), FVector(X0 + Size, Y0, GroundZ), FVector(X0 + Size, Y0 + Size, GroundZ), FVector(X0, Y0 + Size, GroundZ),
					N(0, 0), N(1, 0), N(1, 1), N(0, 1), Look.Colour);
			}
		}

		// Out to the horizon, when nothing else fills the distance: a skirt from each edge
		// of the heightmap straight out, flat at that edge's own height (the drape holds the
		// edge height beyond the grid), land as lawn and sea as sea, so the coast runs on.
		if (!Bounds.bIsValid)
		{
			constexpr double Reach = 8000.0;
			const FVector2D Far = Origin + FVector2D(Columns, Rows) * Size;
			TArray<FVector2D> Edge;
			for (int32 Column = 0; Column <= Columns; ++Column) { Edge.Add(Origin + FVector2D(Column * Size, 0.0)); }
			for (int32 Row = 1; Row <= Rows; ++Row) { Edge.Add(FVector2D(Far.X, Origin.Y + Row * Size)); }
			for (int32 Column = Columns - 1; Column >= 0; --Column) { Edge.Add(FVector2D(Origin.X + Column * Size, Far.Y)); }
			for (int32 Row = Rows - 1; Row >= 1; --Row) { Edge.Add(FVector2D(Origin.X, Origin.Y + Row * Size)); }
			const auto Out = [&](const FVector2D& P)
			{
				const double DX = P.X <= Origin.X + 0.1 ? -Reach : (P.X >= Far.X - 0.1 ? Reach : 0.0);
				const double DY = P.Y <= Origin.Y + 0.1 ? -Reach : (P.Y >= Far.Y - 0.1 ? Reach : 0.0);
				return P + FVector2D(DX, DY);
			};
			for (int32 Index = 0; Index < Edge.Num(); ++Index)
			{
				const FVector2D& A = Edge[Index];
				const FVector2D& B = Edge[(Index + 1) % Edge.Num()];
				const bool bSea = Ground.CoverAt(0.5 * (A.X + B.X), 0.5 * (A.Y + B.Y)) == FOzHeightmap::ECover::Water;
				const FLook& Look = Looks[bSea ? static_cast<int32>(FOzHeightmap::ECover::Water) : static_cast<int32>(FOzHeightmap::ECover::Grass)];
				const FSurface Scope(Solid, Look.Surface);
				Solid.Quad(FVector(A, GroundZ), FVector(B, GroundZ), FVector(Out(B), GroundZ), FVector(Out(A), GroundZ), Look.Colour, FVector::UpVector);
			}
		}
	}
}

namespace
{
	/** Shrubs scattered through scrub and woodland, one every few metres, jittered so no grid shows. */
	void BuildUndergrowth(const FOzHeightmap& Ground, const FBox2D& Bounds, const TFunction<bool(const FString&, const FVector&, uint32)>& PlaceModel)
	{
		constexpr double Spacing = 7.0;
		const FVector2D Origin = Ground.GetOrigin();
		const FVector2D Far = Origin + FVector2D(Ground.GetWidth() - 1, Ground.GetHeight() - 1) * Ground.GetSpacing();
		for (double Y = Origin.Y; Y < Far.Y; Y += Spacing)
		{
			for (double X = Origin.X; X < Far.X; X += Spacing)
			{
				FRandomStream Random = StreamAt(FVector2D(X, Y));
				const FVector2D At(X + Random.FRandRange(-0.45, 0.45) * Spacing, Y + Random.FRandRange(-0.45, 0.45) * Spacing);
				if ((Bounds.bIsValid && !Bounds.IsInside(At)) || Ground.CoverAt(At.X, At.Y) != FOzHeightmap::ECover::Wood || Random.FRand() < 0.35)
				{
					continue;
				}
				PlaceModel(TEXT("shrub"), FVector(At, GroundZ + Ground.OnGrid(At.X, At.Y, TerrainStep)), static_cast<uint32>(Random.GetInitialSeed()));
			}
		}
	}
}

void Build(const FInputs& Inputs, FOzMeshBuilder& Solid, FOzMeshBuilder& Detail)
{
	// On real ground, everything is built as if on flat ground and draped onto it.
	const bool bTerrain = Inputs.Ground != nullptr && Inputs.Ground->IsValid();
	TFunction<double(double, double)> OnGround, OnRoad;
	if (bTerrain)
	{
		const FOzHeightmap* Ground = Inputs.Ground;
		OnGround = [Ground](double X, double Y) { return Ground->OnGrid(X, Y, TerrainStep); };
		OnRoad = [Ground](double X, double Y)
		{
			return Ground->OnGrid(X, Y, TerrainStep) + OverlayLift * FMath::SmoothStep(OverlayLiftFrom, OverlayLiftTo, Ground->LineDistanceAt(X, Y));
		};
		Solid.Drape = Detail.Drape = OnGround;
	}

	const TArray<FDeck> Decks = MergeDecks(Inputs.Platforms);

	// The station's shelter outline in scenery.json runs past the deck at the end with the ramp.
	TArray<TArray<FVector2D>> PlatformShelters;
	for (const TSharedPtr<FJsonObject>& Shelter : ReadObjects(Inputs.Scenery, TEXT("shelters")))
	{
		if (Shelter->GetStringField(TEXT("on")) == TEXT("platform"))
		{
			PlatformShelters.Add(ReadLine(Shelter, TEXT("outline")));
		}
	}
	for (const FDeck& Deck : Decks)
	{
		double RampEnd = 1.0;
		double RampLength = 5.5;
		for (const TArray<FVector2D>& Outline : PlatformShelters)
		{
			if (Outline.IsEmpty() || !Deck.Contains(Outline[0], 8.0))
			{
				continue;
			}
			double MinS = 0.0, MaxS = 0.0;
			for (const FVector2D& Point : Outline)
			{
				const double S = (Point - Deck.Centre).Dot(Deck.Along);
				MinS = FMath::Min(MinS, S);
				MaxS = FMath::Max(MaxS, S);
			}
			const double PastEnd = MaxS - 0.5 * Deck.Length;
			const double PastStart = -0.5 * Deck.Length - MinS;
			RampEnd = PastEnd >= PastStart ? 1.0 : -1.0;
			RampLength = FMath::Clamp(FMath::Max(PastEnd, PastStart), 4.0, 8.0);
		}
		const FStand SolidStand(Solid, Deck.BaseZ);
		const FStand DetailStand(Detail, Deck.BaseZ);
		BuildStation(Deck, RampEnd, RampLength, Solid, Detail);
	}

	BuildTrackForm(Inputs, Detail);
	if (Inputs.Graph != nullptr && Inputs.FirstEdge != INDEX_NONE)
	{
		BuildOverhead(Inputs, Decks, Solid, Detail);
		BuildBufferStops(Inputs, Solid, Detail);
	}

	const TSharedPtr<FJsonObject>& Root = Inputs.Scenery;
	if (!Root.IsValid())
	{
		return;
	}
	if (bTerrain && !Inputs.bCorridorOnly)
	{
		BuildTerrain(*Inputs.Ground, Inputs.TerrainBounds, Solid);
	}
	if (!Inputs.bCorridorOnly)
	{
		if (!bTerrain)
		{
			BuildAreas(Root, Detail); // the terrain carries the ground cover itself
		}
		if (bTerrain)
		{
			Solid.Drape = Detail.Drape = OnRoad;
		}
		BuildRoads(Root, Solid, Detail);
		if (bTerrain)
		{
			Solid.Drape = Detail.Drape = OnGround;
		}
		// Streets, for finding the walls that face one (shopfronts, awnings).
		TArray<FRoadLine> Streets;
		for (const TSharedPtr<FJsonObject>& Road : ReadObjects(Root, TEXT("roads")))
		{
			FRoadLine& Street = Streets.AddDefaulted_GetRef();
			Street.Line = ReadLine(Road, TEXT("points"));
			Street.Width = Road->GetNumberField(TEXT("width"));
			for (const FVector2D& Point : Street.Line)
			{
				Street.Bounds += Point;
			}
		}
		BuildBuildings(Root, Streets, Solid);
		BuildShelters(Root, Solid);
		BuildBarriers(Root, Solid);
	}

	for (const TSharedPtr<FJsonValue>& Value : Inputs.bCorridorOnly ? TArray<TSharedPtr<FJsonValue>>() : Root->GetArrayField(TEXT("trees")))
	{
		const TArray<TSharedPtr<FJsonValue>>& Tree = Value->AsArray();
		if (Tree.Num() >= 3)
		{
			const FVector2D At(Tree[0]->AsNumber(), Tree[1]->AsNumber());
			const FString Kind = Tree[2]->AsString();
			const FStand Stand(Detail, At);
			const uint32 Seed = static_cast<uint32>(StreamAt(At).GetInitialSeed());
			if (!Inputs.PlaceModel || !Inputs.PlaceModel(Kind, FVector(At, GroundZ + Stand.GetHeight()), Seed))
			{
				BuildTree(Kind, FVector(At, GroundZ), Detail);
			}
		}
	}

	// Shrubs through the bush (scrub and woodland ground cover), where there are models for them.
	if (bTerrain && Inputs.PlaceModel && !Inputs.bCorridorOnly)
	{
		BuildUndergrowth(*Inputs.Ground, Inputs.TerrainBounds, Inputs.PlaceModel);
	}

	for (const TSharedPtr<FJsonObject>& Item : ReadObjects(Root, TEXT("furniture")))
	{
		const TArray<TSharedPtr<FJsonValue>>* XY = nullptr;
		if (!Item->TryGetArrayField(TEXT("position"), XY) || XY->Num() < 2)
		{
			continue;
		}
		const FVector2D Point((*XY)[0]->AsNumber(), (*XY)[1]->AsNumber());
		const FString On = Item->GetStringField(TEXT("on"));
		if (Inputs.bCorridorOnly && On != TEXT("platform"))
		{
			continue;
		}
		const double Z = On == TEXT("platform") ? PlatformZ : (On == TEXT("sidewalk") ? KerbZ : GroundZ);

		// On a platform things line up with it; elsewhere, any way round.
		FVector2D Facing(1.0, 0.0);
		const FDeck* Deck = Decks.FindByPredicate([&](const FDeck& D) { return D.Contains(Point, 1.0); });
		if (Deck != nullptr)
		{
			Facing = Deck->Along;
		}
		else
		{
			const double Angle = StreamAt(Point).FRandRange(0.0, UE_TWO_PI);
			Facing = FVector2D(FMath::Cos(Angle), FMath::Sin(Angle));
		}
		const double StandZ = Deck != nullptr ? Deck->BaseZ : (Solid.Drape ? Solid.Drape(Point.X, Point.Y) : 0.0);
		const FStand SolidStand(Solid, StandZ);
		const FStand DetailStand(Detail, StandZ);
		BuildFurniture(Item->GetStringField(TEXT("kind")), FVector(Point, Z), Facing, Solid, Detail);
	}
}
}
