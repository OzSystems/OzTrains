// The loading screen: the OzTrains art (Tools/scripts/make_splash.py draws it),
// a tip, and a pulsing "LOADING" in the corner. The movie player shows it over
// every map load, the first one at startup included, and drops it once the map is in.

#include "Brushes/SlateDynamicImageBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "MoviePlayer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

DEFINE_LOG_CATEGORY_STATIC(LogOzLoadingScreen, Log, All);

namespace OzLoadingScreen
{
	const TCHAR* ConfigSection = TEXT("OzTrains.LoadingScreen");
	const TCHAR* ArtPath = TEXT("OzTrains/UI/Loading/LoadingScreen.jpg"); // under Content
	const FVector2D ArtSize(2560.0, 1440.0);

	// The art is laid out on a 1920 x 1080 canvas; the corner text keeps to the same grid.
	constexpr float CanvasHeight = 1080.0f;
	constexpr float Margin = 112.0f;
	constexpr float Baseline = 70.0f;

	const FLinearColor Cream = FLinearColor::FromSRGBColor(FColor(0xF4, 0xE7, 0xDA));
	const FLinearColor Gold = FLinearColor::FromSRGBColor(FColor(0xFF, 0xB3, 0x47));

	constexpr double FadeInSeconds = 0.6;
	constexpr double PulsePeriod = 1.2;
}

class SOzTrainsLoadingScreen : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SOzTrainsLoadingScreen) {}
		SLATE_ARGUMENT(const FSlateBrush*, Art)
		SLATE_ARGUMENT(FText, Tip)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		using namespace OzLoadingScreen;

		ShownAt = FPlatformTime::Seconds();
		Dot = MakeShared<FSlateRoundedBoxBrush>(Gold, FVector2D(7.0, 7.0));

		FSlateFontInfo LabelFont = FCoreStyle::GetDefaultFontStyle("Bold", 17);
		LabelFont.LetterSpacing = 420;
		FSlateFontInfo TipFont = FCoreStyle::GetDefaultFontStyle("Regular", 15);
		TipFont.LetterSpacing = 40;

		TSharedRef<SHorizontalBox> Dots = SNew(SHorizontalBox);
		for (int32 Index = 0; Index < 3; ++Index)
		{
			Dots->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(Index == 0 ? 14.0f : 7.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SImage)
					.Image(Dot.Get())
					.ColorAndOpacity(this, &SOzTrainsLoadingScreen::GetDotColour, Index)
				];
		}

		ChildSlot
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SImage)
				.Image(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.ColorAndOpacity(FLinearColor::Black)
			]
			+ SOverlay::Slot()
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush("NoBorder"))
				.Padding(0.0f)
				.ColorAndOpacity(this, &SOzTrainsLoadingScreen::GetFade)
				[
					SNew(SOverlay)
					// The art fills the screen. Anchored bottom-left so a screen that
					// is not 16:9 crops the sky or the right edge, never the title.
					+ SOverlay::Slot()
					[
						SNew(SScaleBox)
						.Stretch(EStretch::ScaleToFill)
						.HAlign(HAlign_Left)
						.VAlign(VAlign_Bottom)
						[
							SNew(SImage).Image(InArgs._Art)
						]
					]
					// The corner text, scaled with the screen height like the art.
					+ SOverlay::Slot()
					[
						SNew(SScaleBox)
						.Stretch(EStretch::ScaleToFitY)
						.HAlign(HAlign_Right)
						.VAlign(VAlign_Bottom)
						[
							SNew(SBox)
							.WidthOverride(960.0f)
							.HeightOverride(CanvasHeight)
							.Padding(FMargin(0.0f, 0.0f, Margin, Baseline))
							.HAlign(HAlign_Right)
							.VAlign(VAlign_Bottom)
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot()
								.AutoHeight()
								.HAlign(HAlign_Right)
								[
									SNew(STextBlock)
									.Text(InArgs._Tip)
									.Font(TipFont)
									.ColorAndOpacity(FLinearColor(Cream.R, Cream.G, Cream.B, 0.7f))
									.Justification(ETextJustify::Right)
									.WrapTextAt(720.0f)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.HAlign(HAlign_Right)
								.Padding(0.0f, 16.0f, 0.0f, 0.0f)
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										SNew(STextBlock)
										.Text(NSLOCTEXT("OzTrains", "Loading", "LOADING"))
										.Font(LabelFont)
										.ColorAndOpacity(FLinearColor(Cream.R, Cream.G, Cream.B, 0.85f))
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									[
										Dots
									]
								]
								// The game's data credits: the ODbL and CC BY ask for them, and this is
								// where they live rather than over the view while playing.
								+ SVerticalBox::Slot()
								.AutoHeight()
								.HAlign(HAlign_Right)
								.Padding(0.0f, 22.0f, 0.0f, 0.0f)
								[
									SNew(STextBlock)
									.Text(NSLOCTEXT("OzTrains", "Credits",
										"Map data © OpenStreetMap contributors (ODbL)  ·  Elevation © State of Queensland (CC BY 4.0)  ·  Textures and plants: Poly Haven (CC0)"))
									.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
									.ColorAndOpacity(FLinearColor(Cream.R, Cream.G, Cream.B, 0.5f))
									.Justification(ETextJustify::Right)
								]
							]
						]
					]
				]
			]
		];
	}

private:
	double Elapsed() const
	{
		return FPlatformTime::Seconds() - ShownAt;
	}

	FLinearColor GetFade() const
	{
		const float Alpha = FMath::Clamp(static_cast<float>(Elapsed() / OzLoadingScreen::FadeInSeconds), 0.0f, 1.0f);
		return FLinearColor(1.0f, 1.0f, 1.0f, Alpha * (2.0f - Alpha));
	}

	FSlateColor GetDotColour(int32 Index) const
	{
		// A wave running left to right through the three dots.
		const double Phase = FMath::Fmod(Elapsed() / OzLoadingScreen::PulsePeriod - Index * 0.18, 1.0);
		const float Wave = 0.5f - 0.5f * FMath::Cos(2.0f * PI * static_cast<float>(Phase < 0.0 ? Phase + 1.0 : Phase));
		FLinearColor Colour = OzLoadingScreen::Gold;
		Colour.A = 0.25f + 0.75f * Wave;
		return Colour;
	}

	double ShownAt = 0.0;
	TSharedPtr<FSlateBrush> Dot;
};

class FOzTrainsLoadingScreenModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		if (!IsMoviePlayerEnabled() || GetMoviePlayer() == nullptr)
		{
			return;
		}

		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / OzLoadingScreen::ArtPath);
		if (IFileManager::Get().FileExists(*Path))
		{
			Art = MakeShared<FSlateDynamicImageBrush>(FName(*Path), OzLoadingScreen::ArtSize);
		}
		else
		{
			UE_LOG(LogOzLoadingScreen, Warning, TEXT("No loading screen art at %s: run Tools/scripts/make_splash.py"), *Path);
		}

		GConfig->GetFloat(OzLoadingScreen::ConfigSection, TEXT("StartupMinimumSeconds"), StartupMinimumSeconds, GGameIni);
		GConfig->GetFloat(OzLoadingScreen::ConfigSection, TEXT("MapLoadMinimumSeconds"), MapLoadMinimumSeconds, GGameIni);

		// Asked for before each map load that has no loading screen set up.
		GetMoviePlayer()->OnPrepareLoadingScreen().AddRaw(this, &FOzTrainsLoadingScreenModule::Prepare);
	}

	virtual void ShutdownModule() override
	{
		if (IsMoviePlayerEnabled() && GetMoviePlayer() != nullptr)
		{
			GetMoviePlayer()->OnPrepareLoadingScreen().RemoveAll(this);
		}
		Art.Reset();
	}

	virtual bool IsGameModule() const override
	{
		return true;
	}

private:
	void Prepare()
	{
		FLoadingScreenAttributes Attributes;
		Attributes.bAutoCompleteWhenLoadingCompletes = true;
		Attributes.bMoviesAreSkippable = false;
		Attributes.MinimumLoadingScreenDisplayTime = bShown ? MapLoadMinimumSeconds : StartupMinimumSeconds;
		Attributes.WidgetLoadingScreen = SNew(SOzTrainsLoadingScreen)
			.Art(Art.IsValid() ? Art.Get() : FCoreStyle::Get().GetBrush("NoBrush"))
			.Tip(PickTip());
		GetMoviePlayer()->SetupLoadingScreen(Attributes);

		UE_LOG(LogOzLoadingScreen, Log, TEXT("Loading screen up (at least %.1f s)"), Attributes.MinimumLoadingScreenDisplayTime);
		bShown = true;
	}

	static FText PickTip()
	{
		static const FText Tips[] =
		{
			NSLOCTEXT("OzTrains", "TipSeat", "Walk up to the driver's seat and press F to take the controls."),
			NSLOCTEXT("OzTrains", "TipCabDoor", "Press E at the back of the cab to open its door."),
			NSLOCTEXT("OzTrains", "TipLever", "W and S move the master controller. X brings it back to coast."),
			NSLOCTEXT("OzTrains", "TipReverser", "Set the reverser with R and V before you take power."),
			NSLOCTEXT("OzTrains", "TipDoors", "Q and P open the left and right doors. They only open once the tram has stopped."),
			NSLOCTEXT("OzTrains", "TipInterlock", "The tram won't take power with a door open."),
		};
		return Tips[FMath::RandRange(0, UE_ARRAY_COUNT(Tips) - 1)];
	}

	TSharedPtr<FSlateDynamicImageBrush> Art;
	float StartupMinimumSeconds = 2.5f;
	float MapLoadMinimumSeconds = 0.0f;
	bool bShown = false;
};

IMPLEMENT_MODULE(FOzTrainsLoadingScreenModule, OzTrainsLoadingScreen)
