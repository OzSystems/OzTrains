#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "OzTrainsHUD.generated.h"

/**
 * Placeholder driver's display, drawn as plain text. Replace with UMG widgets
 * in Content/OzTrains/UI once there is a design for the cab displays.
 */
UCLASS()
class OZTRAINS_API AOzTrainsHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};
