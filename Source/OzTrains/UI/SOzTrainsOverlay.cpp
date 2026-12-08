#include "UI/SOzTrainsOverlay.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/DateTime.h"
#include "OzTrainsHUD.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

namespace OzHud
{
	// The splash screen's palette.
	const FLinearColor Ink = FLinearColor::FromSRGBColor(FColor(0x0C, 0x09, 0x13));
	const FLinearColor Cream = FLinearColor::FromSRGBColor(FColor(0xF4, 0xE7, 0xDA));
	const FLinearColor Gold = FLinearColor::FromSRGBColor(FColor(0xFF, 0xB3, 0x47));

	// Status colours.
	const FLinearColor Green = FLinearColor::FromSRGBColor(FColor(0x6C, 0xD9, 0x8A));
	const FLinearColor Amber = FLinearColor::FromSRGBColor(FColor(0xFF, 0xB3, 0x47));
	const FLinearColor Red = FLinearColor::FromSRGBColor(FColor(0xFF, 0x5A, 0x4A));
	const FLinearColor BrakeBlue = FLinearColor::FromSRGBColor(FColor(0x6F, 0xB4, 0xFF));

	FLinearColor Alpha(const FLinearColor& Colour, float A)
	{
		return FLinearColor(Colour.R, Colour.G, Colour.B, Colour.A * A);
	}

	FSlateFontInfo Font(const char* Typeface, int32 Size, int32 LetterSpacing = 0)
	{
		FSlateFontInfo Info = FCoreStyle::GetDefaultFontStyle(Typeface, Size);
		Info.LetterSpacing = LetterSpacing;
		return Info;
	}

	/** Small letter-spaced captions over each part of the display. */
	FSlateFontInfo Caption() { return Font("Bold", 9, 220); }

	/** The driver's display: size, and gap from the bottom of the screen. */
	constexpr float PanelWidth = 1000.0f;
	constexpr float PanelHeight = 200.0f;
	constexpr float ScreenMargin = 24.0f;
}

using namespace OzHud;

struct SOzTrainsOverlay::FPainter
{
	const FGeometry& Geometry;
	FSlateWindowElementList& Out;
	int32 Back;
	int32 Mid;
	int32 Front;

	void Box(const FVector2f& Position, const FVector2f& Size, const FSlateBrush* Brush, const FLinearColor& Tint, bool bOnTop = false) const
	{
		FSlateDrawElement::MakeBox(Out, bOnTop ? Mid : Back, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Position)), Brush,
			ESlateDrawEffect::None, Tint);
	}

	static FVector2f Measure(const FString& Text, const FSlateFontInfo& Font)
	{
		return FVector2f(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font));
	}

	/** Text with its top at Position.Y; AlignX 0 puts its left at Position.X, 0.5 its middle, 1 its right. Returns its size. */
	FVector2f Text(FVector2f Position, const FString& Text, const FSlateFontInfo& Font, const FLinearColor& Colour, float AlignX = 0.0f) const
	{
		const FVector2f Size = Measure(Text, Font);
		Position.X -= Size.X * AlignX;
		FSlateDrawElement::MakeText(Out, Front, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Position)), Text, Font,
			ESlateDrawEffect::None, Colour);
		return Size;
	}

	void Lines(TArray<FVector2f> Points, const FLinearColor& Colour, float Thickness) const
	{
		FSlateDrawElement::MakeLines(Out, Mid, Geometry.ToPaintGeometry(), MoveTemp(Points), ESlateDrawEffect::None, Colour, true, Thickness);
	}

	/** An arc round Centre, angles in degrees clockwise from the right (screen y points down). */
	void Arc(const FVector2f& Centre, float Radius, float FromDegrees, float ToDegrees, const FLinearColor& Colour, float Thickness) const
	{
		const int32 Segments = FMath::Max(2, FMath::CeilToInt32(FMath::Abs(ToDegrees - FromDegrees) / 3.0f));
		TArray<FVector2f> Points;
		Points.Reserve(Segments + 1);
		for (int32 Index = 0; Index <= Segments; ++Index)
		{
			const float Angle = FMath::DegreesToRadians(FMath::Lerp(FromDegrees, ToDegrees, static_cast<float>(Index) / Segments));
			Points.Add(Centre + Radius * FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)));
		}
		Lines(MoveTemp(Points), Colour, Thickness);
	}
};

void SOzTrainsOverlay::Construct(const FArguments& InArgs)
{
	HUD = InArgs._HUD;
	SetVisibility(EVisibility::HitTestInvisible);

	PanelBrush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 16.0f);
	PillBrush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 6.0f);
	// No radius: rounds to half its height, so any square drawn with it is a circle. (A fixed radius
	// larger than half the box draws nothing.)
	CircleBrush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White);
}

FVector2D SOzTrainsOverlay::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	return FVector2D(1920.0, 1080.0);
}

int32 SOzTrainsOverlay::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const AOzTrainsHUD* Owner = HUD.Get();
	if (Owner == nullptr)
	{
		return LayerId;
	}
	const FOzTrainsHUDData& Data = Owner->GetData();
	const FVector2f Screen = FVector2f(AllottedGeometry.GetLocalSize());
	FPainter P{ AllottedGeometry, OutDrawElements, LayerId, LayerId + 1, LayerId + 2 };

	if (!Data.bHasTrain)
	{
		P.Text(FVector2f(0.5f * Screen.X, 0.5f * Screen.Y), TEXT("Waiting for a train..."), Font("Regular", 14), Alpha(Cream, 0.8f), 0.5f);
		return LayerId + 3;
	}

	if (Data.bSeated)
	{
		PaintDriverDisplay(P, Data, Screen);
	}
	else
	{
		PaintPrompts(P, Data, Screen);
	}
	PaintKeyGuide(P, Data, Screen);
	PaintEmergency(P, Data, Screen);

	// The ODbL asks for this wherever the map data is shown.
	P.Text(Screen - FVector2f(ScreenMargin, ScreenMargin + 14.0f), TEXT("Map data © OpenStreetMap contributors · Elevation © State of Queensland (CC BY 4.0)"), Font("Regular", 8),
		Alpha(Cream, 0.45f), 1.0f);

	if (Data.bSeatNudged)
	{
		P.Text(FVector2f(ScreenMargin, ScreenMargin), FString::Printf(TEXT("Driver's eye  X %.2f  Y %.2f  Z %.2f m      Arrows, PgUp/PgDn move  ·  Home resets"),
			Data.DriverEyeMetres.X, Data.DriverEyeMetres.Y, Data.DriverEyeMetres.Z), Font("Regular", 10), Alpha(Cream, 0.7f));
	}
	return LayerId + 3;
}

void SOzTrainsOverlay::PaintDriverDisplay(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Screen) const
{
	const FVector2f Origin(FMath::RoundToFloat(0.5f * (Screen.X - PanelWidth)), Screen.Y - PanelHeight - ScreenMargin);

	P.Box(Origin, FVector2f(PanelWidth, PanelHeight), PanelBrush.Get(), Alpha(Ink, 0.84f));
	P.Box(Origin + FVector2f(24.0f, 0.0f), FVector2f(56.0f, 3.0f), PillBrush.Get(), Gold, true);

	// Sections, left to right: speed, controller, status, points, next stop.
	const float Columns[] = { 0.0f, 250.0f, 420.0f, 640.0f, 800.0f, PanelWidth };
	for (int32 Index = 1; Index < 5; ++Index)
	{
		const float X = Origin.X + Columns[Index];
		P.Lines({ FVector2f(X, Origin.Y + 22.0f), FVector2f(X, Origin.Y + PanelHeight - 22.0f) }, Alpha(Cream, 0.08f), 1.0f);
	}

	PaintSpeedDial(P, Data, Origin + FVector2f(125.0f, 104.0f));
	PaintController(P, Data, Origin + FVector2f(Columns[1] + 26.0f, 22.0f));
	PaintStatus(P, Data, Origin + FVector2f(Columns[2] + 26.0f, 22.0f));
	PaintPoints(P, Data, Origin + FVector2f(Columns[3] + 26.0f, 22.0f));
	PaintNextStop(P, Data, Origin + FVector2f(Columns[4] + 26.0f, 22.0f), Columns[5] - Columns[4] - 52.0f);

	// The time, top right.
	const FDateTime Now = FDateTime::Now();
	P.Text(Origin + FVector2f(PanelWidth - 22.0f, 14.0f), FString::Printf(TEXT("%02d:%02d"), Now.GetHour(), Now.GetMinute()),
		Font("Bold", 10, 120), Alpha(Cream, 0.45f), 1.0f);
}

void SOzTrainsOverlay::PaintSpeedDial(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Centre) const
{
	// A 270 degree dial with the gap at the bottom, 0 at bottom left.
	constexpr float Radius = 80.0f;
	constexpr float Start = 135.0f;
	constexpr float Sweep = 270.0f;
	const float ScaleMax = 10.0f * (FMath::CeilToFloat(Data.MaxSpeedKmh / 10.0f) + 1.0f);
	const auto AngleOf = [&](float Kmh) { return Start + Sweep * FMath::Clamp(Kmh / ScaleMax, 0.0f, 1.0f); };
	const auto PointAt = [&](float Kmh, float R)
	{
		const float Angle = FMath::DegreesToRadians(AngleOf(Kmh));
		return Centre + R * FVector2f(FMath::Cos(Angle), FMath::Sin(Angle));
	};

	P.Arc(Centre, Radius, Start, Start + Sweep, Alpha(Cream, 0.1f), 7.0f);
	P.Arc(Centre, Radius, AngleOf(Data.MaxSpeedKmh), Start + Sweep, Alpha(Red, 0.45f), 7.0f);

	// Over the line speed (or the tram's top speed where the line's is not known): amber, then red.
	const float Limit = Data.SpeedLimitKmh > 0.0f ? Data.SpeedLimitKmh : Data.MaxSpeedKmh;
	const bool bOverspeed = Data.SpeedKmh > Limit + 5.0f;
	const bool bOverLimit = Data.SpeedKmh > Limit + 1.0f;
	if (Data.SpeedKmh > 0.2f)
	{
		P.Arc(Centre, Radius, Start, AngleOf(Data.SpeedKmh), bOverspeed ? Red : (bOverLimit ? Amber : Cream), 7.0f);
	}

	// The line speed: a gold mark on the dial.
	if (Data.SpeedLimitKmh > 0.0f)
	{
		P.Lines({ PointAt(Data.SpeedLimitKmh, Radius + 7.0f), PointAt(Data.SpeedLimitKmh, Radius - 7.0f) }, Gold, 3.0f);
	}

	// Ticks every 5 km/h, numbers every 10 (every 20 on a long scale).
	const FSlateFontInfo TickFont = Font("Bold", 8);
	const float NumberEvery = ScaleMax > 100.0f ? 20.0f : 10.0f;
	for (float Kmh = 0.0f; Kmh <= ScaleMax + 0.1f; Kmh += 5.0f)
	{
		const bool bMajor = FMath::IsNearlyZero(FMath::Fmod(Kmh, 10.0f));
		P.Lines({ PointAt(Kmh, Radius - 9.0f), PointAt(Kmh, Radius - (bMajor ? 17.0f : 13.0f)) }, Alpha(Cream, bMajor ? 0.55f : 0.25f), bMajor ? 1.5f : 1.0f);
		if (FMath::IsNearlyZero(FMath::Fmod(Kmh, NumberEvery)))
		{
			const FVector2f At = PointAt(Kmh, Radius - 29.0f);
			P.Text(At - FVector2f(0.0f, 6.0f), FString::FromInt(FMath::RoundToInt32(Kmh)), TickFont, Alpha(Cream, 0.45f), 0.5f);
		}
	}

	// The needle tip: a dot riding the arc.
	P.Box(PointAt(Data.SpeedKmh, Radius) - FVector2f(6.0f, 6.0f), FVector2f(12.0f, 12.0f), CircleBrush.Get(), bOverspeed ? Red : Gold, true);

	P.Text(Centre - FVector2f(0.0f, 34.0f), FString::FromInt(FMath::FloorToInt32(Data.SpeedKmh + 0.05f)), Font("BoldCondensed", 40),
		bOverspeed ? Red : (bOverLimit ? Amber : Cream), 0.5f);

	// The line speed as a road-style sign beside the dial: red ring, white face.
	if (Data.SpeedLimitKmh > 0.0f)
	{
		const FVector2f Sign = Centre + FVector2f(104.0f, -78.0f);
		P.Box(Sign - FVector2f(19.0f, 19.0f), FVector2f(38.0f, 38.0f), CircleBrush.Get(), Red, true);
		P.Box(Sign - FVector2f(15.0f, 15.0f), FVector2f(30.0f, 30.0f), CircleBrush.Get(), FLinearColor::White, true);
		const FString Number = FString::FromInt(FMath::RoundToInt32(Data.SpeedLimitKmh));
		const FSlateFontInfo SignFont = Font("BoldCondensed", 13);
		P.Text(Sign - FVector2f(0.0f, 0.5f * FPainter::Measure(Number, SignFont).Y), Number, SignFont, Ink, 0.5f);
	}
	P.Text(Centre + FVector2f(0.0f, 20.0f), TEXT("KM/H"), Font("Bold", 9, 200), Alpha(Cream, 0.5f), 0.5f);

	const float Accel = FMath::Abs(Data.AccelerationMps2) < 0.05f ? 0.0f : Data.AccelerationMps2;
	P.Text(Centre + FVector2f(0.0f, 56.0f), FString::Printf(TEXT("%+.1f m/s²"), Accel), Font("Regular", 10),
		Alpha(Cream, Accel == 0.0f ? 0.3f : 0.65f), 0.5f);
}

void SOzTrainsOverlay::PaintController(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Origin) const
{
	P.Text(Origin, TEXT("CONTROLLER"), Caption(), Alpha(Cream, 0.45f));

	// A bar with coast in the middle: power fills up, brake fills down.
	const FVector2f BarTop = Origin + FVector2f(2.0f, 28.0f);
	constexpr float BarWidth = 16.0f;
	constexpr float Half = 62.0f;
	const float MidY = BarTop.Y + Half;
	P.Box(BarTop, FVector2f(BarWidth, 2.0f * Half), PillBrush.Get(), Alpha(Cream, 0.08f));
	if (Data.bEmergency)
	{
		P.Box(FVector2f(BarTop.X, MidY), FVector2f(BarWidth, Half), PillBrush.Get(), Red, true);
	}
	else if (Data.Power > 0.0f)
	{
		const float Height = Half * Data.Power;
		P.Box(FVector2f(BarTop.X, MidY - Height), FVector2f(BarWidth, Height), PillBrush.Get(), Gold, true);
	}
	else if (Data.Brake > 0.0f)
	{
		P.Box(FVector2f(BarTop.X, MidY), FVector2f(BarWidth, Half * Data.Brake), PillBrush.Get(), BrakeBlue, true);
	}
	P.Lines({ FVector2f(BarTop.X - 4.0f, MidY), FVector2f(BarTop.X + BarWidth + 4.0f, MidY) }, Alpha(Cream, 0.35f), 1.0f);

	// Where this player's lever is, which can differ from what is applied (doors open, for one).
	const float LeverY = MidY - Half * FMath::Clamp(Data.Lever, -1.0f, 1.0f);
	P.Lines({ FVector2f(BarTop.X + BarWidth + 3.0f, LeverY), FVector2f(BarTop.X + BarWidth + 12.0f, LeverY - 5.0f),
		FVector2f(BarTop.X + BarWidth + 12.0f, LeverY + 5.0f), FVector2f(BarTop.X + BarWidth + 3.0f, LeverY) }, Cream, 1.5f);

	const FSlateFontInfo EndFont = Font("Bold", 8, 150);
	P.Text(BarTop - FVector2f(-0.5f * BarWidth, 14.0f), TEXT("P"), EndFont, Alpha(Cream, 0.4f), 0.5f);
	P.Text(BarTop + FVector2f(0.5f * BarWidth, 2.0f * Half + 3.0f), TEXT("B"), EndFont, Alpha(Cream, 0.4f), 0.5f);

	// The applied effort, in words.
	FString Word;
	FString Amount;
	FLinearColor Colour = Cream;
	if (Data.bEmergency)
	{
		Word = TEXT("EMERGENCY");
		Colour = Red;
	}
	else if (Data.Power > 0.0f)
	{
		Word = TEXT("POWER");
		Amount = FString::Printf(TEXT("%d%%"), FMath::RoundToInt32(Data.Power * 100.0f));
		Colour = Gold;
	}
	else if (Data.Brake > 0.0f)
	{
		Word = TEXT("BRAKE");
		Amount = FString::Printf(TEXT("%d%%"), FMath::RoundToInt32(Data.Brake * 100.0f));
		Colour = BrakeBlue;
	}
	else
	{
		Word = TEXT("COAST");
	}
	const FVector2f TextAt = Origin + FVector2f(46.0f, 50.0f);
	P.Text(TextAt, Word, Font("BoldCondensed", 20), Colour);
	if (!Amount.IsEmpty())
	{
		P.Text(TextAt + FVector2f(0.0f, 30.0f), Amount, Font("BoldCondensed", 26), Cream);
	}
	if (Data.bDriving && Data.Lever > 0.02f && Data.Power <= 0.0f && !Data.bEmergency)
	{
		P.Text(TextAt + FVector2f(0.0f, 76.0f), FString::Printf(TEXT("LEVER %d%%"), FMath::RoundToInt32(Data.Lever * 100.0f)),
			Font("Bold", 8, 150), Alpha(Cream, 0.45f));
	}
}

namespace
{
	FString DoorWord(bool bWanted, float Open)
	{
		if (Open >= 1.0f)
		{
			return TEXT("OPEN");
		}
		if (Open > 0.0f)
		{
			return bWanted ? TEXT("OPENING") : TEXT("CLOSING");
		}
		return bWanted ? TEXT("RELEASED") : TEXT("CLOSED");
	}
}

void SOzTrainsOverlay::PaintStatus(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Origin) const
{
	const FSlateFontInfo PillFont = Font("Bold", 10, 100);
	const FSlateFontInfo StateFont = Font("Bold", 10, 80);

	// Reverser: F, N, R with the selected one lit.
	P.Text(Origin, TEXT("REVERSER"), Caption(), Alpha(Cream, 0.45f));
	const TCHAR* Positions[] = { TEXT("F"), TEXT("N"), TEXT("R") };
	const int8 Values[] = { 1, 0, -1 };
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const FVector2f At = Origin + FVector2f(Index * 42.0f, 18.0f);
		const bool bSelected = Data.Reverser == Values[Index];
		P.Box(At, FVector2f(36.0f, 24.0f), PillBrush.Get(), bSelected ? Cream : Alpha(Cream, 0.08f));
		P.Text(At + FVector2f(18.0f, 4.0f), Positions[Index], PillFont, bSelected ? Ink : Alpha(Cream, 0.5f), 0.5f);
	}

	// Doors, each side: a coloured dot and its state.
	P.Text(Origin + FVector2f(0.0f, 56.0f), TEXT("DOORS"), Caption(), Alpha(Cream, 0.45f));
	const struct { const TCHAR* Side; bool bWanted; float Open; } Sides[] =
	{
		{ TEXT("L"), Data.bDoorsWantedLeft, Data.DoorsLeft },
		{ TEXT("R"), Data.bDoorsWantedRight, Data.DoorsRight },
	};
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FVector2f At = Origin + FVector2f(Index * 98.0f, 76.0f);
		const bool bClosed = !Sides[Index].bWanted && Sides[Index].Open <= 0.0f;
		const FLinearColor Colour = bClosed ? Green : Amber;
		P.Box(At + FVector2f(0.0f, 4.0f), FVector2f(10.0f, 10.0f), CircleBrush.Get(), Colour);
		P.Text(At + FVector2f(16.0f, 0.0f), Sides[Index].Side, PillFont, Alpha(Cream, 0.6f));
		P.Text(At + FVector2f(30.0f, 0.0f), DoorWord(Sides[Index].bWanted, Sides[Index].Open), StateFont, Colour);
	}

	// Traction: whether power would be taken, and if not, why not.
	P.Text(Origin + FVector2f(0.0f, 112.0f), TEXT("TRACTION"), Caption(), Alpha(Cream, 0.45f));
	const bool bDoorsOpen = Data.bDoorsWantedLeft || Data.bDoorsWantedRight || Data.DoorsLeft > 0.0f || Data.DoorsRight > 0.0f;
	FString Word = TEXT("READY");
	FLinearColor Colour = Green;
	if (Data.bEmergency)
	{
		Word = TEXT("EMERGENCY BRAKE");
		Colour = Red;
	}
	else if (bDoorsOpen)
	{
		Word = TEXT("CUT: DOORS OPEN");
		Colour = Amber;
	}
	else if (Data.Reverser == 0)
	{
		Word = TEXT("NO DIRECTION SET");
		Colour = Amber;
	}
	const FVector2f At = Origin + FVector2f(0.0f, 132.0f);
	P.Box(At + FVector2f(0.0f, 4.0f), FVector2f(10.0f, 10.0f), CircleBrush.Get(), Colour);
	P.Text(At + FVector2f(16.0f, 0.0f), Word, StateFont, Colour);
}

void SOzTrainsOverlay::PaintPoints(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Origin) const
{
	P.Text(Origin, TEXT("POINTS"), Caption(), Alpha(Cream, 0.45f));
	if (!Data.bHasPoints)
	{
		P.Text(Origin + FVector2f(0.0f, 22.0f), TEXT("None ahead"), Font("Bold", 13), Alpha(Cream, 0.5f));
		P.Text(Origin + FVector2f(0.0f, 44.0f), TEXT("within 400 m"), Font("Regular", 10), Alpha(Cream, 0.4f));
		return;
	}

	// A Y of track: the way set drawn bright, the other faint.
	const FLinearColor Set = Data.bPointsLocked ? Amber : Cream;
	const FVector2f Toe = Origin + FVector2f(14.0f, 66.0f);
	const FVector2f Heel = Toe - FVector2f(0.0f, 14.0f);
	const float Side = -static_cast<float>(Data.PointsReverseSide); // Screen x grows to the right; left is negative.
	const TArray<FVector2f> Straight = { Toe, Heel, Heel - FVector2f(0.0f, 30.0f) };
	const TArray<FVector2f> Diverging = { Toe, Heel, Heel + FVector2f(Side * 16.0f, -26.0f) };
	P.Lines(Data.bPointsReversed ? Straight : Diverging, Alpha(Cream, 0.2f), 3.0f);
	P.Lines(Data.bPointsReversed ? Diverging : Straight, Set, 3.0f);
	const FVector2f Tip = Data.bPointsReversed ? Diverging.Last() : Straight.Last();
	const FVector2f Back = (Data.bPointsReversed ? (Diverging.Last() - Heel) : (Straight.Last() - Heel)).GetSafeNormal();
	const FVector2f Across(-Back.Y, Back.X);
	P.Lines({ Tip - Back * 8.0f + Across * 5.0f, Tip, Tip - Back * 8.0f - Across * 5.0f }, Set, 3.0f);

	const FString Way = !Data.bPointsReversed ? TEXT("STRAIGHT") : (Data.PointsReverseSide > 0 ? TEXT("LEFT") : TEXT("RIGHT"));
	const FVector2f Text = Origin + FVector2f(42.0f, 20.0f);
	P.Text(Text, Way, Font("Bold", 13), Set);
	P.Text(Text + FVector2f(0.0f, 22.0f), Data.bPointsLocked ? TEXT("UNDER TRAM") : FString::Printf(TEXT("%d m"), FMath::RoundToInt32(Data.PointsMetres)),
		Font("BoldCondensed", Data.bPointsLocked ? 14 : 22), Data.bPointsLocked ? Amber : Cream);
	if (Data.bDriving && !Data.bPointsLocked)
	{
		P.Text(Origin + FVector2f(0.0f, 112.0f), TEXT("T TO CHANGE"), Font("Bold", 8, 150), Alpha(Cream, 0.4f));
	}
	else if (Data.bPointsLocked)
	{
		P.Text(Origin + FVector2f(0.0f, 112.0f), TEXT("LOCKED"), Font("Bold", 8, 150), Amber);
	}
}

void SOzTrainsOverlay::PaintNextStop(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Origin, float Width) const
{
	P.Text(Origin, TEXT("NEXT STOP"), Caption(), Alpha(Cream, 0.45f));
	if (!Data.bHasNextStop)
	{
		P.Text(Origin + FVector2f(0.0f, 22.0f), TEXT("None ahead"), Font("Bold", 15), Alpha(Cream, 0.5f));
		P.Text(Origin + FVector2f(0.0f, 46.0f), TEXT("No platform on this line\nwithin 3 km."), Font("Regular", 10), Alpha(Cream, 0.4f));
		return;
	}

	P.Text(Origin + FVector2f(0.0f, 18.0f), Data.NextStation, Font("Bold", 15), Cream);
	if (!Data.NextPlatform.IsEmpty())
	{
		P.Text(Origin + FVector2f(0.0f, 42.0f), FString::Printf(TEXT("Platform %s"), *Data.NextPlatform), Font("Regular", 10), Alpha(Cream, 0.6f));
	}

	// How far: whole metres close in, kilometres further out.
	const float Metres = Data.NextStopMetres;
	const bool bStopped = Data.SpeedKmh < 0.5f;
	const bool bAligned = FMath::Abs(Metres) <= 1.5f;
	FString Distance;
	FLinearColor Colour = Cream;
	if (bAligned)
	{
		Distance = bStopped ? TEXT("AT PLATFORM") : TEXT("STOP HERE");
		Colour = Green;
	}
	else if (Metres < 0.0f)
	{
		Distance = FString::Printf(TEXT("OVERRUN %d m"), FMath::RoundToInt32(-Metres));
		Colour = Amber;
	}
	else if (Metres >= 1000.0f)
	{
		Distance = FString::Printf(TEXT("%.1f km"), Metres / 1000.0f);
	}
	else
	{
		Distance = FString::Printf(TEXT("%d m"), FMath::RoundToInt32(Metres));
	}
	P.Text(Origin + FVector2f(0.0f, 64.0f), Distance, Font("BoldCondensed", bAligned || Metres < 0.0f ? 20 : 26), Colour);

	// Within 40 m, a gauge for lining the train's middle up with the platform's.
	constexpr float Range = 40.0f;
	if (FMath::Abs(Metres) <= Range)
	{
		const FVector2f Bar = Origin + FVector2f(0.0f, 118.0f);
		P.Box(Bar, FVector2f(Width, 6.0f), PillBrush.Get(), Alpha(Cream, 0.1f));
		const float Mid = Bar.X + 0.5f * Width;
		P.Box(FVector2f(Mid - 12.0f, Bar.Y), FVector2f(24.0f, 6.0f), PillBrush.Get(), Alpha(Green, 0.45f), true);
		P.Lines({ FVector2f(Mid, Bar.Y - 6.0f), FVector2f(Mid, Bar.Y + 12.0f) }, Alpha(Cream, 0.6f), 1.5f);
		// The marker is the stop; it slides towards the middle as the train closes on it.
		const float X = Mid + 0.5f * Width * FMath::Clamp(Metres / Range, -1.0f, 1.0f);
		P.Box(FVector2f(X - 7.0f, Bar.Y - 4.0f), FVector2f(14.0f, 14.0f), CircleBrush.Get(), bAligned ? Green : (Metres < 0.0f ? Amber : Cream), true);
		P.Text(Bar + FVector2f(0.0f, 18.0f), TEXT("TRAIN"), Font("Bold", 7, 150), Alpha(Cream, 0.35f));
		P.Text(Bar + FVector2f(Width, 18.0f), TEXT("STOP AHEAD"), Font("Bold", 7, 150), Alpha(Cream, 0.35f), 1.0f);
	}
}

float SOzTrainsOverlay::PaintKey(FPainter& P, const FVector2f& TopLeft, const FString& Key) const
{
	const FSlateFontInfo KeyFont = Font("Bold", 10);
	const FVector2f TextSize = FPainter::Measure(Key, KeyFont);
	const float Width = FMath::Max(26.0f, TextSize.X + 16.0f);
	P.Box(TopLeft, FVector2f(Width, 26.0f), PillBrush.Get(), Alpha(Cream, 0.14f));
	P.Box(TopLeft + FVector2f(0.0f, 24.0f), FVector2f(Width, 2.0f), PillBrush.Get(), Alpha(Cream, 0.25f), true);
	P.Text(TopLeft + FVector2f(0.5f * Width, 0.5f * (26.0f - TextSize.Y)), Key, KeyFont, Cream, 0.5f);
	return Width;
}

void SOzTrainsOverlay::PaintKeyGuide(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Screen) const
{
	struct FEntry
	{
		TArray<FString> Keys;
		FString Label;
	};
	TArray<FEntry> Entries;
	if (!Data.bShowKeys)
	{
		Entries.Add({ { TEXT("H") }, TEXT("Show keys") });
	}
	else if (Data.bDriving)
	{
		Entries.Add({ { TEXT("W"), TEXT("S") }, TEXT("Power / brake") });
		Entries.Add({ { TEXT("X") }, TEXT("Coast") });
		Entries.Add({ { TEXT("R"), TEXT("V") }, TEXT("Reverser forward / back") });
		Entries.Add({ { TEXT("Q"), TEXT("P") }, TEXT("Doors left / right") });
		Entries.Add({ { TEXT("T") }, TEXT("Points ahead") });
		Entries.Add({ { TEXT("E") }, TEXT("Emergency brake") });
		Entries.Add({ { TEXT("F") }, TEXT("Stand up") });
		Entries.Add({ { TEXT("H") }, TEXT("Hide keys") });
	}
	else if (Data.bSeated)
	{
		Entries.Add({ { TEXT("F") }, TEXT("Stand up") });
		Entries.Add({ { TEXT("H") }, TEXT("Hide keys") });
	}
	else
	{
		Entries.Add({ { TEXT("W"), TEXT("A"), TEXT("S"), TEXT("D") }, TEXT("Walk") });
		Entries.Add({ { TEXT("Space") }, TEXT("Jump") });
		Entries.Add({ { TEXT("F") }, TEXT("Sit, in the cab") });
		Entries.Add({ { TEXT("E") }, TEXT("Cab door") });
		Entries.Add({ { TEXT("H") }, TEXT("Hide keys") });
	}

	constexpr float Row = 34.0f;
	constexpr float Pad = 16.0f;
	constexpr float LabelColumn = 84.0f;
	const FSlateFontInfo LabelFont = Font("Regular", 11);
	const bool bTitled = Data.bShowKeys;
	const float Height = Pad * 2.0f + Row * Entries.Num() - 8.0f + (bTitled ? 24.0f : 0.0f);
	float Width = 0.0f;
	for (const FEntry& Entry : Entries)
	{
		Width = FMath::Max(Width, LabelColumn + FPainter::Measure(Entry.Label, LabelFont).X);
	}
	Width += 2.0f * Pad;
	const FVector2f Origin(ScreenMargin, Screen.Y - ScreenMargin - Height);
	P.Box(Origin, FVector2f(Width, Height), PanelBrush.Get(), Alpha(Ink, bTitled ? 0.7f : 0.45f));

	FVector2f At = Origin + FVector2f(Pad, Pad);
	if (bTitled)
	{
		P.Text(At, TEXT("KEYS"), Caption(), Alpha(Cream, 0.45f));
		At.Y += 24.0f;
	}
	for (const FEntry& Entry : Entries)
	{
		float X = At.X;
		for (const FString& Key : Entry.Keys)
		{
			X += PaintKey(P, FVector2f(X, At.Y), Key) + 4.0f;
		}
		X = FMath::Max(X + 6.0f, At.X + LabelColumn);
		P.Text(FVector2f(X, At.Y + 4.0f), Entry.Label, LabelFont, Alpha(Cream, 0.85f));
		At.Y += Row;
	}
}

void SOzTrainsOverlay::PaintPrompts(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Screen) const
{
	const FVector2f Centre = 0.5f * Screen;
	P.Box(Centre - FVector2f(2.5f, 2.5f), FVector2f(5.0f, 5.0f), CircleBrush.Get(), Alpha(Cream, 0.75f), true);

	TArray<TPair<FString, FString>> Prompts;
	if (Data.bSeatInReach)
	{
		Prompts.Add({ TEXT("F"), TEXT("Take the driver's seat") });
	}
	if (Data.bCabDoorInReach)
	{
		Prompts.Add({ TEXT("E"), Data.bCabDoorOpen ? TEXT("Close the cab door") : TEXT("Open the cab door") });
	}

	const FSlateFontInfo PromptFont = Font("Bold", 12);
	float Y = Centre.Y + 70.0f;
	for (const TPair<FString, FString>& Prompt : Prompts)
	{
		const FVector2f TextSize = FPainter::Measure(Prompt.Value, PromptFont);
		const float Width = 26.0f + 12.0f + TextSize.X + 28.0f;
		const FVector2f Origin(Centre.X - 0.5f * Width, Y);
		P.Box(Origin, FVector2f(Width, 42.0f), PanelBrush.Get(), Alpha(Ink, 0.72f));
		PaintKey(P, Origin + FVector2f(14.0f, 8.0f), Prompt.Key);
		P.Text(Origin + FVector2f(52.0f, 0.5f * (42.0f - TextSize.Y)), Prompt.Value, PromptFont, Cream);
		Y += 52.0f;
	}
}

void SOzTrainsOverlay::PaintEmergency(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Screen) const
{
	if (!Data.bEmergency)
	{
		return;
	}
	const float Pulse = 0.75f + 0.25f * FMath::Sin(static_cast<float>(FPlatformTime::Seconds()) * 5.0f);
	const FVector2f Size(400.0f, Data.bDriving ? 64.0f : 44.0f);
	const FVector2f Origin(0.5f * (Screen.X - Size.X), 40.0f);
	P.Box(Origin, Size, PanelBrush.Get(), Alpha(Red, 0.88f * Pulse));
	P.Text(Origin + FVector2f(0.5f * Size.X, 10.0f), TEXT("EMERGENCY BRAKE"), Font("Bold", 15, 160), FLinearColor::White, 0.5f);
	if (Data.bDriving)
	{
		P.Text(Origin + FVector2f(0.5f * Size.X, 38.0f), TEXT("Press E to release"), Font("Regular", 10), Alpha(FLinearColor::White, 0.85f), 0.5f);
	}
}
