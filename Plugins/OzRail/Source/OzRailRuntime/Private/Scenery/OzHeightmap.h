#pragma once

#include "CoreMinimal.h"

/**
 * A route's ground: heights on a regular grid in the sim frame (metres, 0 at
 * the station's ground), and what covers the ground in each cell. Written by
 * Tools/pipeline/elevation/build_glink_heightmap.py as heightmap.json,
 * heightmap.r16 and landcover.r8.
 */
class FOzHeightmap
{
public:
	/** Ground cover classes, as the pipeline writes them. */
	enum class ECover : uint8 { Ground = 0, Grass = 1, Sand = 2, Wood = 3, Paved = 4, Water = 5 };

	/** Reads Data/Processed/<Route>. False (and empty) if the route has no heightmap. */
	bool Load(const FString& Folder);

	bool IsValid() const { return Width > 1 && Height > 1; }

	/** Bilinear height at (X, Y); held at the edge outside the grid. */
	double At(double X, double Y) const;

	/** Unit normal of the ground at (X, Y), from the slope of the grid. */
	FVector NormalAt(double X, double Y) const;

	ECover CoverAt(double X, double Y) const;

	/**
	 * Height on the grid of every Step-th sample, cut into triangles the way a
	 * terrain mesh of that grid is (each square split from its south-west to its
	 * north-east corner), so things draped with this sit exactly on that mesh.
	 */
	double OnGrid(double X, double Y, int32 Step) const;

	/**
	 * Levels the ground under lines (track centrelines, with their heights):
	 * within HalfWidth of a line the ground takes the line's height there,
	 * easing back to the real ground over Blend metres more.
	 */
	void Flatten(TConstArrayView<TArray<FVector>> Lines, double HalfWidth, double Blend);

	/** Distance from (X, Y) to the nearest line Flatten levelled under (capped where it stopped levelling). */
	double LineDistanceAt(double X, double Y) const;

	FVector2D GetOrigin() const { return Origin; }
	double GetSpacing() const { return Spacing; }
	int32 GetWidth() const { return Width; }
	int32 GetHeight() const { return Height; }

private:
	double Sample(int32 Column, int32 Row) const { return Heights[FMath::Clamp(Row, 0, Height - 1) * Width + FMath::Clamp(Column, 0, Width - 1)]; }

	FVector2D Origin = FVector2D::ZeroVector;
	double Spacing = 1.0;
	int32 Width = 0;
	int32 Height = 0;
	TArray<float> Heights;
	TArray<uint8> Cover;
	TArray<float> LineDistance;
};
