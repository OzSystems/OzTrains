#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UProceduralMeshComponent;

/**
 * What a triangle is drawn with. Plain is lit vertex colour (M_OzVertexColour),
 * the only one that can glow; the rest are textured (MI_<Name> under
 * /Game/OzTrains/Environment/Surfaces, from Tools/scripts/import_textures.py),
 * tinted by the vertex colour.
 */
enum class EOzSurface : uint8
{
	Plain,
	Asphalt,
	TrackSlab,
	Concrete,
	Grass,
	Sand,
	Timber,
	Metal,
	Facade,
	RoughConcrete,
	Glass,
	Count
};

/** The material asset name for a surface: "M_OzVertexColour" for Plain, else "MI_<Name>". */
OZRAILRUNTIME_API const TCHAR* GetSurfaceMaterialName(EOzSurface Surface);

/**
 * Collects triangles for one section of a procedural mesh, from simple
 * shapes. Everything goes in in the sim frame (metres; X east, Y north, Z up)
 * and comes out in Unreal's. Colours are per vertex, for the scenery material
 * (M_OzVertexColour): make them with Colour(), which also sets how much a
 * surface glows.
 *
 * Triangles are wound to face along the normal they are given, so a normal
 * pointing the wrong way shows as wrong lighting rather than a missing face.
 *
 * Shapes go onto the current surface (SetSurface, or an FScopedSurface), and
 * each surface becomes its own mesh section with its own material.
 */
class FOzMeshBuilder
{
public:
	/** Draws onto Surface until it goes out of scope. */
	struct FScopedSurface
	{
		FScopedSurface(FOzMeshBuilder& InBuilder, EOzSurface Surface) : Builder(InBuilder), Previous(InBuilder.Current) { Builder.Current = Surface; }
		~FScopedSurface() { Builder.Current = Previous; }
		FOzMeshBuilder& Builder;
		EOzSurface Previous;
	};

	void SetSurface(EOzSurface Surface) { Current = Surface; }

	/**
	 * If set, raises every vertex by Drape(X, Y): shapes are built as if on flat
	 * ground at height 0 and come out standing on the real ground.
	 */
	TFunction<double(double, double)> Drape;

	/**
	 * While alive, shapes are built rigid instead of following the ground: every
	 * vertex is raised by one height, the ground's at Foot, the lowest ground
	 * under Outline, or a height given outright.
	 */
	struct FScopedStand
	{
		FScopedStand(FOzMeshBuilder& InBuilder, const FVector2D& Foot);
		FScopedStand(FOzMeshBuilder& InBuilder, TConstArrayView<FVector2D> Outline);
		FScopedStand(FOzMeshBuilder& InBuilder, double Height);
		~FScopedStand();
		double GetHeight() const { return Height; }

	private:
		void Hold(double InHeight);
		FOzMeshBuilder& Builder;
		TFunction<double(double, double)> Previous;
		double Height = 0.0;
	};

	/** A vertex colour from an sRGB colour; Glow 0 to 1 makes it light up in that colour. */
	static FColor Colour(uint8 R, uint8 G, uint8 B, float Glow = 0.0f);
	static FColor Colour(const FColor& SRGB, float Glow = 0.0f) { return Colour(SRGB.R, SRGB.G, SRGB.B, Glow); }

	/** Colour scaled towards black (Factor below 1) or white (above 1), keeping its glow. */
	static FColor Shade(const FColor& Linear, float Factor);

	int32 Num() const;

	void Triangle(const FVector& A, const FVector& B, const FVector& C, const FColor& Colour);
	void Triangle(const FVector& A, const FVector& B, const FVector& C, const FColor& Colour, const FVector& Normal);

	/** A four-sided face, corners in order round it. Its normal is worked out unless given. */
	void Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FColor& Colour);
	void Quad(const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FColor& Colour, const FVector& Normal);

	/** A four-sided face with a normal at each corner, for smoothly shaded ground. */
	void QuadSmooth(const FVector& A, const FVector& B, const FVector& C, const FVector& D,
		const FVector& NA, const FVector& NB, const FVector& NC, const FVector& ND, const FColor& Colour);

	/** Line with points added so no piece is longer than Spacing (for strips that follow the ground). */
	static TArray<FVector2D> Densify(TConstArrayView<FVector2D> Line, double Spacing);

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

	/** Hands the triangles to Mesh, a section per surface used, each with MaterialFor(surface). */
	void Flush(UProceduralMeshComponent& Mesh, bool bCollision, TFunctionRef<UMaterialInterface*(EOzSurface)> MaterialFor) const;

	/** The part of Line between distances From and To along it. */
	static TArray<FVector2D> SubLine(TConstArrayView<FVector2D> Line, double From, double To);
	static double LineLength(TConstArrayView<FVector2D> Line);

private:
	int32 Vertex(const FVector& Sim, const FVector& SimNormal, const FColor& Colour);
	void Indexed(int32 A, int32 B, int32 C);

	/** The left edge and right edge of a strip along Line, mitred at the corners. */
	static void Edges(TConstArrayView<FVector2D> Line, double Left, double Right, TArray<FVector2D>& OutLeft, TArray<FVector2D>& OutRight);

	/** Flat strip along Line between two offsets; on draped ground, cut lengthwise so it follows the ground. */
	void Strip(TConstArrayView<FVector2D> Line, double Right, double Left, double Z, const FColor& Colour);

	struct FSection
	{
		TArray<FVector> Positions;
		TArray<FVector> Normals;
		TArray<FColor> Colours;
		TArray<FVector2D> UVs;
		TArray<int32> Indices;
	};

	FSection& Section() { return Sections[static_cast<int32>(Current)]; }

	FSection Sections[static_cast<int32>(EOzSurface::Count)];
	EOzSurface Current = EOzSurface::Plain;
};
