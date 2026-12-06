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

Processed data uses GDA2020 / MGA zone 56 (EPSG:7856), in metres. The Gold
Coast, Brisbane and Sydney all fall inside zone 56, so one projection covers
every route we are likely to build. Each route records its own origin, and the
sim works in metres relative to that origin.
