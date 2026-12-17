/* Plays an Osteon2D skeleton in an SDL3 window. Keys: 1 = "test", 2 = "wave" (crossfades), space = pause.
 *   sdl3_example [skeleton.json atlas.atlas]     (default: the test character in runtimes/tests/picture_rig)
 * Build (Visual Studio prompt, SDL3 dev package unpacked in SDL3):
 *   cl /O2 /I SDL3\include sdl3_example.c /link /LIBPATH:SDL3\lib\x64 SDL3.lib     (then copy SDL3.dll next to the exe)
 * gcc / clang:  cc -O2 sdl3_example.c $(pkg-config --cflags --libs sdl3) -lm */
#define OSTEON_IMPLEMENTATION
#include "../osteon.h"
#define OSTEON_SDL_IMPLEMENTATION
#include "../osteon_sdl.h"
#include <SDL3/SDL_main.h>

static void on_event(osteon_animation_state* state, int track, const osteon_event* e, void* user) {
    (void)state; (void)user;
    SDL_Log("event %s on track %d (int %d)", e->name, track, e->int_value);
}

int main(int argc, char** argv) {
    const char* json = argc > 2 ? argv[1] : "../../tests/picture_rig/rig.json";
    const char* atlas_path = argc > 2 ? argv[2] : "../../tests/picture_rig/rig.atlas";
    char err[256];
    SDL_Window* window;
    SDL_Renderer* renderer;
    osteon_skeleton_data* data;
    osteon_atlas* atlas;
    osteon_skeleton* sk;
    osteon_animation_state* state;
    osteon_mesh_builder* mesh;
    osteon_sdl_renderer* draw;
    Uint64 last;
    int running = 1, paused = 0;

    data = osteon_skeleton_data_load_file(json, err, sizeof err);
    atlas = osteon_atlas_load_file(atlas_path);
    if (!data || !atlas) { SDL_Log("cannot load the skeleton: %s", data ? atlas_path : err); return 1; }
    if (!SDL_Init(SDL_INIT_VIDEO)) return 1;
    if (!SDL_CreateWindowAndRenderer("Osteon2D + SDL3", 800, 600, SDL_WINDOW_RESIZABLE, &window, &renderer)) return 1;
    SDL_SetRenderVSync(renderer, 1);
    osteon_sdl_load_atlas_textures(renderer, atlas);

    sk = osteon_skeleton_create(data);
    state = osteon_animation_state_create(data);
    state->on_event = on_event;
    osteon_animation_state_set_mix(state, "test", "wave", 0.3f);
    osteon_animation_state_set_animation_by_name(state, 0, data->animations_count ? data->animations[0].name : "", 1);
    mesh = osteon_mesh_builder_create(atlas);
    draw = osteon_sdl_renderer_create(renderer);

    last = SDL_GetTicksNS();
    while (running) {
        SDL_Event ev;
        Uint64 now = SDL_GetTicksNS();
        float dt = (float)(now - last) / 1e9f;
        int w, h;
        last = now;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) running = 0;
            if (ev.type == SDL_EVENT_KEY_DOWN) {
                if (ev.key.key == SDLK_1) osteon_animation_state_set_animation_by_name(state, 0, "test", 1);
                if (ev.key.key == SDLK_2) osteon_animation_state_set_animation_by_name(state, 0, "wave", 1);
                if (ev.key.key == SDLK_SPACE) paused = !paused;
                if (ev.key.key == SDLK_ESCAPE) running = 0;
            }
        }
        osteon_animation_state_update(state, paused ? 0 : dt);
        osteon_skeleton_set_to_setup_pose(sk);
        osteon_animation_state_apply(state, sk);
        osteon_skeleton_update_world_transform(sk);
        osteon_mesh_builder_build(mesh, sk);

        SDL_GetRenderOutputSize(renderer, &w, &h);
        SDL_SetRenderDrawColor(renderer, 40, 44, 52, 255);
        SDL_RenderClear(renderer);
        osteon_sdl_draw(draw, mesh, w / 2.0f, h * 0.8f, 1, 1); /* the skeleton's origin near the bottom middle */
        SDL_RenderPresent(renderer);
    }

    osteon_sdl_renderer_free(draw);
    osteon_mesh_builder_free(mesh);
    osteon_animation_state_free(state);
    osteon_skeleton_free(sk);
    osteon_sdl_free_atlas_textures(atlas);
    osteon_atlas_free(atlas);
    osteon_skeleton_data_free(data);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
