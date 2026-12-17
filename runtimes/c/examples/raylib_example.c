/* Plays an Osteon2D skeleton in a raylib window. Keys: 1 = "test", 2 = "wave" (crossfades), space = pause.
 * The left mouse button drags the camera, the wheel zooms (the skeleton is drawn inside BeginMode2D).
 *   raylib_example [skeleton.json atlas.atlas]     (default: the test character in runtimes/tests/picture_rig)
 * Build (Visual Studio prompt, raylib package unpacked in raylib):
 *   cl /O2 /I raylib\include raylib_example.c /link /LIBPATH:raylib\lib raylibdll.lib     (then copy raylib.dll next to the exe)
 * gcc:  gcc -O2 raylib_example.c -lraylib -lm  (plus -lGL -lpthread -ldl on Linux) */
#define OSTEON_IMPLEMENTATION
#include "../osteon.h"
#define OSTEON_RAYLIB_IMPLEMENTATION
#include "../osteon_raylib.h"

int main(int argc, char** argv) {
    const char* json = argc > 2 ? argv[1] : "../../tests/picture_rig/rig.json";
    const char* atlas_path = argc > 2 ? argv[2] : "../../tests/picture_rig/rig.atlas";
    char err[256];
    osteon_skeleton_data* data = osteon_skeleton_data_load_file(json, err, sizeof err);
    osteon_atlas* atlas = osteon_atlas_load_file(atlas_path);
    osteon_skeleton* sk;
    osteon_animation_state* state;
    osteon_mesh_builder* mesh;
    Camera2D camera = { 0 };
    Color background = { 40, 44, 52, 255 };
    int paused = 0;
    if (!data || !atlas) { TraceLog(LOG_ERROR, "cannot load the skeleton: %s", data ? atlas_path : err); return 1; }

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
    InitWindow(800, 600, "Osteon2D + raylib");
    osteon_raylib_load_atlas_textures(atlas);
    sk = osteon_skeleton_create(data);
    state = osteon_animation_state_create(data);
    osteon_animation_state_set_mix(state, "test", "wave", 0.3f);
    osteon_animation_state_set_animation_by_name(state, 0, data->animations_count ? data->animations[0].name : "", 1);
    mesh = osteon_mesh_builder_create(atlas);
    camera.zoom = 1;

    while (!WindowShouldClose()) {
        if (IsKeyPressed(KEY_ONE)) osteon_animation_state_set_animation_by_name(state, 0, "test", 1);
        if (IsKeyPressed(KEY_TWO)) osteon_animation_state_set_animation_by_name(state, 0, "wave", 1);
        if (IsKeyPressed(KEY_SPACE)) paused = !paused;
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            Vector2 d = GetMouseDelta();
            camera.target.x -= d.x / camera.zoom;
            camera.target.y -= d.y / camera.zoom;
        }
        camera.zoom *= 1 + GetMouseWheelMove() * 0.1f;
        camera.offset.x = GetScreenWidth() / 2.0f;
        camera.offset.y = GetScreenHeight() * 0.8f;

        osteon_animation_state_update(state, paused ? 0 : GetFrameTime());
        osteon_skeleton_set_to_setup_pose(sk);
        osteon_animation_state_apply(state, sk);
        osteon_skeleton_update_world_transform(sk);
        osteon_mesh_builder_build(mesh, sk);

        BeginDrawing();
        ClearBackground(background);
        BeginMode2D(camera);
        osteon_raylib_draw(mesh, 0, 0, 1, 1); /* the skeleton's origin at the camera target */
        EndMode2D();
        DrawText("1 / 2: animation   space: pause   drag / wheel: camera", 10, 10, 18, RAYWHITE);
        EndDrawing();
    }

    osteon_mesh_builder_free(mesh);
    osteon_animation_state_free(state);
    osteon_skeleton_free(sk);
    osteon_raylib_free_atlas_textures(atlas);
    osteon_atlas_free(atlas);
    osteon_skeleton_data_free(data);
    CloseWindow();
    return 0;
}
