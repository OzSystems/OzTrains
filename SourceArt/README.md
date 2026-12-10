# Source art

Working files that Unreal assets are exported from: `.blend`, `.psd`, `.spp`,
raw audio recordings, reference photos. Stored in Git LFS.

Mirror the `Content/OzTrains/` folder names so it is obvious which source file
produced which asset, for example `SourceArt/RollingStock/Flexity2/`.

Reference photos of real vehicles and stations are for modelling only. Do not
ship them, and do not trace logos or liveries from them into game textures.

## Third-party art

Models we did not make, and whose licences do not let us redistribute them, go
in `SourceArt/ThirdParty/` and are imported to `Content/ThirdParty/`. Both
folders are git-ignored: this repo is public, so each developer downloads
their own copy. Code and config that use these assets must cope with them
missing.

### G:link tram (the one the game uses)

"Gold Coast GLink Light Rail Flexity 2 Tram Low-poly 3D model" from CGTrader,
bought under CGTrader's Royalty Free licence (no AI). Use in the game,
commercially too, and changes to it are allowed. Selling or re-uploading the
files is not, and neither is using them to train or fine-tune AI models: don't
give the model, its textures, or screenshots of it to AI tools.

1. Buy and download it from CGTrader, and extract the zip, and the
   `glink_textures.zip` inside it, into `SourceArt/ThirdParty/GLinkTram/`.
2. Convert `glink_tram.blend` to glTF, keeping the door animation, into
   `SourceArt/ThirdParty/GLinkTram/gltf/`:

   ```
   blender --background --disable-autoexec SourceArt/ThirdParty/GLinkTram/glink_tram.blend --python Tools/scripts/blender/export_glink_tram.py
   ```

   It applies the model's modifiers (Mirror builds half its seats and the
   gangway halves between the cars) and turns round the faces the model has
   wound backwards: Blender draws both sides of a face, Unreal only the front,
   so those seats, gangway walls and floor plates would otherwise be missing in
   the game, and the floor holes to fall through.

3. Close the editor, then from the project folder run:

   ```
   powershell -File Tools/scripts/import_flexity2.ps1 -Tram GLinkTram
   ```

   It creates `/Game/ThirdParty/GLinkTram/DA_GLinkTram`, which
   `Config/DefaultGame.ini` points the tram at: the body with walkable
   collision, cut into its seven sections so it bends through curves (the ends
   and the two short modules ride on bogies, the others hang between them); the
   window panes in our own glass (`M_OzTramGlass`) with the body open behind
   them; and the passenger doors, which open along the paths in the model's own
   door animation.
4. The detailed cab controls on its desk are ours (in the repo):
   `Tools/scripts/blender/make_cab_controls.py` builds them in the model's own
   frame, on its desk's surfaces, and `Tools/scripts/import_cab_controls.py`
   imports them and fits them to the tram.

### G:link sounds

From the Transport Fever 3 G:link mod (mod.io, mod 6144270): drive, slow-speed
whine, wheel squeal, rail clacks, the bell, and the doors. They are the mod
author's, with no licence given: for each developer's own testing only, and not
to be shipped without the author's permission. With the mod installed through
Transport Fever 3, close the editor and run `Tools/scripts/import_glink_sounds.py`
(it copies them to `SourceArt/ThirdParty/GLinkSounds/` and imports them to
`Content/ThirdParty/GLinkSounds/`). Without them the tram is silent.

### Flexity 2 tram (the earlier placeholder)

"Gold Coast G:Link Light Rail Tram | Flexity 2" by JoTrain The Aussie,
[on Sketchfab](https://sketchfab.com/3d-models/gold-coast-glink-light-rail-tram-flexity-2-a6299a7c02564329891de44e837dbf6d),
under Sketchfab's Free Standard licence. The creator has marked it NoAI: do
not feed it to generative AI tools.

1. Sign in to Sketchfab, open the link, choose Download 3D Model, and take the
   glTF version.
2. Extract the zip into `SourceArt/ThirdParty/Flexity2/`.
3. Close the editor, then from the project folder run:

   ```
   powershell -File Tools/scripts/import_flexity2.ps1
   ```

   It creates `/Game/ThirdParty/Flexity2/DA_Flexity2`, which
   `Config/DefaultGame.ini` already points the test tram at: the body, with
   real door openings and walkable collision, and the 28 door leaves, which
   open along the paths in the model's own door animation.

   The model's cab back walls are solid, so the import cuts a 0.70 x 1.82 m
   door out of the middle of each and hinges it; `CAB_DOOR_WIDTH` and
   `CAB_DOOR_TOP` in `import_flexity2.py` set its size.

Without it the test tram is a grey box. The model carries G:link and operator
branding in its textures, which breaks the Branding rule in
`Content/README.md`; it is acceptable only because it never enters the repo.
