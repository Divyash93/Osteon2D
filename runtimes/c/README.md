# Osteon2D C / C++ runtime

Plays animations made in Osteon2D in C and C++ games. Three single-header files, nothing to build or link:

| File | What it is | Needs |
|---|---|---|
| [`osteon.h`](osteon.h) | The core: loads Spine 4.x JSON (File > Export > JSON) or `.osteon` projects and libGDX `.atlas` files, poses and animates skeletons, and turns them into triangle batches for any renderer | nothing (C99, or any C++ compiler) |
| [`osteon_sdl.h`](osteon_sdl.h) | Draws the batches with SDL's renderer (`SDL_RenderGeometry`) | SDL3, or SDL2 2.0.18+ (`#define OSTEON_SDL2`) |
| [`osteon_raylib.h`](osteon_raylib.h) | Draws the batches with raylib (through rlgl) | raylib 5.0+ |

Use them stb style: include them anywhere, and in **one** `.c` or `.cpp` file define the implementation first.

```c
#define OSTEON_IMPLEMENTATION
#include "osteon.h"
#define OSTEON_SDL_IMPLEMENTATION      /* or OSTEON_RAYLIB_IMPLEMENTATION + osteon_raylib.h */
#include "osteon_sdl.h"
```

Export from Osteon2D with File > Export > JSON and File > Texture Packer (`name.atlas` + PNG pages), and keep the pages next to the `.atlas`.

## SDL3

```c
osteon_skeleton_data* data = osteon_skeleton_data_load_file("hero.json", err, sizeof err);
osteon_atlas* atlas = osteon_atlas_load_file("hero.atlas");
osteon_sdl_load_atlas_textures(renderer, atlas);          /* SDL_LoadPNG (SDL 3.4+), or IMG_Load with OSTEON_SDL_IMAGE */
osteon_skeleton* sk = osteon_skeleton_create(data);
osteon_animation_state* state = osteon_animation_state_create(data);
osteon_animation_state_set_mix(state, "run", "jump", 0.1f);
osteon_animation_state_set_animation_by_name(state, 0, "run", 1);
osteon_mesh_builder* mesh = osteon_mesh_builder_create(atlas);
osteon_sdl_renderer* draw = osteon_sdl_renderer_create(renderer);

/* every frame */
osteon_animation_state_update(state, dt);
osteon_skeleton_set_to_setup_pose(sk);
osteon_animation_state_apply(state, sk);
osteon_skeleton_update_world_transform(sk);
osteon_mesh_builder_build(mesh, sk);
osteon_sdl_draw(draw, mesh, x, y, 1, 1);                   /* the skeleton's origin at (x, y) */
```

The SDL renderer must support custom blend modes: direct3d11, direct3d12, opengl, vulkan, metal and gpu do; the software renderer does not.

## raylib

```c
InitWindow(800, 600, "game");
osteon_raylib_load_atlas_textures(atlas);
...
BeginDrawing();
BeginMode2D(camera);                                       /* optional; any raylib transform applies */
osteon_raylib_draw(mesh, x, y, 1, 1);
EndMode2D();
EndDrawing();
```

## More of the API

```c
osteon_animation_state_add_animation_by_name(state, 0, "idle", 1, 0);   /* queued after the current one */
state->time_scale = 1.5f;
state->on_event = my_callback;                                         /* (state, track, event, user_data) */
state->user_data = my_game;
osteon_skeleton_set_skin_by_name(sk, "viper");
osteon_skeleton_set_slots_to_setup_pose(sk);                           /* after a skin change */
int hand = osteon_skeleton_data_find_bone(data, "hand");
float hx = sk->bones[hand].world_x, hy = sk->bones[hand].world_y;       /* bone follower; y up */
sk->scale_x = -1;                                                      /* flip */
```

`osteon.h` alone works with any other renderer (OpenGL, Vulkan, sokol, bgfx, a console SDK): `osteon_mesh_builder_build` fills `mesh->batches`, each with positions (y up), UVs (v down), per-vertex RGBA (not premultiplied), triangle indices, the atlas page and the blend mode. Set each `atlas->pages[i].renderer_object` to your texture. Draw premultiplied, like the editor: see `osteon_sdl.h` for the four blend modes.

Complete programs: [`examples/sdl3_example.c`](examples/sdl3_example.c) and [`examples/raylib_example.c`](examples/raylib_example.c) (build lines at the top of each).

Features are the same as the web runtime: bones with all inherit modes, IK, transform and physics constraints, ragdolls, region / mesh / linked / weighted meshes, deform, skins, slot colours, draw order, sequences, events, crossfades, 1D blends, bone masks, additive tracks, state machines, clipping and the four blend modes. Call `osteon_skeleton_update(sk, dt)` each frame to run physics. Not yet: tint black, path and slider constraints, binary `.skel`.

## How it was checked

`runtimes/tests/check_runtimes.ps1` runs both checks (it compiles the C programs with Visual Studio's `cl`):

- **Poses:** `tests/test_core.c` compares `osteon.h` with poses dumped from the editor's C++ engine on three rigs. Result: 1695, 360 and 1136 checks, 0 mismatches. `tests/test_motion.c` does the same for 50 scenarios of crossfades, masks, blends, physics and state machines: 94 073 checks, 0 mismatches, clean with AddressSanitizer. It also compiles warning-free with gcc (`-std=c99 -Wall -Wextra -pedantic`) and as C++.
- **Pictures:** `tests/picture_sdl.c` and `tests/picture_raylib.c` draw 6 frames of the test character and compare them with `Osteon.exe --render`. Limits: 0.5% of the solid pixels and 1% of the area may differ. Measured with SDL 3.4.22: 0.12–0.41% and 0.20–0.26%, with the same numbers on direct3d11, direct3d12, opengl, vulkan and gpu. Measured with raylib 6.2: 0.16–0.43% and 0.28–0.41%. The script finds the SDL3 and raylib development packages through `-SdlDir` / `-RaylibDir` or `build\deps`.
- **Not checked:** SDL2 (the code paths are there but have not been compiled), the additive, multiply and screen blend modes, and clipping in pictures (the test character uses none of them; the poses are checked), and Linux / macOS builds.

## Licence

Covered by the [Osteon 2D Community License (OCL) 1.0](LICENSE.txt). It was written for Osteon2D from the public description of the JSON and atlas formats and contains no Esoteric Software code.
