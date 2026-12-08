# Real surroundings with Cesium and Google 3D Tiles

**Not in use.** The photo tiles came out of the Burleigh Heads map on
2026-12-08: Google's terms need its logo and data credits on screen whenever
its tiles are, and the game is to carry no map-provider overlays. Removed with
`Tools/scripts/remove_photo_tiles.py`, and the Cesium plugin dropped from
`OzTrains.uproject`. To bring them back: add `{"Name": "CesiumForUnreal",
"Enabled": true}` to the uproject's plugins (required, not optional: see the
README's packaging notes), then follow "Setting up the map" below. The route
track still finds a tileset by itself and fits its own world around it.

The Burleigh Heads map (`Content/OzTrains/Routes/GLink/L_BurleighHeads`) has
the real track, station and overhead line, plus streets, buildings and trees
built from OpenStreetMap. This adds the real place around them, streamed
from Google's Photorealistic 3D Tiles through Cesium for Unreal, lined up
with the track.

Once a Cesium tileset is in the map, the route track keeps building its own
world inside the area `scenery.json` covers (the ground from the LiDAR
heightmap, streets, buildings, trees, the station and overhead line), hides
the tiles there, and leaves everything beyond to the tiles. Nothing to
switch.

## What it needs from you

1. **Cesium for Unreal**, installed to the engine from Fab: open the Epic
   Games Launcher, find "Cesium for Unreal" on Fab, and install it to engine
   5.8. It goes into the engine, not the repo (see the root README).
2. **A token for the tiles**, one of:
   - A free Cesium ion account (cesium.com/ion). Add "Google Photorealistic
     3D Tiles" from the ion Asset Depot. The free tier is for personal and
     non-commercial use; check ion's terms before anything is released.
   - Or a Google Maps Platform API key with the Map Tiles API enabled
     (needs a Google Cloud billing account; there is a free monthly quota).

   Keep the token out of the repo: it is per person. Cesium saves its ion
   connection, token included, under `Content/CesiumSettings`, which
   `.gitignore` keeps out.

## Setting up the map

With the plugin installed and the editor open on `L_BurleighHeads`:

1. Enable the plugin: Edit > Plugins > Cesium for Unreal, then restart. Commit
   the change to `OzTrains.uproject`.
2. Cesium panel (Window > Cesium): connect to Cesium ion, or paste the Google
   key when adding the tileset.
3. Add a **Cesium Georeference** and set its origin to Burleigh Heads station,
   the route's origin in `Data/Processed/glink/route.json`:
   - Latitude `-28.089883`, Longitude `153.453027`
   - Height: about `45` m, the station's ground above the ellipsoid (the
     highway is about 5.5 m above sea level, and the geoid is about 40 m
     above the ellipsoid on the Gold Coast). It need not be exact: once the
     detailed tiles are in, the route track traces down onto them just
     outside its own area and moves the origin until their ground meets the
     LiDAR ground there (the log says by how much).
4. Add **Google Photorealistic 3D Tiles** from the Cesium panel's Quick Add.
5. Keep the tileset's physics meshes on so players can walk on it beyond our
   area. The track actor finds the tileset by itself.

The route's data is in the local east-north frame at the station
(`Tools/pipeline/common/enu.py`), the same frame the georeference sets up,
so the track lands on the real road without moving anything. (It used to be
MGA zone 56, whose grid is turned about 0.2 degrees from true north here: 7 m
out at the north end of the line.)

Claude can do steps 1 and 3 to 5 once the plugin is installed; the token is
yours to enter.

## Terms to respect

- Cesium shows the Google logo and data credits on screen. Leave them there;
  they are a condition of using the tiles.
- Google's terms allow streaming for display only. Do not cache, export or
  bake the tiles into our own assets, and do not trace geometry from them.
- Before any public or paid release, read the Google Maps Platform terms and
  the Map Tiles API policies against what we ship. Plan for our own modelled
  scenery around the line in the long run, using the tiles as reference.
