# OzTrains

A realistic NSW/QLD train and tram simulator in Unreal Engine 5, with co-op
multiplayer over Steam.

First slice: the Gold Coast light rail, one tram with a full cab, driveable end
to end. Sydney comes after that works.

Built against **Unreal Engine 5.8**. Open the project and press Play to walk
onto a tram at Burleigh Heads, the southern end of G:link, and drive it north
on the real track. See [First build](#first-build).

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
  `Source/OzTrains/Online`, which has no code yet; for now, join by IP (see
  [Trying multiplayer](#trying-multiplayer)).
- **One driver per train.** Players walk around and sit in the driver's seat
  with F. Whoever is in it drives; the host ignores control requests from
  anyone else, who can still stand in the cab and watch.
- **Steam is switched on in config** with Valve's public test app ID (480).
  Swap in our own app ID in `Config/DefaultEngine.ini` when we have one.

Two things to plan around:

- Walking around inside a moving train is the hard part of this in Unreal.
  Players stand on the tram with the character movement component's moving
  base support. It works for the host; a second player at speed has not been
  tried properly yet, and may need smoothing.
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
   The project is pinned to 5.8 in `OzTrains.uproject`.
2. Open `OzTrains.uproject` and accept the prompt to build the modules.
3. Run the sim tests: Tools > Session Frontend > Automation, filter for
   `OzRail`, run. Seven tests should pass.
4. Press Play. The editor opens on `L_BurleighHeads`: the G:link track and
   platforms around Burleigh Heads from OpenStreetMap, with a tram at platform
   1. `L_TestOval` is still there for trying things on a loop. Real
   surroundings from Google's 3D tiles are a manual step: see
   [Docs/cesium.md](Docs/cesium.md).

To build and test from a terminal instead:

```
"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" OzTrainsEditor Win64 Development -Project="<path>\OzTrains.uproject" -WaitMutex
"C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "<path>\OzTrains.uproject" -ExecCmds="Automation RunTests OzRail;Quit" -unattended -nullrhi -nosplash -stdout
```

## Playing

You start on foot in the saloon, behind the cab, with the tram at a platform
(at Burleigh Heads, platform 1, facing north).
The cab is through the door in the middle of its back wall.

| On foot | Does |
| --- | --- |
| W A S D | Walk |
| Space | Jump |
| Mouse | Look |
| E | Open or close the cab door you are next to |
| F | Sit in the driver's seat: from the open cab door, or inside the cab |

| In the driver's seat | Does |
| --- | --- |
| W / S | Master controller towards power / towards brake |
| X | Master controller to coast |
| R / V | Reverser forward / back (only at a stand) |
| E | Emergency brake on / off |
| Q / P | Doors on the left / right open or close (open only at a stand) |
| T | Throw the next points ahead the other way (not while the tram is on them) |
| Arrows, PgUp / PgDn | Nudge your seat position; Home resets it |
| F | Stand up |

H hides or shows the key guide, on foot or seated.

The driver's display along the bottom shows the speed (with the line speed
as a sign and a gold mark on the dial, from OpenStreetMap), the master
controller with your lever beside what is applied, the reverser, each side's
doors, whether traction is available and why not, and the next platform
ahead with a gauge for stopping the tram's middle level with the
platform's.

The tram starts with the brake fully on and the reverser in neutral: press R,
then hold W. With any door open there is no traction and the brake is held on.
The platform is on the right as the tram starts, so P opens the doors to it.
Running north from Burleigh Heads the track ends after about 1.7 km, and the
tram stops dead there, as it does with its end at a buffer stop.

South of the platform the two tracks run on to buffer stops, with a scissors
crossover between them. To change tracks the way a terminating tram does:
from platform 1, set the reverser back (V) and the display's points section
shows the points ahead the way you are going. T sets them LEFT for the
crossover. Drive back over it to the far track, stop short of the buffer
stop, then reverser forward (R) and drive north into platform 2. Points are
trailable: coming off either diverging track a tram always runs onto the
common one.

For testing, `-StartInCab` starts you in the driver's seat, `-StartLever=0.5`
(with it) sets the reverser forward (or as `-StartReverser=-1` says) and the
lever there, `-StartPoints` throws the first points ahead, `-IgnoreKeys`
keeps the keyboard out of a scripted run, and
`-StartAt=X,Y,Z,Bearing,Pitch` starts you at a viewpoint in route metres from
the station (above 3 m you hover).

The seat nudge is for fitting a new model: the HUD shows where the eye ends
up, and those numbers go into `TestTrainDriverEye` in
`Config/DefaultGame.ini`. Only you see the nudge.

## Playing outside the editor

`Tools/scripts/play.ps1` starts the game filling the screen (a borderless
window at the desktop's resolution; Alt+Enter toggles it):

```
powershell -File Tools/scripts/play.ps1
```

`-Map TestOval` plays on the test oval instead.

For testing without the keyboard, `-PlayTest` runs through a player's first
minute by script and logs each step: walk to the cab, take the driver's seat,
set the reverser, power away, brake to a stand, open the doors, ring the bell,
stand up, and walk the length of the tram (bent on the curve it stopped on) to
the rear cab and back, logging every joint crossed and anything that stops the
walk. Where it stops it also scans the aisle floor every 2 cm, as the sections
are posed, for gaps and steps; `-CheckAisle` scans it where the train starts.
`-LogPlayer` logs where the player is in the tram, and what they stand on,
every second; `-LogCabMotion` logs the cab's heading every frame, to measure
how smoothly it turns.

In the editor, Play runs it in the viewport; F11 there makes that fill the
screen.

### A packaged build

`Tools/scripts/package.ps1` packages the game on its own, no editor needed to
run it, into `Packaged\Windows\OzTrains.exe`:

```
powershell -File Tools/scripts/package.ps1
```

The first run takes a long time (it compiles every shader); later ones reuse
that work. It includes your imported tram model if you have one, so such a
build is for your own testing: don't pass it on. `-NoModel` leaves the model
out.

Any engine plugin the game needs must be a required plugin in
`OzTrains.uproject`, not an optional one. With an engine from the Epic Games
Launcher, a packaged Development build skips optional plugins it doesn't know
were built ("Ignored optional reference to ... plugin was not built by
target"). The plugin's code is still linked in, but its module never starts.

## Trying multiplayer

`-nosteam` skips Steam, and players connect by address instead. Start a host,
then join it:

```
powershell -File Tools/scripts/play.ps1 -Host
powershell -File Tools/scripts/play.ps1 -Join 127.0.0.1
```

Over a LAN, join the host's address instead of `127.0.0.1`. To run both on one
PC side by side, add `-Windowed` to each. In the editor, setting the Play
button's options to two players and "Play As Listen Server" does the same in
one go.

## What exists so far

- `OzRailCore`
  - Track graph (`FRailGraph`): nodes, edges, a position on an edge, where
    that is in space, and moving a position along the track across edges.
    Points are not modelled yet: a node with more than one way on stops a
    train.
  - Vehicle (`FRailVehicle`): traction limited by force and power, service and
    emergency brakes, Davis running resistance, and a reverser that only moves
    at a stand. The figures are placeholders, not Flexity 2 data.
  - Sim world (`FRailSimWorld`): fixed 60 Hz steps, the vehicles, and the one
    entry point for control requests.
  - `TestLayouts::BuildOval`: a hand-built oval for tests and the dev map.
- `OzRailRuntime`
  - The world subsystem that owns and steps the sim on the host.
  - `AOzRailTrackActor`: track in a world, drawn with basic shapes. Two
    kinds: `AOzRailTestTrack`, the oval, and `AOzRailRouteTrack`, a real
    route read from `Data/Processed` (at runtime for now; an editor importer
    comes before packaging).
- `Tools/pipeline/osm`: fetches OpenStreetMap around Burleigh Heads and
  builds `Data/Processed/glink` in metres from the station, on the local
  east-north plane there (the frame a Cesium georeference at the station
  uses, so photo tiles line up with the track).
- `Tools/pipeline/elevation`: fetches the 1 m LiDAR ground model around the
  line and turns it into `heightmap.*` and `landcover.r8`; `build_glink.py`
  then gives the track the ground's heights.
  - `AOzRailTrainActor`: one vehicle, drawn as a box the size of a tram. On
    the host it copies sim state into a replicated struct (`Net/`); clients
    run that state forward at its speed until the next update.
- `OzTrains` (game module): game mode; a first-person character that walks
  in and around the tram, sits in cab seats, and sends control requests to
  the host; and the HUD, a Slate overlay (`UI/SOzTrainsOverlay`) drawn from
  numbers the HUD actor gathers.
- Burleigh Heads around the track, built at load from
  `Data/Processed/glink/scenery.json` by `OzRailRuntime`'s scenery builder
  (procedural meshes in one vertex-coloured material,
  `Tools/scripts/make_scenery_material.py`), on the real ground from the
  LiDAR heightmap, levelled under the track: streets with lane markings,
  footpaths, 341 buildings at their OSM heights, parks, the beach and sea,
  Norfolk Island pines, shelters and street furniture. The station follows
  the Stage 3 design: island platform, orange fabric canopy on steel columns,
  timber batten screens, tactile edges, validators, ticket machine, ramp to
  the signalised crossing. Track is embedded in a concrete slab, with the
  crossovers drawn, buffer stops at the dead ends, and the overhead line on
  poles between the tracks.
- `OzTrainsLoadingScreen`: the loading screen over map loads, startup
  included, with a tip and a pulsing "LOADING". It stays up for at least
  `StartupMinimumSeconds` in `Config/DefaultGame.ini`. Its art, and the Windows
  splash shown while the engine starts (`Content/Splash/Splash.bmp`), are
  drawn in code by `Tools/scripts/make_splash.py`: edit and rerun it to change
  them.
- Doors: per side in the sim, opening only at a stand, with traction cut and
  the brake held while any are open. Cab doors are separate: hinged, worked
  by whoever is next to them, open or shut for everyone. `UOzRailVehicleModel` describes a
  vehicle's body and door parts, each with its opening path; the train actor
  moves the parts from the sim's door state.
- Points and diamonds: the sim works out from the track's shape which node
  is a set of points (its common leg, straight and diverging ways) and which
  is a diamond. Facing moves go as the points are set, trailing moves go onto
  the common leg, and a diamond is crossed straight. Points are thrown only
  through `FRailSimWorld::RequestPoints`, which refuses while a tram stands on
  them; the track actor replicates them to clients. A tram stops with its
  end, not its middle, at the end of the line.
- `OzRailTests`: eleven tests covering the graph, points, diamonds, fixed
  stepping, traction, braking, doors, running off the end of the line, and a
  run over the Burleigh Heads scissors crossover on the real track data.
- `OzRailEditor`: an empty shell that compiles.
- `Content/OzTrains/Routes/TestOval/L_TestOval`: sky and light only, made by
  `Tools/scripts/make_test_oval_map.py`. It is a scratch map with nothing
  placed by hand, so it does not use World Partition.

## Not done yet

- **The world past the scenery area**: the LiDAR terrain runs out about
  1.5 km from the station, and past it a flat skirt carries the land and sea
  on to the horizon. Google's photo tiles once filled that distance, but their
  terms need Google's logo and credits on screen, so they came out
  (`Tools/scripts/remove_photo_tiles.py`; `Docs/cesium.md` says how to bring
  them back). A wider, coarser heightmap and more OpenStreetMap would fill it
  properly.
- **Trees and plants**: real CC0 models from Poly Haven, fetched and imported
  by `Tools/scripts/fetch_models.py` and `import_models.ps1` (about 440 MB,
  so they stay out of the repo; without them the trees are simple procedural
  shapes). There are no palm or Norfolk Island pine models yet; the pines are
  procedural.
- **Sounds we can ship**: the tram's sounds (`UOzRailTrainSounds`: drive,
  whine, squeal, clacks, doors, the bell on B) come from a Transport Fever 3
  mod and are for local testing only until its author agrees, or until we
  have recordings of our own. No ambient sounds yet (traffic, crossings,
  station announcements).
- **Real vehicle figures**: mass, tractive effort and braking rates for the
  Flexity 2, with sources, in `Docs/rolling-stock/flexity2.md`.
- **Signals and route setting**: points are worked by the driver (T) for
  now; signals, and points set from a timetable or the signaller, come next.
  Running through a crossover above its 15 km/h limit has no consequence
  yet.
- **Things OpenStreetMap does not say**: platform height, canopy size, pole
  positions and the track's surface are informed guesses (see
  `Plugins/OzRail/Source/OzRailRuntime/Private/Scenery/OzRailScenery.cpp`);
  replace them with survey or design figures when we have them.
- **Steam sessions**: hosting and joining through Steam, in
  `Source/OzTrains/Online`.
- **Input assets**: the cab reads keys directly. Move to Enhanced Input once
  the controls are worth rebinding.
