/* Draws a frame with osteon_sdl.h (SDL3) into a render target and compares it with the editor's picture.
 *   picture_sdl <rig.json> <rig.atlas> <anim|-> <t> <editor.png> <out.png> [box_w box_h]
 * The SDL render driver can be picked with the SDL_RENDER_DRIVER environment variable (direct3d11, opengl, ...). */
#define OSTEON_IMPLEMENTATION
#include "../osteon.h"
#define OSTEON_SDL_IMPLEMENTATION
#include "../osteon_sdl.h"
#include "picture_common.h"

int main(int argc, char** argv) {
    pic_setup p;
    SDL_Window* window;
    SDL_Renderer* renderer;
    SDL_Texture* target;
    SDL_Surface *shot, *rgba, *editor, *editor_rgba;
    osteon_sdl_renderer* draw;
    char label[128];
    unsigned char *engine_px, *editor_px;
    int ok, y;
    if (argc < 7) { printf("usage: picture_sdl <rig.json> <rig.atlas> <anim|-> <t> <editor.png> <out.png> [box_w box_h]\n"); return 2; }
    memset(&p, 0, sizeof p);
    if (!pic_prepare(&p, argv[1], argv[2], argv[3], (float)atof(argv[4]), argc > 8 ? (float)atof(argv[7]) : 400, argc > 8 ? (float)atof(argv[8]) : 400)) return 1;
    if (!SDL_Init(SDL_INIT_VIDEO)) { printf("PICTURE FAIL SDL_Init: %s\n", SDL_GetError()); return 1; }
    window = SDL_CreateWindow("osteon picture", p.w, p.h, SDL_WINDOW_HIDDEN);
    renderer = window ? SDL_CreateRenderer(window, NULL) : NULL;
    if (!renderer) { printf("PICTURE FAIL renderer: %s\n", SDL_GetError()); return 1; }
    target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, p.w, p.h);
    if (!target) { printf("PICTURE FAIL render target: %s\n", SDL_GetError()); return 1; }
    if (!osteon_sdl_load_atlas_textures(renderer, p.atlas)) { printf("PICTURE FAIL atlas pages: %s\n", SDL_GetError()); return 1; }

    SDL_SetRenderTarget(renderer, target);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);
    draw = osteon_sdl_renderer_create(renderer);
    if (!osteon_sdl_draw(draw, p.mesh, pic_origin_x(&p), pic_origin_y(&p), p.k, p.k)) { printf("PICTURE FAIL draw: %s\n", SDL_GetError()); return 1; }
    shot = SDL_RenderReadPixels(renderer, NULL);
    rgba = shot ? SDL_ConvertSurface(shot, SDL_PIXELFORMAT_RGBA32) : NULL;
    if (!rgba) { printf("PICTURE FAIL read pixels: %s\n", SDL_GetError()); return 1; }
    SDL_SavePNG(rgba, argv[6]);

    editor = SDL_LoadPNG(argv[5]);
    editor_rgba = editor ? SDL_ConvertSurface(editor, SDL_PIXELFORMAT_RGBA32) : NULL;
    if (!editor_rgba) { printf("PICTURE FAIL cannot load %s: %s\n", argv[5], SDL_GetError()); return 1; }
    /* Tightly packed copies (surfaces may pad their rows). */
    engine_px = (unsigned char*)malloc((size_t)rgba->w * rgba->h * 4);
    editor_px = (unsigned char*)malloc((size_t)editor_rgba->w * editor_rgba->h * 4);
    for (y = 0; y < rgba->h; y++) memcpy(engine_px + (size_t)y * rgba->w * 4, (Uint8*)rgba->pixels + (size_t)y * rgba->pitch, (size_t)rgba->w * 4);
    for (y = 0; y < editor_rgba->h; y++)
        memcpy(editor_px + (size_t)y * editor_rgba->w * 4, (Uint8*)editor_rgba->pixels + (size_t)y * editor_rgba->pitch, (size_t)editor_rgba->w * 4);
    snprintf(label, sizeof label, "%s:%s (SDL %s)", argv[3], argv[4], SDL_GetRendererName(renderer));
    ok = pic_compare(label, editor_px, editor_rgba->w, editor_rgba->h, engine_px, rgba->w, rgba->h);

    free(engine_px); free(editor_px);
    SDL_DestroySurface(shot); SDL_DestroySurface(rgba); SDL_DestroySurface(editor); SDL_DestroySurface(editor_rgba);
    osteon_sdl_renderer_free(draw);
    osteon_sdl_free_atlas_textures(p.atlas);
    SDL_DestroyTexture(target);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    pic_free(&p);
    return ok ? 0 : 1;
}
