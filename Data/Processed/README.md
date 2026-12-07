# Processed data

Output of `Tools/pipeline`, one folder per route. Committed, never hand-edited.

Files in `Processed/glink/`, from `Tools/pipeline/osm/build_glink.py`:

- `route.json`: origin (Burleigh Heads station), where the data came from,
  and anything left out
- `track_graph.json`: nodes and edges with centreline points, so far about
  1.7 km of double track north of Burleigh Heads and the tail tracks south of
  the station to the buffer stops. OpenStreetMap's corners are rounded into
  circular curves (points at most 2 m apart), so the track curves as it is
  laid. Each edge carries its line speed (`maxspeed_kmh`) where OSM has one.
  No points yet: the crossovers are left out of the graph until the sim
  models them, but their shapes are under `visual_only` so they are drawn,
  and `buffer_stops` lists the dead ends.
- `stops.json`: platforms, as outlines and as positions on the track graph

From `Tools/pipeline/osm/build_glink_scenery.py`:

- `scenery.json`: what stands around the track within about 700 m of the
  station: roads and paths (with widths and lanes), ground cover, buildings
  (heights from OSM levels), shelters, trees, street and platform furniture,
  barriers, and the sea east of the coastline. Outlines come with triangles
  ready to draw.

Still to come: `timetable.json` (services and stop times, from GTFS) and
`heightmap.*` (terrain; heights are all zero until then).
