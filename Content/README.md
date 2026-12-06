# Content

Everything we make goes under `Content/OzTrains/`, so marketplace packs and
plugin content never mix with ours. Organise by feature, not by asset type: a
tram's meshes, materials, textures and sounds sit together in its own folder.

```
Content/
├─ OzTrains/
│  ├─ Core/              game modes, input, shared Blueprints, shared materials
│  ├─ Routes/
│  │  └─ GLink/          the map, route data assets, route-specific scenery
│  ├─ RollingStock/
│  │  └─ Flexity2/       Exterior/, Cab/, Audio/, Data/
│  ├─ Infrastructure/
│  │  ├─ Track/          rail, sleepers, ballast, embedded street track
│  │  ├─ Overhead/       masts, catenary, span wires
│  │  ├─ Signals/        signal heads, point indicators, signs
│  │  ├─ Stations/       platforms, shelters, furniture
│  │  └─ Lineside/       fences, cabinets, crossings
│  ├─ Environment/       terrain materials, vegetation, generic buildings
│  ├─ UI/                HUD, menus, fonts
│  └─ Branding/
│     └─ Placeholder/    every operator name, logo and livery texture
└─ Developers/           per-person scratch space; nothing here is referenced by real assets
```

## Rules

- **Branding stays in `Branding/`.** No operator names, logos or liveries baked
  into other textures or meshes. Liveries are material instances that point at
  textures here, so swapping to licensed or fictional branding is one folder.
- **Prefixes:** `BP_` Blueprint, `SM_` static mesh, `SK_` skeletal mesh,
  `M_` material, `MI_` material instance, `T_` texture, `DA_` data asset,
  `WBP_` widget, `L_` level.
- **Lock before you edit.** `.uasset` and `.umap` cannot be merged. See the
  locking section in the root README.
- Maps use World Partition with One File Per Actor, so two people can work in
  the same map as long as they touch different actors.
