# OzRail plugin

All rail-specific code lives here, split into four modules. The split is the
main architectural rule of the project: the simulation never depends on
rendering.

| Module | Depends on | Contains |
| --- | --- | --- |
| `OzRailCore` | `Core` only | The simulation. Track graph, train physics, signalling, timetables, AI traffic. No actors, no components, no assets. |
| `OzRailRuntime` | `OzRailCore`, `Engine` | The view. Actors and components that read sim state and show it: track meshes along splines, vehicles, signal heads, cab controls, audio. Also the networking in `Net/`. |
| `OzRailEditor` | `OzRailRuntime`, `UnrealEd` | Editor-only tools. Importers for `Data/Processed`, spline and track-laying tools, lineside generation helpers. |
| `OzRailTests` | `OzRailCore` | Automated tests for the sim. Runs without loading a map. |

`OzRailCore` must not list `CoreUObject` or `Engine` in its `Build.cs`. If
something in the sim seems to need an actor, it belongs in `OzRailRuntime`.

## OzRailCore layout

```
OzRailCore/
├─ Public/ and Private/, each with:
│  ├─ Track/        nodes, edges, switches, position = (edge, distance along it)
│  ├─ Vehicle/      consist, traction, braking, gradient, adhesion
│  ├─ Signalling/   blocks, routes, interlocking, tram priority signals
│  ├─ Timetable/    services and stop times (loaded from GTFS-derived data)
│  ├─ Traffic/      AI-driven trains following the timetable
│  └─ World/        sim world, fixed-timestep tick, save/load
```

The sim works in metres, in doubles, in its own coordinate frame (X east,
Y north, Z up). `OzRailRuntime` is the only place that converts to Unreal
units, in `OzRailCoordinates.h`.

## Multiplayer

The sim has no networking in it and should stay that way. In a multiplayer
game the host steps the sim and `OzRailRuntime/Net` does two jobs:

- Copy the sim's dynamic state (each train's edge, distance, speed and control
  positions; signal aspects; points) from the host to the clients.
- Carry control requests from clients to the host, which applies them to the
  sim.

For that to work, everything in `OzRailCore` that changes over time has to be
readable and settable as plain data, and control inputs have to go through one
entry point on the sim rather than being poked into vehicles directly. Keep
both in mind when adding `Vehicle/` and `Signalling/`.

Clients only ever draw. They smooth between the states they receive; they do
not run their own copy of the physics.
