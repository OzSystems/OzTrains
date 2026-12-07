#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

class AOzTrainsHUD;
struct FOzTrainsHUDData;
struct FSlateBrush;

/**
 * Everything the HUD draws, painted straight from AOzTrainsHUD's numbers each
 * frame: the driver's display along the bottom, the key guide, prompts and the
 * emergency banner. Laid out on a 1920 x 1080 grid; the viewport's DPI scale
 * sizes it for other screens. Ignores the mouse.
 *
 * The look follows the splash screen: dark panels, cream text, gold accents.
 */
class SOzTrainsOverlay : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SOzTrainsOverlay) {}
		SLATE_ARGUMENT(AOzTrainsHUD*, HUD)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

private:
	struct FPainter;

	void PaintDriverDisplay(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Screen) const;
	void PaintSpeedDial(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Centre) const;
	void PaintController(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Origin) const;
	void PaintStatus(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Origin) const;
	void PaintPoints(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Origin) const;
	void PaintNextStop(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Origin, float Width) const;
	void PaintKeyGuide(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Screen) const;
	void PaintPrompts(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Screen) const;
	void PaintEmergency(FPainter& P, const FOzTrainsHUDData& Data, const FVector2f& Screen) const;

	/** A key cap with its label; returns its width. */
	float PaintKey(FPainter& P, const FVector2f& TopLeft, const FString& Key) const;

	TWeakObjectPtr<AOzTrainsHUD> HUD;

	TSharedPtr<FSlateBrush> PanelBrush;
	TSharedPtr<FSlateBrush> PillBrush;
	TSharedPtr<FSlateBrush> CircleBrush;
};
