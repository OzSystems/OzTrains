#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FOzMeshBuilder;

namespace OzRail::Scenery
{
	/** A road's centreline and width, for finding which walls face a street. Sim frame, metres. */
	struct FRoadLine
	{
		TArray<FVector2D> Line;
		double Width = 0.0;
		FBox2D Bounds = FBox2D(ForceInit);
	};

	/**
	 * Buildings from scenery.json, each drawn in the style of its kind, the way
	 * they look on the Gold Coast:
	 *
	 * - Houses: hipped roofs with eaves (tiles or Colorbond), brick or rendered
	 *   walls, recessed windows.
	 * - Towers (four floors and up): a balcony on every floor with glass
	 *   balustrades, white slab edges, floor-to-ceiling glass, a plant room on
	 *   the roof.
	 * - Shops and low-rise: punched windows above; walls facing a street get a
	 *   glass shopfront and a street awning.
	 * - Flat roofs get parapets and rooftop plant.
	 */
	void BuildBuildings(const TSharedPtr<FJsonObject>& Root, const TArray<FRoadLine>& Roads, FOzMeshBuilder& Solid);
}
