# Osteon2D runtimes

**Step-by-step instructions: [runtime user guide](../docs/runtimes/USER_GUIDE.md)** (exporting, installing, scripting, bone followers, troubleshooting).

Runtimes play animations made in Osteon2D inside a game engine, a web page or a C / C++ program. They read the **Spine 4.2 JSON** that Osteon2D exports (File > Export > JSON), or the `.osteon` project file directly, together with the **libGDX-style `.atlas`** and page PNGs written by Osteon2D's Texture Packer.

| Engine | Folder | Language | Status |
|---|---|---|---|
| Unity 2021.3+ | [`unity/com.osteon2d.runtime`](unity/com.osteon2d.runtime) | C# (Unity package) | Core verified against the editor engine; Unity layer type-checked, **not yet run inside Unity** |
| Godot 4.3+ | [`godot`](godot) | GDScript (addon) | Core verified headless in Godot 4.7; sprite node renders correctly in a real window |
| Web browsers | [`web`](web) | JavaScript (ES module, WebGL) | Core verified in Node; renderer checked picture by picture in Edge |
| PixiJS 8 | [`web/osteon-pixi.js`](web/osteon-pixi.js) | JavaScript (Pixi `Container`, WebGL and WebGPU) | Same core; pictures checked in Edge with both Pixi renderers |
| Phaser 3.60+ | [`web/osteon-phaser.js`](web/osteon-phaser.js) | JavaScript (loader + game object, WebGL) | Same core and WebGL renderer; pictures checked in Edge |
| C / C++ (any engine) | [`c/osteon.h`](c) | C99 single header | Core verified against the editor engine (gcc, MSVC, as C and C++) |
| SDL3 / SDL2 | [`c/osteon_sdl.h`](c/osteon_sdl.h) | C (`SDL_RenderGeometry`) | SDL3 pictures checked on Direct3D 11/12, OpenGL, Vulkan, SDL GPU; SDL2 not compiled yet |
| raylib 5+ | [`c/osteon_raylib.h`](c/osteon_raylib.h) | C (rlgl) | Pictures checked with raylib 6.2 |

All the runtimes were **written independently for Osteon2D** from the public documentation of the JSON and atlas formats. They contain no Esoteric Software code and do not use the Spine Runtimes.

## What they can do

| Feature | Unity | Godot | Web | C / C++ |
|---|:-:|:-:|:-:|:-:|
| Spine 4.x JSON / `.osteon` loading, libGDX atlas (incl. rotated regions) | yes | yes | yes | yes |
| Bones with all five inherit modes, applied pose, constraint ordering | yes | yes | yes | yes |
| IK (one and two bone, softness, stretch, compress), transform constraints | yes | yes | yes | yes |
| Region, mesh, linked mesh, weighted meshes, deform (FFD) | yes | yes | yes | yes |
| Skins (incl. skin-required bones and constraints) | yes | yes | yes | yes |
| Slot colours and attachment switching, draw order, sequences | yes | yes | yes | yes |
| Animation tracks, queueing, crossfade mixing (default and per pair) | yes | yes | yes | yes |
| 1D blends, bone masks, additive tracks, fade out | yes | yes | yes | yes |
| State machines made in the editor (`.states.json`) | yes | yes | yes | yes |
| Events (int, float, string) with callbacks / signals | yes | yes | yes (`onEvent`) | yes (`on_event`) |
| "Animation finished" callback | yes | yes | yes (`onComplete`) | yes (`on_complete`) |
| Physics constraints | yes | yes | yes | yes |
| Ragdoll made in the editor (`.ragdoll.json`): fall, limp parts, hits, get up | yes (2D colliders) | yes (2D physics bodies) | yes (planes, boxes, circles or your own function) | yes (planes, boxes, circles or your own function) |
| Clipping | yes | yes | yes | yes |
| Blend modes (normal, additive, multiply, screen) | yes (all four) | yes (screen drawn as additive) | yes (all four) | yes (all four) |
| Tint black (two colour) | yes (shader `Osteon2D/Tint Black`) | not yet | not yet | not yet |
| Bone follower | yes | yes | bone positions via `player.skeleton.bones` | bone positions via `sk->bones` |
| Editor preview (animates in the editor) | yes | yes | the web player page | — |
| Flip, time scale, update modes (update, late, fixed, manual) | yes | yes | time scale, manual `update(dt)` | flip (`scale_x`), time scale, manual update |
| Path constraints, slider constraints, Spine 4.3 transform property links | not yet | not yet | not yet | not yet |
| UI (Canvas) rendering, Timeline / Mecanim integration | not yet | not yet | — | — |
| Binary `.skel` loading | not yet (the editor exports `.skel`, see below) | not yet | not yet | not yet |

## How they were verified

`tools/golden_dump.cpp` (target `osteon_golden`) dumps bone matrices, draw order, slot colours and world vertices from the C++ editor engine for a set of animations, times, skins and crossfades. The runtimes are compared against that data:

| Check | Command | Result |
|---|---|---|
| C# core vs C++ engine | `runtimes\tests\run_core_test.bat` | 1696 checks, 0 mismatches on the sample rig; also 19 242 and 15 022 checks, 0 mismatches, on the CyberCoat project (meshes, weights, deform, IK, events, clipping, 4 skins, crossfades) |
| GDScript core vs C++ engine | `runtimes\tests\run_godot_test.bat <godot console exe>` | the same suites, 0 mismatches (Godot 4.7.2 headless) |
| JavaScript core vs C++ engine | `node runtimes\web\tests\test_core.mjs <skeleton> <golden.json>` | the same suites, 0 mismatches (Node 26) |
| Motion: crossfade chains, masks, additive, blends, physics, state machines | part of `check_runtimes.ps1` (`runtimes/tests/motion_rig`) | every runtime plays 50 scenarios frame by frame like the C++ engine: 92 090 to 115 226 checks each, 0 mismatches |
| Ragdoll: falls, throws, hits, limp parts, muscles, getting up | part of `check_runtimes.ps1` (`runtimes/tests/motion_rig/ragdoll_scripts.json`) | every runtime plays 15 scenarios frame by frame like the C++ engine: 176 484 to 316 678 checks each, 0 mismatches |
| Unity layer | `runtimes\tests\run_unity_compile_check.bat` | compiles against stand-ins for the Unity APIs it uses. This catches type errors only. |
| Everything at once | `runtimes\tests\check_runtimes.ps1 -Godot <godot console exe>` | rebuilds the reference poses from the current engine for three rigs (the sample rig, `samples/spine_check/rich.json` and the picture test character), runs the C#, JavaScript and GDScript checks on each, then the picture checks below |
| Pictures: Godot vs editor | part of `check_runtimes.ps1` (needs a graphics card) | `Osteon.exe --render` and the Godot runtime draw the same 6 frames of `runtimes/tests/picture_rig` (regions, a weighted mesh, IK, tint, image swaps, a draw-order change); at most 0.5% of the solid pixels and 1% of the covered area may differ. Measured: 0.11–0.32% and 0.02–0.05% |
| C core vs C++ engine | part of `check_runtimes.ps1` (compiles `c/tests/test_core.c` with Visual Studio's `cl`) | the same suites, 0 mismatches; also clean with gcc `-std=c99 -pedantic` and as C++ |
| Pictures: SDL3 and raylib vs editor | part of `check_runtimes.ps1` when the SDL3 / raylib Windows development packages are unpacked (`-SdlDir`, `-RaylibDir`, or `build\deps`) | the same 6 frames and limits. SDL 3.4.22: 0.12–0.41% and 0.20–0.26%, identical on direct3d11, direct3d12, opengl, vulkan and gpu; raylib 6.2: 0.16–0.43% and 0.28–0.41% |
| Pictures: web vs editor | part of `check_runtimes.ps1` (uses Edge or Chrome without a window; `-Browser` picks one) | the same 6 frames drawn by the WebGL renderer (`web/tests/picture_test.html`), the same limits. Measured: 0.12–0.41% and 0.20–0.26%. The same frames drawn through PixiJS 8.23 (`&engine=pixi`, WebGL; `&gpu=1` for WebGPU, checked by hand) and Phaser 3.90 (`&engine=phaser`) give the same numbers; `-WebEngines` picks which run (default all three; Pixi and Phaser load from the jsDelivr CDN). Open the page in a browser to see the editor picture, the web picture and the difference side by side |

On every push GitHub runs the pose checks for all three runtimes (Godot 4.3, Node) (`.github/workflows/build.yml`); GitHub's servers have no graphics card, so the picture check runs on a desktop. The test character is made by `tools/make_picture_rig.py`.

`Osteon.exe --render <skeleton> <animation|-> <time> <out.png> [boxW boxH]` renders one frame exactly like the editor's export, without opening a window, and exits with 0 (on failure the reason is in `<out.png>.log`).

What is **not** verified: the Unity package has not been opened in Unity yet (no Unity install was available), so the shader, importer and MeshRenderer wiring are untested in the real editor. Please report problems.

## Binary `.skel` export (experimental)

File > Export > Binary writes a compact `.skel` (a 4.2 style layout: big-endian numbers, variable length integers, shared string table, flags bytes) next to the JSON option. Typical size is a quarter of the JSON (the sample rig: 7.8 KB JSON, 2.0 KB binary).

How far to trust it: the writer and a matching reader (`src/engine/SkeletonBinary.cpp`) are covered by round-trip tests (every attachment type, weighted meshes, deform, all timeline kinds with Bezier and stepped curves, constraints, skins, events, draw order, sequences, physics) and by a fuzz test of the reader. The layout was written from the public description of the binary format and the 4.2 arrangement as far as it is documented, and **it has not been loaded by Esoteric's own runtimes or editor**, so treat compatibility with them as unverified. Osteon2D's Unity and Godot runtimes do not read `.skel` yet; use the JSON for them.

Left out of the file (a warning is shown in the status bar): slider constraints (Spine 4.3 only) and the property links of 4.3 transform constraints (the same-channel copy is written instead). Colours are stored as bytes, as in the real format.

## Unity quick start

1. Package Manager > + > **Add package from git URL** > `https://github.com/Divyash93/Osteon2D.git?path=runtimes/unity/com.osteon2d.runtime#v0.3.3` (or **Add package from tarball** with `com.osteon2d.runtime-<version>.tgz` from the [Releases page](https://github.com/Divyash93/Osteon2D/releases)). Samples > Basic has a ready character.
2. Export from Osteon2D: File > Export > JSON, and File > Texture Packer (writes `name.atlas` + PNG pages). Put the files in one folder of your project.
3. Select the skeleton file in the Project window: right click > Create > Osteon2D > Skeleton Data From Selection.
4. GameObject > Osteon2D > Skeleton Animation, assign the data asset and an animation name. Press Play.

```csharp
var anim = GetComponent<OsteonSkeletonAnimation>();
anim.State.SetMix("Run", "Jump", 0.1f);
anim.Play("Run");                                   // track 0, looping
anim.State.AddAnimation(0, "Idle", true, 0);        // queued
anim.AnimationEvent += (track, e) => Debug.Log(e.name + " " + e.intValue);
anim.SetSkin("Viper");
```

Add `OsteonBoneFollower` to any object to attach it to a bone.

## Godot quick start

1. Unzip `Osteon2D-Godot-<version>.zip` from the [Releases page](https://github.com/Divyash93/Osteon2D/releases) into your project (it holds `addons/osteon2d`) and enable the plugin (optional: the nodes register themselves).
2. Put the exported JSON (or `.osteon`), `.atlas` and page PNGs in your project.
3. Add an **Osteon2DSprite** node, set `skeleton_path` and `atlas_path`, pick a `skin` and an `animation`.
4. For exported games, add `*.osteon, *.json, *.atlas` to Project > Export > Resources > "Filters to export non-resource files".

```gdscript
$Osteon2DSprite.play("Run")
$Osteon2DSprite.add_animation("Idle", true)
$Osteon2DSprite.set_mix("Run", "Jump", 0.1)
$Osteon2DSprite.animation_event.connect(func(track, name, i, f, s): print(name))
$Osteon2DSprite.set_skin("Viper")
```

Add an **Osteon2DBoneFollower** node, assign the sprite and a bone name, to attach nodes to a bone.

## Web quick start

**No code at all:** File > Export > **HTML** writes one `.html` file with the player, the skeleton and its packed images inside. Double-click it to play the animation in a browser, send it to someone, or upload it to any website; it needs no other files and no server. Options: the starting animation, loop, a controls bar (animation and skin pickers, play / pause) and the background (a colour, or transparent for putting it in an `<iframe>`). Scripts in the page can reach the player as `window.osteonPlayer`.

**In your own site:**

1. Export from Osteon2D: File > Export > JSON, and File > Texture Packer (`name.atlas` + PNG pages). Put them next to your page.
2. Copy `runtimes/web/osteon.js` and `osteon-webgl.js` into your site. They are ES modules with no dependencies and no build step.
3. Serve the folder over http(s) (browsers do not load modules from `file://`; for a quick test run `python -m http.server` in the folder).

```html
<canvas id="hero" style="width:400px;height:400px"></canvas>
<script type="module">
  import { Player } from "./osteon-webgl.js";
  const player = await Player.load(document.getElementById("hero"),
      { skeleton: "hero.json", atlas: "hero.atlas", animation: "Idle", background: "transparent" });
  player.setAnimation("Run");                 // crossfades (mix option, default 0.2 s)
  player.state.addAnimationByName(0, "Idle", true, 0);
  player.onEvent = (name, e) => console.log(name, e.intValue);
  player.setSkin("Viper");
  player.speed = 1.5; player.paused = false;
</script>
```

**Web player:** `runtimes/web/player.html` plays any exported skeleton: drop the `.json`, `.atlas` and PNGs on it, or link to it with `player.html?skeleton=hero.json&atlas=hero.atlas&animation=Run&bg=dark`. It has animation and skin pickers, play/pause (space), a time slider, speed, backgrounds and an event log.

**PixiJS and Phaser:** `osteon-pixi.js` (a Pixi 8 `Container`) and `osteon-phaser.js` (`this.load.osteon` / `this.add.osteon` for Phaser 3) are described in [`web/README.md`](web/README.md); `web/examples/pixi.html` and `web/examples/phaser.html` are working scenes.

Without WebGL (or in Node), use `osteon.js` alone: `SkeletonData.fromJson`, `Skeleton`, `AnimationState`, and `MeshBuilder.build(skeleton)` gives triangles, UVs and colours for any renderer.

## C / C++ quick start

Copy `runtimes/c/osteon.h` (plus `osteon_sdl.h` or `osteon_raylib.h`) into your project, define `OSTEON_IMPLEMENTATION` (and `OSTEON_SDL_IMPLEMENTATION` / `OSTEON_RAYLIB_IMPLEMENTATION`) in one file, and follow [`c/README.md`](c/README.md). `c/examples` has a complete SDL3 and raylib program. With another renderer, `osteon.h` alone gives triangles, UVs and colours per atlas page and blend mode.

## State machines, layers, blends and physics

All the runtimes play the `<name>.states.json` the editor writes, 1D blends, masked and additive tracks, and physics constraints. Code for each engine is in the [runtime user guide](../docs/runtimes/USER_GUIDE.md#state-machines).

## Hitboxes and hurtboxes

A box is a bounding box attachment. Its kind is its name prefix, on the attachment name first, then the slot name (any case): `hit_` deals damage, `hurt_` takes damage, `push_` keeps bodies apart. The editor colours them red (`ff3333ff`), blue (`3399ffff`) and yellow (`ffcc33ff`); the colour is exported as nonessential data, so read the kind from the name. A box is active while its slot shows it, so animations turn hitboxes on and off with attachment keys. Each runtime returns the boxes the current pose shows, in skeleton world space, and has a separating axis overlap test (exact for convex polygons):

```js
// Web (osteon.js): after skeleton.updateWorldTransform()
import { overlaps } from "./osteon.js";
for (const hit of attacker.getBoxes("hit_"))          // {name, slot, kind: "hit", polygon: [x, y, ...]}
  for (const hurt of defender.getBoxes("hurt_"))
    if (overlaps(hit.polygon, hurt.polygon)) onHit(hit.name, hurt.name);
```

- **Godot**: `OsteonBoxes.get_boxes(sprite.skeleton, "hit_")` returns dictionaries `{name, slot, kind, polygon}`; `OsteonBoxes.to_global_polygon(sprite, polygon)` moves a polygon to canvas space (flips included); `OsteonBoxes.overlaps(a, b)`.
- **Unity**: `Boxes.GetBoxes(skeleton, "hit_")` and `Boxes.Overlaps(a, b)` in the core; `skeletonAnimation.GetWorldBoxes("hit_")` gives the polygons in Unity world space, and `OsteonHitboxes.Hits(a, "hit_", b, "hurt_")` tests two characters.
- **C**: `osteon_skeleton_slot_box(sk, slot)` gives a slot's box kind (`OSTEON_BOX_HIT`, ...) or -1, `osteon_skeleton_box_vertices()` its world polygon, and `osteon_polygons_overlap()` the test.

Tests: `node runtimes/web/tests/test_boxes.mjs`, `runtimes/godot/tests/test_boxes.gd`, `runtimes/tests/BoxesTest.cs` and `runtimes/c/tests/test_boxes.c`, all on `runtimes/tests/boxes/rig.json`.

## Licence

The runtimes are part of Osteon2D and are covered by the [Osteon 2D Community License (OCL) 1.0](../LICENSE), a copy of which ships inside each runtime folder. You may include them in games you sell; you may not sell the runtimes themselves. "Spine" is a trademark of Esoteric Software LLC; Osteon2D is not affiliated with it.
