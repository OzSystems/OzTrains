# Processed data

Output of `Tools/pipeline`, one folder per route. Committed, never hand-edited.

Files in `Processed/glink/`, from `Tools/pipeline/osm/build_glink.py`:

- `route.json`: origin (Burleigh Heads station), where the data came from,
  and anything left out
- `track_graph.json`: nodes and edges with centreline points, so far about
  1.7 km of double track north of Burleigh Heads. No points yet: the
  crossovers are left out until the sim models them.
- `stops.json`: platforms, as outlines and as positions on the track graph

Still to come: `timetable.json` (services and stop times, from GTFS) and
`heightmap.*` (terrain; heights are all zero until then).
