#pragma once

#include "CoreMinimal.h"

class UWorld;

/** How the world is photographed: exposure, contrast, colour and the air. */
namespace OzTrains::Look
{
	/**
	 * Sets the world up to look more like a daylight photograph of the Gold Coast
	 * than the engine's defaults: one unbounded post-process volume (local
	 * exposure, a filmic contrast and colour, a little lens character) and a sea
	 * haze colour in the height fog. Run once at the start of play.
	 */
	void Apply(UWorld* World);
}
