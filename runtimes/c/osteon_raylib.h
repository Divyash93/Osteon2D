/* osteon_raylib.h - draws Osteon skeletons with raylib (through rlgl). raylib 5.0 and later.
 * Needs osteon.h. Like osteon.h, define OSTEON_RAYLIB_IMPLEMENTATION in exactly one C or C++ file before including it:
 *
 *     #define OSTEON_IMPLEMENTATION
 *     #include "osteon.h"
 *     #define OSTEON_RAYLIB_IMPLEMENTATION
 *     #include "osteon_raylib.h"
 *
 *     osteon_atlas* atlas = osteon_atlas_load_file("hero.atlas");
 *     osteon_raylib_load_atlas_textures(atlas);                  // after InitWindow
 *     osteon_mesh_builder* mesh = osteon_mesh_builder_create(atlas);
 *     ...each frame, after posing the skeleton, between BeginDrawing and EndDrawing (or in BeginMode2D):
 *         osteon_mesh_builder_build(mesh, sk);
 *         osteon_raylib_draw(mesh, 400, 500, 1, 1);              // the skeleton's origin at (400, 500)
 *     ...at the end:
 *         osteon_raylib_free_atlas_textures(atlas); osteon_atlas_free(atlas);
 *
 * Textures and vertex colours are premultiplied, like the Osteon editor, and the blend modes match the editor's
 * (normal, additive, multiply, screen). osteon_raylib_draw leaves raylib in its default blend mode (BLEND_ALPHA).
 *
 * Licensed under the Osteon 2D Community License 1.0 (LICENSE.txt). */
#ifndef OSTEON_RAYLIB_H
#define OSTEON_RAYLIB_H

#include "raylib.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Draws the batches of a mesh builder. (x, y): where the skeleton's origin goes, in raylib's coordinates (y down).
 * The skeleton's y axis points up; it is flipped here, so scale_y stays positive for an upright skeleton. */
void osteon_raylib_draw(const osteon_mesh_builder* mesh, float x, float y, float scale_x, float scale_y);

/* A premultiplied texture for an atlas page, filtered as the page says ("Nearest" or linear). */
Texture2D osteon_raylib_texture_from_image(Image image, const char* filter);
/* Loads every page of the atlas; page->renderer_object points to a Texture2D. Returns 0 (and keeps going) when a page fails. */
int osteon_raylib_load_atlas_textures(osteon_atlas* atlas);
void osteon_raylib_free_atlas_textures(osteon_atlas* atlas);

#ifdef __cplusplus
}
#endif
#endif /* OSTEON_RAYLIB_H */

#ifdef OSTEON_RAYLIB_IMPLEMENTATION
#ifndef OSTEON_RAYLIB_IMPLEMENTED
#define OSTEON_RAYLIB_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include "rlgl.h"

static void osteon__raylib_blend(int blend) {
    switch (blend) {
    case OSTEON_BLEND_ADDITIVE: rlSetBlendFactors(RL_ONE, RL_ONE, RL_FUNC_ADD); break;
    case OSTEON_BLEND_MULTIPLY: rlSetBlendFactors(RL_DST_COLOR, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD); break;
    case OSTEON_BLEND_SCREEN: rlSetBlendFactors(RL_ONE, RL_ONE_MINUS_SRC_COLOR, RL_FUNC_ADD); break;
    default: rlSetBlendFactors(RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD); break;
    }
    rlSetBlendMode(RL_BLEND_CUSTOM); /* draws what is batched so far with the previous blending first */
}

static unsigned char osteon__raylib_byte(float v) {
    return (unsigned char)(v <= 0 ? 0 : v >= 1 ? 255 : (int)(v * 255.0f + 0.5f));
}

void osteon_raylib_draw(const osteon_mesh_builder* mesh, float x, float y, float scale_x, float scale_y) {
    int i, k;
    for (i = 0; i < mesh->batches_count; i++) {
        const osteon_batch* b = &mesh->batches[i];
        const Texture2D* tex;
        if (b->page < 0 || b->page >= mesh->atlas->pages_count || b->index_count == 0) continue;
        tex = (const Texture2D*)mesh->atlas->pages[b->page].renderer_object;
        if (!tex || !tex->id) continue;
        osteon__raylib_blend(b->blend);
        rlSetTexture(tex->id);
        rlBegin(RL_TRIANGLES);
        for (k = 0; k + 2 < b->index_count; k += 3) {
            int j, t[3];
            float px[3], py[3];
            for (j = 0; j < 3; j++) {
                t[j] = b->indices[k + j];
                px[j] = x + b->positions[t[j] * 2] * scale_x;
                py[j] = y - b->positions[t[j] * 2 + 1] * scale_y;
            }
            /* raylib culls back faces: send every triangle counter-clockwise on screen (mirrored parts flip it). */
            if ((px[1] - px[0]) * (py[2] - py[0]) - (py[1] - py[0]) * (px[2] - px[0]) > 0) { j = t[1]; t[1] = t[2]; t[2] = j; }
            rlCheckRenderBatchLimit(3); /* draws the batch when it is full, keeping the texture and mode */
            for (j = 0; j < 3; j++) {
                int v = t[j];
                const float* c = &b->colors[v * 4];
                float a = c[3];
                rlColor4ub(osteon__raylib_byte(c[0] * a), osteon__raylib_byte(c[1] * a), osteon__raylib_byte(c[2] * a), osteon__raylib_byte(a));
                rlTexCoord2f(b->uvs[v * 2], b->uvs[v * 2 + 1]);
                rlVertex2f(x + b->positions[v * 2] * scale_x, y - b->positions[v * 2 + 1] * scale_y);
            }
        }
        rlEnd();
        rlSetTexture(0);
    }
    rlSetBlendMode(RL_BLEND_ALPHA);
}

Texture2D osteon_raylib_texture_from_image(Image image, const char* filter) {
    Image copy = ImageCopy(image);
    Texture2D tex;
    int nearest = 0;
    ImageFormat(&copy, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    ImageAlphaPremultiply(&copy);
    tex = LoadTextureFromImage(copy);
    UnloadImage(copy);
    if (filter) {
        const char* f = filter;
        for (; *f && !nearest; f++) {
            int n = 0;
            while (n < 7 && f[n] && (f[n] | 32) == "nearest"[n]) n++;
            nearest = n == 7;
        }
    }
    if (tex.id) SetTextureFilter(tex, nearest ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);
    return tex;
}

int osteon_raylib_load_atlas_textures(osteon_atlas* atlas) {
    int ok = 1, i;
    for (i = 0; i < atlas->pages_count; i++) {
        osteon_atlas_page* page = &atlas->pages[i];
        Image img = LoadImage(page->path);
        Texture2D* tex = (Texture2D*)calloc(1, sizeof(Texture2D));
        if (tex && img.data) *tex = osteon_raylib_texture_from_image(img, page->filter);
        if (img.data) UnloadImage(img);
        if (!tex || !tex->id) { ok = 0; free(tex); tex = NULL; }
        page->renderer_object = tex;
    }
    return ok;
}

void osteon_raylib_free_atlas_textures(osteon_atlas* atlas) {
    int i;
    for (i = 0; i < atlas->pages_count; i++) {
        Texture2D* tex = (Texture2D*)atlas->pages[i].renderer_object;
        if (tex) { UnloadTexture(*tex); free(tex); }
        atlas->pages[i].renderer_object = NULL;
    }
}

#endif /* OSTEON_RAYLIB_IMPLEMENTED */
#endif /* OSTEON_RAYLIB_IMPLEMENTATION */
