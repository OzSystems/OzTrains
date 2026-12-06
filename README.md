# OzTrains

A realistic NSW/QLD train and tram simulator in Unreal Engine 5, with co-op
multiplayer over Steam.

First slice: the Gold Coast light rail, one tram with a full cab, driveable end
to end. Sydney comes after that works.

> The project files and C++ stubs were written on a machine without Unreal
> installed, so **nothing here has been compiled yet**. Expect to fix a few
> small things on the first build. See [First build](#first-build).

## Layout

```
OzTrains/
├─ OzTrains.uproject        Unreal project file
├─ Config/                  engine and project settings, including Steam
├─ Source/
│  └─ OzTrains/             game module: game mode, player, menus, glue
│     └─ Online/            hosting, finding and joining Steam sessions
├─ Plugins/
│  └─ OzRail/               everything rail-specific, in four modules
│     └─ Source/
│        ├─ OzRailCore/     the simulation; no rendering, no actors
│        ├─ OzRailRuntime/  actors and components that show sim state
│        │  └─ Net/         replicating sim state and control requests
│        ├─ OzRailEditor/   importers and track-laying tools
│        └─ OzRailTests/    automated tests for the sim
├─ Content/
│  └─ OzTrains/             all our assets, organised by feature
│     ├─ Core/
│     ├─ Routes/GLink/
│     ├─ RollingStock/Flexity2/
│     ├─ Infrastructure/    Track, Overhead, Signals, Stations, Lineside
│     ├─ Environment/
│     ├─ UI/
│     └─ Branding/Placeholder/
├─ Data/
│  ├─ SOURCES.md            where each dataset came from, and its licence
│  ├─ Raw/                  downloads: GTFS, OSM, elevation          (gitignored)
│  └─ Processed/            pipeline output the game imports         (committed)
├─ Tools/
│  ├─ pipeline/             Python: Data/Raw -> Data/Processed
│  └─ scripts/              build and packaging scripts
├─ SourceArt/               .blend, .psd, raw audio                  (LFS)
└─ Docs/                    design notes and decisions
```

Each top-level folder has its own README with the detail.

## The four rules this layout is built around

1. **The sim does not know about rendering.** `OzRailCore` depends on Unreal's
   `Core` module and nothing else. Track graph, train physics, signalling,
   timetables and AI traffic are plain C++ that can be tested without opening a
   map. A train is an edge plus a distance along it; `OzRailRuntime` turns that
   into a mesh in the world. See
   [Plugins/OzRail/README.md](Plugins/OzRail/README.md).

2. **Real-world data flows one way.** Downloads land in `Data/Raw`, the Python
   pipeline writes `Data/Processed`, and editor importers turn that into
   assets. Nothing downstream is hand-edited; corrections go in
   `Tools/pipeline/overrides`. See [Data/README.md](Data/README.md).

3. **Routes and rolling stock are self-contained.** Adding a route means a new
   folder under `Content/OzTrains/Routes`, `Data/Processed` and `Data/Raw`.
   Adding a vehicle means a new folder under `RollingStock`. Shared
   infrastructure pieces live in `Infrastructure` so routes can reuse them.

4. **Branding lives in one folder.** Operator names, logos and liveries are
   trademarks. They only ever appear in `Content/OzTrains/Branding`, as
   placeholders for now, so going licensed or fictional later is a swap of one
   folder. See [Content/README.md](Content/README.md).

## Multiplayer

Players join through Steam and either share a cab or drive separate trains on
the same line. Rule 1 is what makes this affordable.

- **The host runs the sim.** One player hosts and the others join them. Only
  the host's machine steps `OzRailCore`; `UOzRailWorldSubsystem` already
  enforces this. Clients show what the host tells them.
- **Very little crosses the network.** A train is an edge, a distance, a speed
  and its control positions. Add signal aspects and the lie of the points and
  that is the whole dynamic state. No physics is replicated. The track itself
  is never sent, because everyone loads the same route data.
- **Controls are requests.** Moving a lever sends a request to the host, the
  host applies it to the sim, and the result comes back to everyone. Two
  players in one cab and two players in separate trains use the same path.
- **Where the code goes.** Replication of sim state and control requests lives
  in `OzRailRuntime/Net`. Hosting, finding and joining sessions lives in
  `Source/OzTrains/Online`. Neither has code yet.
- **Steam is switched on in config** with Valve's public test app ID (480).
  Swap in our own app ID in `Config/DefaultEngine.ini` when we have one.

Two things to plan around:

- Letting players walk around inside a moving train is the hard part of this
  in Unreal. Start with fixed positions in the cab (driver's seat, second
  seat) and add free movement later if we want it.
- Dedicated servers need an engine built from source. The plan is player-hosted
  games only.

## Working together

Unreal assets are binary and cannot be merged, so two people editing the same
`.uasset` means one of them loses their work.

- All binary files go through Git LFS. The patterns are in `.gitattributes`.
- `.uasset` and `.umap` are marked lockable. Lock before editing, unlock after
  pushing:

  ```
  git lfs lock Content/OzTrains/RollingStock/Flexity2/BP_Flexity2.uasset
  git lfs unlock Content/OzTrains/RollingStock/Flexity2/BP_Flexity2.uasset
  ```

  Locking needs a remote that supports it (GitHub, GitLab and Azure DevOps do).
- Maps use World Partition with One File Per Actor, so the two of us can work
  in the same map on different actors.
- C++, config, Python and docs are text and merge normally.

## First build

1. Install Unreal Engine 5 from the Epic Games Launcher, and the
   "Game development with C++" workload in the Visual Studio Installer.
2. Right-click `OzTrains.uproject` and choose "Switch Unreal Engine version".
   Pick the installed version. This writes the version into the file; commit
   that change so we are both on the same one.
3. Open `OzTrains.uproject` and accept the prompt to build the modules.
4. Run the sim tests: Tools > Session Frontend > Automation, filter for
   `OzRail`, run. Two tests should pass.

## What exists so far

- `OzRailCore`: the track graph (`FRailGraph`: nodes, edges, a position on an
  edge, and where that is in space) and the fixed-step sim clock
  (`FRailSimWorld`).
- `OzRailRuntime`: the world subsystem that owns and steps the sim, and the
  one function pair that converts between sim metres and Unreal units.
- `OzRailTests`: one test for each of the two core classes.
- `OzRailEditor` and the game module: empty shells that compile.

## Not done yet

- **Cesium for Unreal**: install it to the engine from Fab rather than into
  `Plugins/`, so it stays out of the repo.
