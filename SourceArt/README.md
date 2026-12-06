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

### Flexity 2 tram (placeholder)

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
