# Data sources

One row per dataset in `Data/Raw`. Fill this in at download time: the licence
terms decide what attribution the game has to carry, and that is hard to
reconstruct later.

| Dataset | Used for | Source | Licence | Downloaded | File in `Raw/` |
| --- | --- | --- | --- | --- | --- |
| Translink GTFS (South East Queensland) | G:Link stops and timetable | Translink open data | check and record | | |
| OpenStreetMap extract, Burleigh Heads | Track alignment, platforms | OpenStreetMap via Overpass (`Tools/pipeline/osm/fetch_glink.py`) | ODbL, "(c) OpenStreetMap contributors" | 2026-12-06 | `glink/osm/burleigh_heads.json` |
| OpenStreetMap extract, around Burleigh Heads station | Streets, buildings, parks, trees, coastline, station and street furniture | OpenStreetMap via Overpass (`Tools/pipeline/osm/fetch_glink_surroundings.py`) | ODbL, "(c) OpenStreetMap contributors" | 2026-12-07 | `glink/osm/burleigh_heads_surroundings.json` |
| SE Queensland 2014 LiDAR, 1 m bare-earth DEM (heights in m AHD) | Terrain, track gradients | Queensland Government elevation image service, `Elevation/DEM_TimeSeries_AllUsers` raster 217 (`Tools/pipeline/elevation/fetch_glink_dem.py`) | Data: CC BY 4.0, "(c) The State of Queensland". The service it comes through is marked CC BY-NC: see below | 2026-12-08 | `glink/elevation/dem_2014_south.tif`, `dem_2014_north.tif`, `dem_2014.json` |

Later routes:

| Dataset | Used for | Source | Licence | Downloaded | File in `Raw/` |
| --- | --- | --- | --- | --- | --- |
| TfNSW GTFS | Sydney stops and timetables | TfNSW Open Data | check and record | | |

## Before any public release

- OpenStreetMap data is under the ODbL, which requires attribution and has
  share-alike terms for derived databases. Read the terms against what we ship.
  The loading screen carries "Map data (c) OpenStreetMap contributors (ODbL)".
- Confirm the attribution wording each government dataset asks for and put it
  in the game's credits. The loading screen carries "Elevation (c) State of
  Queensland (CC BY 4.0)" for the LiDAR.
- The LiDAR's dataset record says CC BY 4.0, but the image service we fetch
  it through is marked CC BY-NC (non-commercial). Fine for development. Before
  any paid release, confirm with Queensland Spatial which applies, or order
  the same tiles through ELVIS (elevation.fsdf.org.au), whose downloads carry
  the dataset's own licence.
