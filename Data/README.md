# Data

Real-world data that the routes are built from. It flows one way:

```
Data/Raw  ->  Tools/pipeline  ->  Data/Processed  ->  OzRailEditor importers  ->  Content
```

- `Raw/` holds downloads exactly as they came: GTFS zips, OpenStreetMap
  extracts, elevation tiles. It is gitignored because the files are large and
  can be fetched again. `SOURCES.md` records where each one came from.
- `Processed/` holds what the pipeline produces: track graphs, stop lists,
  timetables, heightmaps. These are committed, so the other person can open the
  project without running the pipeline.

Nothing in `Processed/` is edited by hand. If it is wrong, fix the pipeline or
add an override file in `Tools/pipeline` and regenerate.

## Coordinates

Each route's processed data is in metres on the local east-north-up plane at
its origin (`Tools/pipeline/common/enu.py`): x east, y north, z up, with the
origin at the route's main station. That is the frame a Cesium georeference
at the same point sets up, so photo tiles line up with the track. Heights are
metres above the ground at the origin; `heightmap.json` records that ground's
height above sea level (AHD). `route.json` also gives the origin in GDA2020 /
MGA zone 56, the projection the raw survey data comes in.
