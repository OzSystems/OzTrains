# Tools

Scripts that run outside Unreal.

```
Tools/
├─ pipeline/        Python. Turns Data/Raw into Data/Processed.
│  ├─ gtfs/         stops and timetables from GTFS feeds
│  ├─ osm/          track alignment and track graph from OpenStreetMap
│  ├─ elevation/    DEM tiles to heightmaps, gradients onto the track graph
│  └─ overrides/    hand-written corrections applied during processing
└─ scripts/         build, packaging and repo housekeeping scripts
```

The pipeline should run with one command per route and produce the same output
from the same inputs, so either of us can regenerate `Data/Processed`.
