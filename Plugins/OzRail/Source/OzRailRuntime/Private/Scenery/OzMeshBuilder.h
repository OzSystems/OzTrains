#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;

/**
 * Collects triangles for one section of a procedural mesh, from simple
 * shapes. Everything goes in in the sim frame (metres; X east, Y north, Z up)
 * and comes out in Unreal's. Colours are per vertex, for the scenery material
 * (M_OzVertexColour): make them with Colour(), which also sets how much a
 * surface glows.
 *
 * Triangles are wound to face along the normal they are given, so a normal
 * pointing the wrong way shows as wrong lighting rather than a missing face.
 */
class FOzMeshBuilder
{
public:
	/** A vertex colour from an sRGB colour; Glow 0 to 1 makes it light up in that colour. */
	static FColor Colour(uint8 R, uint8 G, uint8 B, float Glow = 0.0f);
	static FColor Colour(const FColor& SRGB, float Glow = 0.0f) { return Colour(SRGB.R, SRGB.G, SRGB.B, Glow); }

	/** Colour scaled towards black (Factor below 1) or white (above 1), keeping its glow. */
	static FColor Shade(const FColor& Linear, float Factor);

	int32 Num() const { return Indices.Num() / 3; }

	void Triangle(const FVector& A, const FVector& B, const FVector& C, const FColor& Colour);
	void Triangle(const FVector& A, const FVector& B, const FVector& C, const FColor& Colour, const FVector& Normal);

	/** A four-sided face, corners in order round it. Its normal is worked out unless given. */
	void Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FColor& Colour);
	void Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FColor& Colour, const FVector& Normal);

	/** A box: its centre, the direction of its length, and length, width and height. */
	void Box(const FVector& Centre, const FVector& Forward, const FVector& Size, const FColor& Colour);

	/** A box of the given width and height running from A to B (beams, rails, wires, poles). */
	void Beam(const FVector& A, const FVector& B, double Width, double Height, const FColor& Colour);

	/** A round post, cone or tapered trunk standing on Base. A top radius of 0 makes a cone. */
	void Cylinder(const FVector& Base, double Height, double BottomRadius, double TopRadius, int32 Sides, const FColor& Colour, bool bCapTop = true);

	/** A squashed ball, for tree crowns. */
	void Ellipsoid(const FVector& Centre, const FVector& Radii, int32 Rings, int32 Segments, const FColor& Colour);

	/** A flat polygon at height Z facing up. Outline anticlockwise from above; Triangles index it. */
	void Flat(TConstArrayView<FVector2D> Outline, TConstArrayView<int32> Triangles, double Z, const FColor& Colour);

	/** An upright prism over a polygon: walls from Bottom to Top and a lid. */
	void Prism(TConstArrayView<FVector2D> Outline, TConstArrayView<int32> Triangles, double Bottom, double Top, const FColor& WallColour, const FColor& TopColour);

	/** A flat strip along a line at height Z, Offset to its left (negative for right). */
	void Ribbon(TConstArrayView<FVector2D> Line, double Offset, double Width, double Z, const FColor& Colour);

	/** The same strip broken into dashes along the line. */
	void DashedRibbon(TConstArrayView<FVector2D> Line, double Offset, double Width, double Z, double Dash, double Gap, const FColor& Colour);

	/** A strip with sides, standing from Bottom to Top: footpaths with their kerbs, walls, hedges. */
	void RaisedRibbon(TConstArrayView<FVector2D> Line, double Width, double Bottom, double Top, const FColor& TopColour, const FColor& SideColour);

	/** Hands the triangles to Mesh as section Section. */
	void Flush(UProceduralMeshComponent& Mesh, int32 Section, bool bCollision) const;

	/** The part of Line between distances From and To along it. */
	static TArray<FVector2D> SubLine(TConstArrayView<FVector2D> Line, double From, double To);
	static double LineLength(TConstArrayView<FVector2D> Line);

private:
	int32 Vertex(const FVector& Sim, const FVector& SimNormal, const FColor& Colour);
	void Indexed(int32 A, int32 B, int32 C);

	/** The left edge and right edge of a strip along Line, mitred at the corners. */
	static void Edges(TConstArrayView<FVector2D> Line, double Left, double Right, TArray<FVector2D>& OutLeft, TArray<FVector2D>& OutRight);

	TArray<FVector> Positions;
	TArray<FVector> Normals;
	TArray<FColor> Colours;
	TArray<FVector2D> UVs;
	TArray<int32> Indices;
};
