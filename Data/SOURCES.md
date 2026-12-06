# Data sources

One row per dataset in `Data/Raw`. Fill this in at download time: the licence
terms decide what attribution the game has to carry, and that is hard to
reconstruct later.

| Dataset | Used for | Source | Licence | Downloaded | File in `Raw/` |
| --- | --- | --- | --- | --- | --- |
| Translink GTFS (South East Queensland) | G:Link stops and timetable | Translink open data | check and record | | |
| OpenStreetMap extract, Burleigh Heads | Track alignment, platforms | OpenStreetMap via Overpass (`Tools/pipeline/osm/fetch_glink.py`) | ODbL, "(c) OpenStreetMap contributors" | 2026-12-06 | `glink/osm/burleigh_heads.json` |
| Elevation (LiDAR DEM), Gold Coast | Terrain and gradients | ELVIS, Geoscience Australia | check and record | | |

Later routes:

| Dataset | Used for | Source | Licence | Downloaded | File in `Raw/` |
| --- | --- | --- | --- | --- | --- |
| TfNSW GTFS | Sydney stops and timetables | TfNSW Open Data | check and record | | |

## Before any public release

- OpenStreetMap data is under the ODbL, which requires attribution and has
  share-alike terms for derived databases. Read the terms against what we ship.
- Confirm the attribution wording each government dataset asks for and put it
  in the game's credits.
