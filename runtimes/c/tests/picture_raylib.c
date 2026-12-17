/* Draws a frame with osteon_raylib.h into a render texture and compares it with the editor's picture.
 *   picture_raylib <rig.json> <rig.atlas> <anim|-> <t> <editor.png> <out.png> [box_w box_h] */
#define OSTEON_IMPLEMENTATION
#include "../osteon.h"
#define OSTEON_RAYLIB_IMPLEMENTATION
#include "../osteon_raylib.h"
#include "picture_common.h"

int main(int argc, char** argv) {
    pic_setup p;
    RenderTexture2D target;
    Image shot, editor;
    char label[128];
    int ok;
    if (argc < 7) { printf("usage: picture_raylib <rig.json> <rig.atlas> <anim|-> <t> <editor.png> <out.png> [box_w box_h]\n"); return 2; }
    memset(&p, 0, sizeof p);
    if (!pic_prepare(&p, argv[1], argv[2], argv[3], (float)atof(argv[4]), argc > 8 ? (float)atof(argv[7]) : 400, argc > 8 ? (float)atof(argv[8]) : 400)) return 1;
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(p.w, p.h, "osteon picture");
    if (!IsWindowReady()) { printf("PICTURE FAIL no window\n"); return 1; }
    if (!osteon_raylib_load_atlas_textures(p.atlas)) { printf("PICTURE FAIL atlas pages\n"); return 1; }
    target = LoadRenderTexture(p.w, p.h);

    BeginTextureMode(target);
    ClearBackground(BLANK);
    osteon_raylib_draw(p.mesh, pic_origin_x(&p), pic_origin_y(&p), p.k, p.k);
    EndTextureMode();

    shot = LoadImageFromTexture(target.texture);
    ImageFlipVertical(&shot); /* render textures come back bottom-up */
    ImageFormat(&shot, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    ExportImage(shot, argv[6]);
    editor = LoadImage(argv[5]);
    if (!editor.data) { printf("PICTURE FAIL cannot load %s\n", argv[5]); return 1; }
    ImageFormat(&editor, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    snprintf(label, sizeof label, "%s:%s (raylib %s)", argv[3], argv[4], RAYLIB_VERSION);
    ok = pic_compare(label, (const unsigned char*)editor.data, editor.width, editor.height, (const unsigned char*)shot.data, shot.width, shot.height);

    UnloadImage(shot); UnloadImage(editor);
    UnloadRenderTexture(target);
    osteon_raylib_free_atlas_textures(p.atlas);
    CloseWindow();
    pic_free(&p);
    return ok ? 0 : 1;
}
