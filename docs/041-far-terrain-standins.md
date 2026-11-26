# 041. Far terrain stand-ins: one live region, a real-looking horizon (2026-11-26)

Question (Rodney, 2026-11-26): stream terrain per region, so only the current region's EA terrain is live, and show
far regions as low-poly stand-ins with images and UV / texture maps taken from those areas, so the horizon looks
real. Six parts: render path, bake pipeline, capture option, memory, per-region terrain streaming, effort.

Static only. No game run, no Ghidra reanalysis (a game chain ran until about 07:07 PHT). Sources: capstone on
`game-copy/bin/TS3W.exe` of sims3-modernization ("s3"; Steam 1.67, SHA-256 `10b2423e...`), a DBPF / RCOL reader
written for this pass (scratch, not committed) over local copies of the base game and EP1 packages and of two EA
world files (`Sunset Valley.world`, `France.world`), the s3 script decompile (one enum name read, nothing quoted),
the local Apex Radiance clone at upstream `9056462` (docs only), Atlas docs 012, 015, 019, 021, 022, 029, 037 (branch
`research/hard-stops-engine-1126`), 039. EA 1.69 not checked. Nothing EA is quoted; resource ids and field values
are named only where a test or a tool needs them.

Note for later passes: `game-copy/retail/TS3W.exe` is **not** the Steam 1.67 image (different hash; the same
functions sit about `0x4F0` higher there). Use `game-copy/bin/TS3W.exe`. [verified hashes]

Tags: **[verified]** = read in the exe or in the package bytes in this pass; **[verified NNN]** = from that doc, not
re-checked; **[community]**; **[inferred]**; **[open]**.

## 0. Verdict

**Possible.** EA already ships the mechanism: worlds place a few huge decorative "distant terrain" objects whose
models run kilometres past the playable square, and the renderer has a dedicated fix-up that swaps their shader
(§1.1). We can write the same resource types ourselves, so a stand-in is an object with our own model and
textures, baked offline from the region file.

| Question | Answer | Confidence |
|---|---|---|
| Render path | **Primary: (a)**, EA-style distant-terrain objects: one object per far region, anchored inside the live world, geometry outside it. **Fallback 1:** the same meshes as plain decorative objects without the distant-terrain shader. **Fallback 2:** an Apex draw-injection proposal (c). (b) does not exist: EA terrain LOD draws only the loaded world | high that big objects draw past the edge (EA does it in 11+ worlds); medium that our own objects get the distant-terrain shader |
| Bake | offline, in our world tools: grid decimation per ring, albedo from paint layers + roads + lots, optional normal map, 4 m border strip + skirt for the seam, written as EA model / texture resources | medium-high for formats, medium for looks |
| Capture | **offline bake wins**; in-game captures only as a look check, and EA's own in-game lot imposters (already stored in world files) feed the lot layer | high |
| Memory | about **11-14 MB** for a full set (8 near + 16 far stand-ins) at default detail, about 31-39 MB at high detail, against the ~700 MB line; no paging during play in switch mode | medium (the bridge's in-process share is unmeasured) |
| Terrain streaming | **switch mode is exactly the idea** (one 2048 m region live, crossing = loading screen); **window mode** gives seamless crossing with 2 x 2 regions live; **no chunked terrain inside a region is needed**. Seamless *and* one region live would need a height and paint tile pager, which is the HS-1 path and stays a reserve | high |
| Effort | 9 packages, about 16-24 h of build, plus 6-7 game jobs on our generated test worlds | see §6 |

Two corrections fall out (§7): the scene quadtree's Y range is not a limit (it grows per inserted object), and the
Apex bridge runs EA's own shaders through stock DXVK, so EA fog reaches the screen on the test baseline.

**FT-0 result (2026-11-26, §1.4): the primary path stands.** The distant-terrain marker is the OBJK visibility byte
(value 2), which we write ourselves (G-470 closed); EA's create path gives a distant-terrain object outside the
world bounds no physics, and we drop the Physics component anyway; France's anchor is inside its world (G-471
closed). FT-1 and FT-2 are built (`tools/standin-bake.ts`, §2.5): our writer reproduces EA's distant-terrain model,
proxy and key byte for byte. Whether the game draws our object is G1 (queued as a dry-run).

## 1. Render path for a stand-in

### 1.1 (a) EA's distant-terrain objects

What EA ships [verified, package bytes]:

| Item | Base game | EP1 France |
|---|---|---|
| Object definition | `TerrainDistant`, OBJD `0x319E4F1D` instance `0x4C9` (FullBuild0 / DeltaBuild0); its key list holds one OBJK, no footprint | `0x9898AC` (also `0x9898AB` Egypt, `0x9898AD` China); EP2-EP11 each add their own (`0x98B438` EP10, `0x98DEBB` EP11, ...) |
| Model | MODL v`0x102` `0x01661233` group 1 instance `0x73E4AD`, 106 KB, via VPXY `0x736884F1` | MODL group `0x08000001` instance `0x08DD2C44`, 569 KB |
| Model bounds (object space) | x -3,363..1,118, y -126..420, z -3,316..1,171 m: a 4.5 x 4.5 km ring, 546 m tall | x -2,043..2,136, y -3..404, z -2,072..2,024 m |
| LODs | one: internal MLOD, distance 0 to `FLT_MAX`; fade type 0, custom fade 0 | two: internal MLOD 0..`FLT_MAX`; a second (LOD id `0x10000`, shadow) external MLOD `0x01D10F34` with range `FLT_MAX`..`FLT_MAX` |
| Geometry | 6 meshes, about 2.9-3.2k vertices, about 4.3k triangles | 8 meshes, 16.8k vertices, 21k triangles |
| Material | MATD shader `Phong` with `DiffuseMap`, `normalMap`, `Specular`, `UVScales` ... | (not decoded further) |
| Textures | diffuse 1024 x 1024 DXT1 with mips (699 KB), normal 512 x 512 DXT5 (350 KB), in FullBuild2 | separate EP1 images |

Field meanings of MODL / MLOD (bounds, LOD table, mesh vertex and primitive counts) follow the community format
notes [community]; the values above are what those fields hold [verified]. The France world (2048 m, bounds
origin 0, 0 [verified]) places one instance of `0x9898AC` in a lot object list `0x4D1A5589` (object id
`0xB128002A072F3A10`, with its OBJK and VPXY keys) [verified]. Where its anchor sits is not decoded [open]; with
the model reaching about 2 km in every direction from its origin, an anchor near the world centre puts the
geometry about 1 km past each edge [inferred]. Sunset Valley places none (its border mountains are terrain)
[verified: no reference to `0x4C9` or the EP ids in any of its resources].

What the engine does with them [verified, capstone, Steam 1.67]:

- **Shader fix-up.** A renderer object "DistantTerrainFixupLOD" (vtable around `0xFF0A04`, name method `0x68E820`)
  has a method `0x68E620` that builds a parameter `IsDistantTerrain` = 1 and a shader map **`Phong` ->
  `DistantTerrain`**, then applies both to a model's LOD. So an object drawn as distant terrain keeps its `Phong`
  material in the file and gets EA's dedicated `DistantTerrain` shader at run time.
- **Who gets it.** The scene service's message switch sends message id `0x0DCCD255` to case `0x7043CA`
  (`cmp` at `0x704301`), which takes a 64-bit object id, finds the scene object (`0x6FDFB0`), and calls
  `0x6FF960`, which allocates the fix-up under the tag `Renderer/DistantTerrainFixupLOD` (`0x6FF9C2`) and attaches
  it to the object's model. The only sender seen is the sim-side scene setup `0x949EA0` (callers `0x94A56E`,
  `0x94A59F`, `0x94A5DC`): when the object's word `+0x54` equals `0x40000000` it sends `0x04878BC4` and then
  `0x0DCCD255` (`0x949F62`). The word comes from the OBJK visibility byte (§1.4, G-470 closed): value 2
  (`VisibleAsDistantTerrain` in the managed metadata, CAW catalog category `TerrainDistant`) gives `0x40000000`.
- The same allocation tag is reused by the stilted-foundation manager (`0xC206E0`, a height-offset fix-up built
  from `0x718620`); unrelated to distant terrain [verified].

**Draw distance and culling** [verified unless tagged]:

- No distance LOD and no fade on EA's backdrops (above): they draw whenever they are in the frustum.
- The far clip is 3000 m on every setting (`ClipPlaneDistances`, docs/021 §8) [verified 021]. That, not the model,
  ends the view.
- **Scene quadtree** (built by `0xEC9CD0`): box x [0, XZ], y [-Y, +Y], z [0, XZ] with XZ = 2048.0 (`0x10795A8`),
  Y = 512.0 (`0x1063524`), depth 6, unless the `SceneQuadTree` ini key overrides them (`0xEC9D4E`); the grid is
  initialised by `0x7057B0` (inverse cell size `+0x40`, min `+0x50`, depth `+0x60`, y max `+0x64`, y min `+0x68`).
  Insert `0x7062C0` maps an object's x / z bounds to 256 cells per axis and **clamps** them (`0x705670`: min to
  [0, 254], max to [min + 1, 255]); the level comes from the highest differing bit of min and max (`0x705520`,
  capped at depth - 1). An object whose bounds cover the whole box therefore lands in level 0 (the root), and an
  object outside the box is clamped into the edge cells, never rejected. Insert also **grows** the tree's Y range
  to the object's (`0x705630`, called from `0x70644D`), so Y = 512 is a start value, not a limit.
- Consequence: a stand-in whose model spans kilometres past the world sits in the root node and is culled only
  by the frustum against its own bounds [inferred: the root test uses the object's bounds, not read]. Cost: one
  draw per mesh per stand-in.

**Placement outside the playable bounds:** EA does not need an object origin outside the world; the geometry is
outside, the anchor can be inside [inferred from the France bounds]. We do the same: every stand-in is anchored at
a fixed point inside the live world (for example its centre) with vertices in anchor-local metres. That avoids
any position check on script or native create paths (not read) and keeps routing, lots and the camera clamp
(`0x976FC0`, 50 m inset, docs/021 §8) untouched. The object needs no footprint, no slots, no interactions and must
not be pickable; EA's own definition already has no footprint [verified].

**Verdict (a): primary path.** It uses EA's draw, culling, fog and lighting with no hook. The `+0x54` value that
triggers the fix-up comes from a byte we write (§1.4). If G1 shows the fix-up missing anyway, the stand-ins draw
with plain `Phong` (fallback 1): still lit and fogged by EA's object path [inferred], possibly with a different far
look.

### 1.2 (b) EA terrain LOD or a world backdrop

- **Terrain LOD:** `WorldTerrain_Update 0xC845C0` picks a chunk LOD by camera distance [verified s3 320 via 019];
  the terrain builder (`0xC26810` region) computes simplified chunk meshes (tag
  `TerrainBuilder/ComputeSimplifiedMesh/outlineVerts`) and a `Terrain/Skirt` object (`0xC86C30`, called once from
  `0xC26838`) [verified]. All of it draws the **loaded** height map inside the world bounds. Nothing draws
  terrain past the edge from another source.
- **Backdrop:** the sky has horizon colours (`HorizonLight`, `HorizonDark`, `CloudColorWRTHorizon*`) and an
  `UndergroundBackdrop` [verified strings]; those are sky tints, not geometry. EA's "world backdrop" for
  mountains is exactly §1.1.
- **Verdict (b):** none beyond §1.1. In switch mode there is no EA terrain past the edge at all, so stand-ins are
  the only thing there.

### 1.3 (c) Apex bridge or RTX Remix injection

- The Apex bridge is NVIDIA's RTX Remix **bridge** built with stock DXVK, not the Remix renderer
  (`server.useVanillaDxvk = True`; Apex docs `features/rtx-remix-bridge.md`) [verified, Apex docs at `9056462`]. So
  Remix's asset replacement (USD mod layers) is not in play on our baseline, and the frame is EA's own D3D9 shaders
  translated by DXVK.
- Apex has an in-process D3D9 hook layer with a draw-replacement pattern (re-issued draws inside a scope,
  `docs/architecture.md` §3.4) [verified docs]. Injecting extra meshes there is possible in principle: Apex would
  create the buffers in the 32-bit client (whose CPU copies the bridge patches free after 2 s idle), pick the pass,
  depth, fog and lighting state, and cull.
- **Verdict (c): fallback 2, a proposal to Apex only if (a) and fallback 1 both fail the look job.** It moves the
  feature into their renderer (their area, docs/019 §3 "Apex is asked only if ..."), saves nothing in memory over
  (a) on the bridge (the D3D copies already live in the 64-bit process [verified 021 §4 for package textures]),
  and needs the scene's camera and fog state that (a) gets for free.

### 1.4 FT-0: what marks an object as distant terrain, and what create does with it

Static, Steam 1.67 (`game-copy/bin/TS3W.exe`), capstone; EA's resources read from the install.

- **The marker.** The component set-up `0x94C980` switches on byte `+0x3C` of the object's key record (built by
  `0x93B9A0` from the OBJK): 0 leaves `+0x54` at 0, 1 sets `0x80000000`, 2 sets `0x40000000` [verified switch].
  That record byte is the OBJK visibility byte, the byte before the OBJK's TGI list: 0 always visible, 1 visible in
  tools only, 2 visible as distant terrain [inferred link, strong: the three values match the managed enum and
  every EA distant-terrain OBJK carries 2, verified by census]. A second writer, `0x94A0A0`, derives `+0x54` from
  bits of `+0x50` [verified; not on the create path we use]. So the flag is in the OBJK, not the OBJD: our own OBJK
  with visibility 2 is all it takes. G-470 closed.
- **Physics.** `0x94E120` builds the physics object. For a distant-terrain object it first asks whether the
  position is inside the world bounds (`0x80F950` against the world manager's `+0xB4..+0xC0`): outside means no
  physics at all; inside, a physics name containing "hill" or "terrain" means none, anything else gets a normal
  physics body from the model bounds, which for a kilometre-wide model would be a huge collider [verified
  branches]. EA therefore expects distant-terrain anchors outside the world. Our OBJK drops the Physics component
  (EA's carries Transform, LotObject, Physics, Model; ours Transform, LotObject, Model), so neither branch builds a
  body for us wherever the anchor is [inferred: no component, no physics build].
- **Culling cell.** The quadtree clamps the bounds and puts a km-wide object in the root (§1.1) [verified].
- **France's anchor** (`0x9898AC`, its world file) is (1000, 0, 1012), inside the 2048 m square [verified].
  G-471 closed: EA uses both an inside anchor (France) and the outside branch above.
- **Create path.** The script create path (`GlobalFunctions.CreateObjectOutOfWorld` by OBJD key, then
  `SetPosition` and `AddToWorld`) was not read for a bounds check; the native component set-up above runs for any
  object with an OBJK [inferred]. G1 logs the position the object ends at (G-472 stays a game check).
- **Anchor choice.** G1 anchors outside the world (east of a 2048 m test world, centre at x 3072). FT-6 may anchor
  inside (§1.1) or outside; with no Physics component both are fine. The anchor must not sit on a lot (LotObject)
  [inferred].

## 2. Bake pipeline in our world tools

New tool `tools/standin-bake.ts` (Node, no dependencies), reusing the readers in `world-stitch.ts` (heights
`0x2AD195F2`, paint header `0x9063660D`, blend `0x3D8632D0`, mask `0x05DA8AF6`, roads `0x9063660E`, bounds
`0x90624C1B`) and the package writer pattern of `world-pack.ts`. Input: the manifest and the region files. Output:
one package per region set beside the manifest (`proxies/` of docs/022 §3.1). It runs on the player's machine:
anything derived from EA textures (terrain layer images) is never committed or shipped.

### 2.1 Rings and detail

The camera target stays 50 m inside the world, the zoom stop is 350 m and the far clip 3000 m (docs/021 §8), so
the view reaches at most about 3.0-3.3 km past the live region's edge [inferred from those three numbers].

| Ring (regions around the live one) | Count | Distance past the edge | Mesh | Vertices | Triangles | Albedo | Normal map |
|---|---|---|---|---|---|---|---|
| R1 (Chebyshev 1) | 8 | 0-2,048 m | 32 m grid + 4 m strip along the shared edge + 30 m skirt | about 6k (65 x 65 grid + 2 x 513 strip + skirt) | about 11k | 1024 x 1024 DXT1 (2 m per texel); high: 2048 x 2048 | optional 512 x 512 DXT5 |
| R2 (Chebyshev 2) | 16 | 2,048-4,096 m (only the first ~1 km is inside the far clip) | 64 m grid + skirt | about 1.2k | about 2.1k | 512 x 512 DXT1 | none |
| R3 and out | - | > 4,096 m | none (past the far clip) | - | - | - | - |

A grid is the floor; an error-bounded decimation (keep a vertex only where the height error exceeds 1-2 m at
that ring's distance) cuts R1 by 2-5x on gentle ground [inferred]. Normals come from the full-resolution heights.

### 2.2 Albedo: paint, roads, lots

1. **Terrain paint:** composite the region's paint layers top-down at the ring's texel size: per 16 m paint tile,
   layer weights from the blend and mask maps, layer colour from the terrain layer image (read from the player's
   packages, mip level chosen to the texel size, averaged). Water areas from the water grid tinted.
2. **Roads:** rasterize the road pieces of `0x9063660E` (already decoded) as strips with the road material's mean
   colour.
3. **Lots:** EA stores one imposter per lot in the world file (92 `lotImposter` models in Sunset Valley, median
   ~1.7k triangles, 9.7 MB of models and 21 MB of images for the town [verified, plus docs/021 §4]). Use them:
   v1 paints each lot's footprint with its imposter's mean roof colour; v2 rasterizes the imposter model's
   top-down view into the albedo. Full imposter models in R1 would cost about 30 MB per region (docs/021 §4),
   so 3D lots in R1 are **lot blocks**: one box per lot from its footprint and the imposter model's height
   (about 20 vertices, 10 triangles per lot, about 80 KB per region), walls tinted from the imposter image.
   Region files made by our generator may have no imposters [inferred]; then blocks take a colour per lot type.

### 2.3 File formats we write

All are EA's own resource types, written by our tool from our own data; EA's resources are read only to copy
field layouts [verified layouts from the reads above; meanings community]:

| Resource | Type | What we write |
|---|---|---|
| Object definition | OBJD `0x319E4F1D` | EA's `0x4C9` cloned at bake time from the player's install with only its OBJK reference changed; never stored in our repo |
| Object key | OBJK `0x02DC343F` v7 | components Transform, LotObject, Model (no Physics), `modelKey` = VPXY, **visibility 2** (the distant-terrain marker, §1.4) |
| Model proxy | VPXY `0x736884F1` v4, RCOL | entries MODL and LOD 0 = MLOD, bounds |
| Model | MODL `0x01661233` v`0x102`, RCOL container | bounds, one LOD (ref 2 = the MLOD, 0..`FLT_MAX`), no extra bounds, fade 0 |
| Mesh set | MLOD `0x01D10F34` v`0x203` + VRTF, VBUF, IBUF, MATD (private RCOL chunks) | one mesh in EA's distant-terrain vertex layout (§2.5); differenced 16-bit indices; MATD `Phong` with `normalMap`, `DiffuseMap`, `UVScales` and our own values, plus a scale / offset MATD |
| Images | `_IMG` `0x00B2D882` (DDS) | DXT1 albedo with full mips (our BC1 encoder); flat 4 x 4 A8R8G8B8 normal map until FT-4 |

Self-check: §2.5.

### 2.4 Seams with the live region

- **Heights match by construction:** region files share equal seam heights (docs/022 §4.3, low side owns the
  seam, repair before load). The R1 stand-in's edge row takes the region's own edge samples every 4 m and fans
  them into the first 32 m row (FT-2 as built; the graded 256 m band is not needed for the first look), so the
  shared line has no step [inferred].
- **Cracks:** EA's terrain draws its edge chunks at a lower LOD when the camera is far, so the live edge moves a
  little. A 30 m skirt hanging from every stand-in edge, and the stand-in edge set 0.2-0.5 m below the seam line,
  hides cracks without z-fighting [inferred; G-475 checks it].
- **Corners:** diagonal R1 stand-ins touch the live region at one point; their skirts close the corner.
- **Fog:** the Rings fog (docs/029, `[Rings] Fog`, `sky+0x840` / `+0x850`) gets start / end from the stand-in
  reach instead of the D1 rings in this mode: start about 1,500 m, end at the far clip (3,000 m), so R2 fades into
  the horizon colour. The `DistantTerrain` shader is a fogged EA shader [inferred: EA's own backdrops fade in game,
  community]. On the bridge EA's shaders run as written (§1.3), so EA fog shows [inferred; closes C-029-6 by look
  job G1].
- **Window mode only:** the unused part of the 8192 m EA world (docs/022 §8.1) still has EA terrain under the
  stand-ins. Either bake that terrain 50 m below the stand-ins' lowest point (tool step), or skip its chunks in
  `0xC845C0` (one hook, [inferred]). Switch mode has no such terrain.

### 2.5 FT-1 and FT-2 as built: `tools/standin-bake.ts`

- `--self-check`: 43 synthetic checks (all four live-edge directions: winding, one cover of the tile, live edge
  at 4 m with exact heights minus the drop, skirt depth, short4 quantisation, unit normals; every codec round
  trip; BC1 error on a gradient; DDS sizes) plus 30 checks against EA's distant-terrain model `0x73E4AD`, its
  VPXY, OBJK `0x4C9` and OBJD `0x4C9` when `extract-ref` has copied them to
  `<s3m>/game-copy/atlas-data/standin-ref/` (git-ignored; SKIP when absent). On Steam 1.67 data: **73 checks,
  0 failed**. The EA checks are byte-exact round trips of the RCOL container, MODL, MLOD (6 meshes), every MATD,
  VRTF, VBUF and IBUF chunk, the VPXY and the OBJK; EA's positions decoded with our reader fall inside their mesh
  bounds; EA's differenced indices decode in range; our vertex layout equals EA's; FNV-32 of the lower-cased
  name gives EA's shader and field hashes [verified].
- **Vertex layout** (EA's, copied): position short4 divided by its w, normal and tangent as colour bytes
  (B = z, G = y, R = x), uv short2 times `UVScales[0]`, a second uv equal to the first [verified on EA's data:
  decoded positions inside bounds, normal bytes correlate 0.99 with geometry normals per axis]. Our w is
  `floor(32767 / largest coordinate)`: about 3 cm steps for a 2048 m tile.
- **Winding:** EA's terrain triangles have `(b - a) x (c - a)` pointing up (mean unit y 0.74 over France's
  21k triangles) [verified]; ours all do (self-check). Skirts face out of the tile.
- **Mesh (FT-2):** 32 m grid, the live-facing edge every 4 m dropped 0.3 m, fan into the first grid row, a 30 m
  skirt under all four edges, normals and tangents from the full 1 m height map, anchor at the tile centre with
  y = 0. A 2048 m tile: 5,381 vertices, 10,048 triangles (8,640 terrain); package 235 KB with a 256 x 256
  DXT1 placeholder albedo (grass, dirt on slopes, rock on steep or high ground; FT-3 replaces it).
- **Ids:** FNV-64 of `atlas:standin:<name>:<part>`; group 0. The G1 bake prints its OBJD id
  (`0xE2E90F1BBCB1BC40` for `g1`).
- **Script half:** `mods/atlas/src/FarTerrain.cs` (`Atlas.FarTerrain.Place(objdHex, x, y, z)` and `Clear()`),
  test-only, called by the harness through `reflect_call`; FT-6 replaces it with the runtime.
- Not built yet: DXT5 normal maps (FT-4), multi-ring sets and mesh splitting past 65,535 vertices (FT-2 later
  part), error-bounded decimation.

## 3. Capture option: in-game captures vs offline bake

| | Offline bake from the region file | In-game capture (screenshots projected onto the mesh) |
|---|---|---|
| Needs the region loaded in game | no | yes: one world load per region (43 s thin, kill line 90 s, docs/022 §2.1) |
| Lighting | none baked; EA lights the mesh at run time (time of day, weather follow) | baked at capture time: wrong at night and in other weather |
| Clutter | none | Sims, cars, clouds, fog, UI, effects in the image unless all are switched off |
| Geometry match | exact (same heights) | perspective camera; needs the camera matrix per shot to project, and occluded areas are missing |
| Repeatable, per edit | yes, seconds per region; rebuilt with the docs/022 §5.2 repair | a game job per edited region |
| Lots | from EA's stored imposters (EA already baked them in game) | real |
| Automatable | yes, a tool step | partly: the s3 harness can drive the camera and take screenshots (camera sweep and repro-GIF tooling exist), but only one job at a time on the test machine, and only for regions that exist as loadable worlds |

**Offline bake is better** and is the plan. The in-game side contributes in two ways only: EA's own lot imposters
(already in world files, and refreshed by the docs/012 in-game bake set), and a **look check**: one harness job per
region family that takes paired screenshots (stand-in vs real region from the same camera) for Rodney to judge.
That job is automatable with the existing screenshot path; it is a test, not a bake input.

## 4. Memory

Per stand-in, default detail (DXT sizes include mips; vertex 24 bytes, index 2 bytes) [arithmetic]:

| | Mesh | Lot blocks | Albedo | Normal | Total |
|---|---|---|---|---|---|
| R1 | 0.21 MB | 0.08 MB | 0.70 MB (2.80 high) | 0.35 MB (optional) | **0.99-1.34 MB** (high 3.44) |
| R2 | 0.04 MB | - | 0.17 MB | - | **0.21 MB** |

| Set | Count | Default | High |
|---|---|---|---|
| R1 | 8 | 7.9-10.7 MB | 27.5 MB |
| R2 | 16 | 3.4 MB | 3.4 MB |
| **Total** | 24 | **11.3-14.1 MB** | **about 31 MB** (39 with a 1024 x 1024 normal map) |

- Against the ~700 MB growth line (docs/011 / 012): **1.6-2.0%** at default, about 4.5-5.5% at high. For scale, one
  town's stored imposters are 30.6-38.4 MB (docs/021 §4), and EA's own base backdrop is about 1.2 MB in total
  (model 106 KB + textures 1.05 MB) [verified].
- **Where it lives:** package textures and static buffers are `D3DPOOL_MANAGED` [verified s3 40 via 021]. On the
  bridge the GPU-side copies are in the 64-bit server; what stays in the game process (resource cache entries,
  the client's CPU copies until the 2 s idle free) is **unmeasured** (same open item as docs/021 §4). The table is
  the in-process upper bound.
- Per object, the scene side adds a scene object of a few hundred bytes (lot imposter scene objects are `0x2D0`,
  docs/021 §4) [inferred similar]; the sim side adds one object with no lot, no Sim, no routing.
- **Paging:** in switch mode the set is fixed per region: built when the region world loads, destroyed with it
  (inside the loading screen, 11-39 MB read). No paging in play. In window mode the ring sits around the 2 x 2 window: 12 R1 + 20 R2, about 16-20 MB at
  default; a slide changes about a third of the set (6-8 MB), created on the main thread at the slide and read
  ahead when the viewer enters the 768 m trigger band (docs/022 §8.1).
- **Saves:** stand-ins are mod objects and must not reach the `.nhd` (no mod data in saves). They are destroyed
  before an allowed save and rebuilt after it, on the same path docs/029 uses to lift the imposter veto and clear
  the edge clouds before a save; a travel save, which cannot be refused, gets the same removal first. A no-mod
  load never sees them [inferred: nothing of ours is in the save; G-476 checks it].

## 5. Per-region terrain streaming

| Mode (docs/022) | Terrain live | Stand-ins cover | Crossing | HS-1 on-demand blocks (docs/037) |
|---|---|---|---|---|
| **Switch** | one 2048 m region | everything past its edge | EA world switch, loading screen | 8.4 MB height map + 16.8 MB optimizer copy (+8.4 MB water build) |
| **Window** | the 2 x 2 window inside an 8192 m EA world; heights of the whole world on demand | past the window edge | seamless slide every 2048 m | 134.3 + 268.5 MB (+134.3) |
| Block | all 16 regions of an 8192 m world | nothing needed inside; past the world edge only | seamless | 134.3 + 268.5 MB (+134.3) |

- **Switch mode is Rodney's idea as stated:** only the current region's EA terrain is live, the rest is stand-ins.
  It needs **no chunked terrain inside a region**: a 2048 m region's whole terrain floor is about 15-25 MB
  resident plus 25-34 MB on demand (docs/037 §2.2), and HS-1 is harmless at that size.
- **Window mode** keeps the seamless crossing, at the cost of an 8192 m EA world whose on-demand blocks are HS-1's
  134.3 and 268.5 MB. Stand-ins do not change that: the heights of the unused three quarters exist anyway. What
  stand-ins buy there is the view past the window edge (docs/022 Q-C: "proxies and fog").
- **Seamless with only one region live** would need the live terrain itself to page: height tiles (about 12
  raw-pointer sites, docs/015 reserve) and the paint tile pager (docs/015 O9), plus a tiled optimizer copy to
  defuse HS-1. That is a large patch set with no measured need; it stays a reserve. Stand-ins do not depend on it.
- **Relation to HS-1 in one line:** stand-ins make the small live terrain (switch, 2048 m) look complete, which
  is what lets switch mode avoid HS-1 entirely; in window and block mode HS-1 is unchanged.

## 6. Packages

Effort is wall-clock for Claude with agents and Rodney's help. Game jobs are listed separately; every job runs on
our generated test worlds only, one at a time, on the Apex + bridge baseline.

| Id | Work | Effort | Confidence | Depends on |
|---|---|---|---|---|
| FT-0 | Static closure: which field sets the scene word `+0x54 = 0x40000000` (G-470); the France backdrop's anchor (G-471); physics and culling on create | 1-1.5 h | **done 2026-11-26** (§1.4); message `0x04878BC4` not named, G-472 left to G1 | - |
| FT-1 | Writer: RCOL (MODL, MLOD, VRTF, VBUF, IBUF, MATD), OBJK / VPXY, OBJD clone, DDS BC1 encoder, package writer; round-trip self-check against EA's model | 3-4 h | **built 2026-11-26** (§2.5); BC3 normal maps move to FT-4 | FT-0 |
| FT-2 | Mesh bake: grid, 4 m edge strip, skirts, normals, anchor-local coordinates; ring sets and decimation later | 2-3 h | **one-tile bake built 2026-11-26** (§2.5); rings / decimation about 1 h more | heights reader (built) |
| FT-3 | Albedo bake: paint composite, roads, water tint, lot footprints v1 (imposter mean colour); per-ring sizes | 4-6 h | medium | readers (built), terrain layer images from the player's packages |
| FT-4 | Normal map bake (R1) | 0.5-1 h | high | FT-2 |
| FT-5 | Lot blocks from lot footprints and imposter heights; v2 top-down imposter raster (later) | 1-2 h (v2 +2-3 h) | medium | FT-3 |
| FT-6 | Runtime: atlas script half creates one object per stand-in at world load in switch mode (manifest neighbours), anchored inside the world; destroy before any save and rebuild after (docs/029 save path); off by default (`[Standins] On=0`); log lines and a self-check | 2-3 h | medium | FT-1, docs/029 save guard |
| FT-7 | Fog: `[Rings] Fog` start / end from the stand-in reach | 0.5 h | high | docs/029 |
| FT-8 | Window mode: bake or skip unused EA terrain under the stand-ins, slide-time swap, read-ahead | 2-3 h | medium | docs/022 §8 window built |
| AP-1 | Apex proposal (fallback 2) with screenshots, only if G1 fails on both (a) and fallback 1 | 1 h our side | - | G1 |

Build total without AP-1: about 16-24 h (FT-0..FT-8, v1 lots). Switch-mode subset (FT-0..FT-7): about 14-21 h.

Game jobs (one at a time, about 8-15 min each):

| Job | Checks | Kill line |
|---|---|---|
| G1 look smoke | first form (queue `atlas-ft-g1-1126`, dry-run, s3 branch `feature/atlas-ft-g1-1126`): one stand-in east of the generated 2048 m test world, five poses with screenshots, place / clear lines. Full form later: 8 R1 + 16 R2 stand-ins; screenshots at max zoom toward each edge and at low pitch, day and night; atlas log `standin created n=24`; distant-terrain shader on or off (Apex frame capture names the shader if the developer tools are on) | nothing drawn past the edge, or a crash at create |
| G2 seam | camera along all four edges and a corner at three distances; skirts; LOD movement of the edge chunks | visible gaps or z-fighting that the skirt and offset do not fix |
| G3 memory | `[MemDiag]` largest free block with and without the set (two jobs, 10 min each) | > 50 MB in-process for the default set |
| G4 save | save with stand-ins live; census of the `.nhd` shows no stand-in object; reload without Atlas | any stand-in in the save |
| G5 switch | cross to a neighbour region; old set gone, new set built inside the loading screen | leftover objects or > 5 s added to the load |

6-7 jobs, about 1.5-2 h of game time. G1 first: it decides fallback 1 or AP-1.

## 7. Corrections owed

- **docs/037 HS-6 / V-037-2 / U2:** the scene quadtree Y range (512) is a start value. Insert `0x7062C0` grows it
  to each object's Y bounds (`0x705630`); x / z outside the box are clamped into the edge cells (`0x705670`), not
  dropped. The world rule "max height plus tallest object below Y" is not needed for correctness; at most it keeps
  the start box tight [verified].
- **docs/019 §T.3 and docs/029 C-029-6:** the Apex bridge is stock DXVK, not a path tracer (§1.3). EA's fog shaders
  run as written; C-029-6 becomes [inferred yes], closed by G1's screenshots.
- **docs/019 §3 (b) row:** "a baked mesh per neighbour region, placed outside the bounds as a distant-terrain
  object" becomes "anchored inside the bounds, geometry outside", and "distant terrain objects [community]" is now
  [verified] (§1.1). Its "2-6 MB per region" proxy estimate stands for R1 at high detail; default R1 is about
  1-1.3 MB, R2 0.2 MB (§4).

## 8. Claims

| Id | Claim | Tag | Evidence |
|---|---|---|---|
| V-041-1 | EA ships distant-terrain objects: base `0x4C9` (MODL `0x73E4AD`), EP1 `0x9898AB`/`AC`/`AD`, and one or more per later EP | verified | name maps and OBJD / VPXY / MODL in the base and EP1 packages |
| V-041-2 | Their models extend about 2-3.4 km from the object origin (base 4.5 x 4.5 km, 546 m tall; France 4.2 x 4.1 km) and have one visible LOD from 0 to `FLT_MAX` with no fade | verified values; field meanings community | MODL bytes |
| V-041-3 | France (2048 m) places one `0x9898AC` object in a lot object list; Sunset Valley places none | verified | world file scan |
| V-041-4 | `0x68E620` maps shader `Phong` to `DistantTerrain` and adds `IsDistantTerrain` for a model's LOD | verified | capstone |
| V-041-5 | Message `0x0DCCD255` (case `0x7043CA`) attaches that fix-up to a scene object by id via `0x6FF960`; its sender `0x949EA0` sends it when the object's `+0x54` equals `0x40000000` | verified | capstone |
| V-041-6 | Scene quadtree defaults x / z 2048, y +-512, depth 6 (`0xEC9CD0`); insert clamps x / z to edge cells and grows the y range | verified | capstone `0x7057B0`, `0x705670`, `0x705520`, `0x705630`, `0x7062C0` |
| V-041-7 | An object whose bounds cover the box lands in level 0 | verified arithmetic on `0x705520` | - |
| V-041-8 | The Apex bridge draws through stock DXVK (`useVanillaDxvk`), not the Remix renderer | verified | Apex docs at `9056462` |
| V-041-9 | Sunset Valley's 92 lot imposter models: median ~1.7k triangles, 9.7 MB of models | verified | world file |
| I-041-1 | An anchor inside the world with geometry outside works for our objects as for EA's | inferred | G1 |
| I-041-2 | The `+0x54` word comes from the OBJK visibility byte (2 = `VisibleAsDistantTerrain`) | inferred link, strong (was: from a catalog flag) | §1.4: `0x94C980` switch on record byte `+0x3C`, value census |
| I-041-3 | A stand-in in the root node is culled by its own bounds | inferred | G1 (a stand-in behind the camera is not drawn: frame capture) |
| I-041-4 | EA fog applies to the `DistantTerrain` and `Phong` object shaders on the bridge | inferred | G1 |
| I-041-5 | In-process memory per stand-in on the bridge is below the §4 table | inferred | G3 |
| I-041-6 | 4 m edge strip + 30 m skirt + 0.2-0.5 m drop hides seam cracks against EA's edge chunk LOD | inferred | G2 |
| V-041-10 | `0x94C980` sets `+0x54` from record byte `+0x3C`: 0 -> 0, 1 -> `0x80000000`, 2 -> `0x40000000`; every EA distant-terrain OBJK has visibility 2 | verified | capstone, OBJK census |
| V-041-11 | `0x94E120`: a distant-terrain object outside the world bounds (`0x80F950`) gets no physics; inside, a physics name with "hill" or "terrain" gets none, otherwise a body from its bounds | verified | capstone |
| V-041-12 | France's backdrop anchor is (1000, 0, 1012), inside its world | verified | world file |
| V-041-13 | `tools/standin-bake.ts` reproduces EA's distant-terrain MODL RCOL (19 chunks), VPXY and OBJK byte for byte and decodes EA's vertex and index buffers in range | verified | self-check, 73 checks on Steam 1.67 data |
| V-041-14 | EA's distant-terrain vertex layout: short4 position / w, colour normal (B = z, G = y, R = x), short2 uv x `UVScales[0]`, colour tangent, second uv | verified on data; usage names community | decode + normal correlation 0.99 |
| I-041-7 | An object without a Physics component gets no physics body wherever its anchor is | inferred | G1 (no collider: camera and Sims unaffected) |
| I-041-8 | The game draws an object from our writer (same layout as EA's, our values) | inferred | G1 |

## 9. Open

1. Closed 2026-11-26: G-470 (OBJK visibility byte 2) and G-471 (France anchor inside), §1.4.
2. Meaning of message `0x04878BC4` sent before the fix-up (not needed for the path).
3. Whether the script create path refuses or moves an object placed outside the world (not read; G1 logs where it
   ends, G-472).
4. Whether CAW-saved region files carry lot imposters (if not, lot blocks take type colours).
5. EA 1.69 sites of §1.1 (the EA app laptop is correctness only; not checked).

## 10. Method

Capstone linear disassembly of `.text` around string and constant references (`DistantTerrain`,
`IsDistantTerrain`, `DistantTerrainFixupLOD`, `Renderer/DistantTerrainFixupLOD`, `SceneQuadTree`, `Terrain/Skirt`),
`E8` / `E9` call-target scans, absolute-pointer scans for vtables; a DBPF v2 index reader with zlib and RefPack
decompression, an RCOL chunk walker (MODL, MLOD, MATD with FNV-32 lower-case name hashes matched against the exe's
own strings) and a name-map scan over all installed packages; reads of copies of two EA world files. Scratch
scripts are not committed. No game run, no Ghidra.
