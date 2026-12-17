/* osteon_sdl.h - draws Osteon skeletons with SDL's renderer (SDL_RenderGeometry). SDL3, or SDL2 2.0.18 and later.
 * Needs osteon.h. Like osteon.h, define OSTEON_SDL_IMPLEMENTATION in exactly one C or C++ file before including it:
 *
 *     #define OSTEON_IMPLEMENTATION
 *     #include "osteon.h"
 *     #define OSTEON_SDL_IMPLEMENTATION
 *     #include "osteon_sdl.h"
 *
 *     osteon_atlas* atlas = osteon_atlas_load_file("hero.atlas");
 *     osteon_sdl_load_atlas_textures(renderer, atlas);           // PNG pages: SDL 3.4+ (or SDL_image, see below)
 *     osteon_sdl_renderer* draw = osteon_sdl_renderer_create(renderer);
 *     osteon_mesh_builder* mesh = osteon_mesh_builder_create(atlas);
 *     ...each frame, after posing the skeleton:
 *         osteon_mesh_builder_build(mesh, sk);
 *         osteon_sdl_draw(draw, mesh, 400, 500, 1, 1);           // the skeleton's origin at (400, 500) on screen
 *     ...at the end:
 *         osteon_sdl_renderer_free(draw); osteon_sdl_free_atlas_textures(atlas); osteon_atlas_free(atlas);
 *
 * Textures and vertex colours are premultiplied, like the Osteon editor, and the blend modes match the editor's
 * (normal, additive, multiply, screen). They are custom SDL blend modes: the direct3d11, direct3d12, opengl, metal,
 * vulkan and gpu renderers support them; the software renderer does not.
 *
 * Atlas pages: osteon_sdl_load_atlas_textures reads them with SDL_LoadPNG (SDL 3.4+), with IMG_Load when you
 * define OSTEON_SDL_IMAGE (and include SDL_image), and otherwise with SDL_LoadBMP. Or load the pictures yourself and
 * set each page's renderer_object to osteon_sdl_texture_from_surface(renderer, surface, page->filter).
 *
 * Licensed under the Osteon 2D Community License 1.0 (LICENSE.txt). */
#ifndef OSTEON_SDL_H
#define OSTEON_SDL_H

#if !defined(SDL_MAJOR_VERSION)
#if defined(OSTEON_SDL2)
#include <SDL.h>
#else
#include <SDL3/SDL.h>
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct osteon_sdl_renderer {
    SDL_Renderer* renderer;
    SDL_BlendMode blend_modes[4]; /* normal, additive, multiply, screen */
    SDL_Vertex* vertices_;
    int vertex_capacity_;
} osteon_sdl_renderer;

osteon_sdl_renderer* osteon_sdl_renderer_create(SDL_Renderer* renderer);
void osteon_sdl_renderer_free(osteon_sdl_renderer* r);
/* Draws the batches of a mesh builder. (x, y): where the skeleton's origin goes, in renderer pixels.
 * The skeleton's y axis points up; it is flipped here, so scale_y stays positive for an upright skeleton.
 * Returns 0 when SDL refused a draw (see SDL_GetError). */
int osteon_sdl_draw(osteon_sdl_renderer* r, const osteon_mesh_builder* mesh, float x, float y, float scale_x, float scale_y);

/* A texture for an atlas page: the surface is copied, premultiplied, and filtered as the atlas page says. */
SDL_Texture* osteon_sdl_texture_from_surface(SDL_Renderer* renderer, SDL_Surface* surface, const char* filter);
/* Loads every page of the atlas into page->renderer_object. Returns 0 (and keeps going) when a page fails. */
int osteon_sdl_load_atlas_textures(SDL_Renderer* renderer, osteon_atlas* atlas);
void osteon_sdl_free_atlas_textures(osteon_atlas* atlas);

#ifdef __cplusplus
}
#endif
#endif /* OSTEON_SDL_H */

#ifdef OSTEON_SDL_IMPLEMENTATION
#ifndef OSTEON_SDL_IMPLEMENTED
#define OSTEON_SDL_IMPLEMENTED
#include <stdlib.h>
#include <string.h>

#if SDL_MAJOR_VERSION >= 3
#define OSTEON__SDL3 1
#else
#define OSTEON__SDL3 0
#endif

osteon_sdl_renderer* osteon_sdl_renderer_create(SDL_Renderer* renderer) {
    osteon_sdl_renderer* r = (osteon_sdl_renderer*)calloc(1, sizeof(osteon_sdl_renderer));
    if (!r) return NULL;
    r->renderer = renderer;
    /* Premultiplied colour. The alpha factors are what OpenGL does with the same colour factors. */
    r->blend_modes[0] = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                                                   SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    r->blend_modes[1] = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
                                                   SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
    r->blend_modes[2] = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_DST_COLOR, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                                                   SDL_BLENDFACTOR_DST_ALPHA, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    r->blend_modes[3] = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_COLOR, SDL_BLENDOPERATION_ADD,
                                                   SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    return r;
}

void osteon_sdl_renderer_free(osteon_sdl_renderer* r) {
    if (!r) return;
    free(r->vertices_);
    free(r);
}

int osteon_sdl_draw(osteon_sdl_renderer* r, const osteon_mesh_builder* mesh, float x, float y, float scale_x, float scale_y) {
    int ok = 1, i, v;
    for (i = 0; i < mesh->batches_count; i++) {
        const osteon_batch* b = &mesh->batches[i];
        SDL_Texture* tex;
        if (b->page < 0 || b->page >= mesh->atlas->pages_count || b->index_count == 0) continue;
        tex = (SDL_Texture*)mesh->atlas->pages[b->page].renderer_object;
        if (!tex) continue;
        if (b->vertex_count > r->vertex_capacity_) {
            int c = r->vertex_capacity_ ? r->vertex_capacity_ : 256;
            SDL_Vertex* p;
            while (c < b->vertex_count) c *= 2;
            p = (SDL_Vertex*)realloc(r->vertices_, sizeof(SDL_Vertex) * (size_t)c);
            if (!p) return 0;
            r->vertices_ = p;
            r->vertex_capacity_ = c;
        }
        for (v = 0; v < b->vertex_count; v++) {
            SDL_Vertex* o = &r->vertices_[v];
            const float* c = &b->colors[v * 4];
            float a = c[3];
            o->position.x = x + b->positions[v * 2] * scale_x;
            o->position.y = y - b->positions[v * 2 + 1] * scale_y;
            o->tex_coord.x = b->uvs[v * 2];
            o->tex_coord.y = b->uvs[v * 2 + 1];
#if OSTEON__SDL3
            o->color.r = c[0] * a; o->color.g = c[1] * a; o->color.b = c[2] * a; o->color.a = a;
#else
            o->color.r = (Uint8)(c[0] * a * 255.0f + 0.5f); o->color.g = (Uint8)(c[1] * a * 255.0f + 0.5f);
            o->color.b = (Uint8)(c[2] * a * 255.0f + 0.5f); o->color.a = (Uint8)(a * 255.0f + 0.5f);
#endif
        }
        SDL_SetTextureBlendMode(tex, r->blend_modes[(b->blend >= 0 && b->blend < 4) ? b->blend : 0]);
#if OSTEON__SDL3
        if (!SDL_RenderGeometry(r->renderer, tex, r->vertices_, b->vertex_count, b->indices, b->index_count)) ok = 0;
#else
        if (SDL_RenderGeometry(r->renderer, tex, r->vertices_, b->vertex_count, b->indices, b->index_count) != 0) ok = 0;
#endif
    }
    return ok;
}

SDL_Texture* osteon_sdl_texture_from_surface(SDL_Renderer* renderer, SDL_Surface* surface, const char* filter) {
    SDL_Surface* s;
    SDL_Texture* tex;
    int x, y, nearest = 0;
    if (!surface) return NULL;
#if OSTEON__SDL3
    s = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
#else
    s = SDL_ConvertSurfaceFormat(surface, SDL_PIXELFORMAT_RGBA32, 0);
#endif
    if (!s) return NULL;
    SDL_LockSurface(s);
    for (y = 0; y < s->h; y++) {
        Uint8* p = (Uint8*)s->pixels + (size_t)y * (size_t)s->pitch;
        for (x = 0; x < s->w; x++, p += 4) {
            unsigned a = p[3];
            p[0] = (Uint8)((p[0] * a + 127) / 255);
            p[1] = (Uint8)((p[1] * a + 127) / 255);
            p[2] = (Uint8)((p[2] * a + 127) / 255);
        }
    }
    SDL_UnlockSurface(s);
    tex = SDL_CreateTextureFromSurface(renderer, s);
#if OSTEON__SDL3
    SDL_DestroySurface(s);
#else
    SDL_FreeSurface(s);
#endif
    if (!tex) return NULL;
    if (filter) {
        const char* f = filter;
        for (; *f; f++) if ((*f == 'N' || *f == 'n') && !SDL_strncasecmp(f, "nearest", 7)) { nearest = 1; break; }
    }
#if OSTEON__SDL3
    SDL_SetTextureScaleMode(tex, nearest ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
#elif SDL_VERSION_ATLEAST(2, 0, 12)
    SDL_SetTextureScaleMode(tex, nearest ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
#endif
    return tex;
}

int osteon_sdl_load_atlas_textures(SDL_Renderer* renderer, osteon_atlas* atlas) {
    int ok = 1, i;
    for (i = 0; i < atlas->pages_count; i++) {
        osteon_atlas_page* page = &atlas->pages[i];
        SDL_Surface* s;
#if defined(OSTEON_SDL_IMAGE)
        s = IMG_Load(page->path);
#elif OSTEON__SDL3 && SDL_VERSION_ATLEAST(3, 4, 0)
        s = SDL_LoadPNG(page->path);
#else
        s = SDL_LoadBMP(page->path);
#endif
        page->renderer_object = osteon_sdl_texture_from_surface(renderer, s, page->filter);
        if (!page->renderer_object) ok = 0;
#if OSTEON__SDL3
        if (s) SDL_DestroySurface(s);
#else
        if (s) SDL_FreeSurface(s);
#endif
    }
    return ok;
}

void osteon_sdl_free_atlas_textures(osteon_atlas* atlas) {
    int i;
    for (i = 0; i < atlas->pages_count; i++) {
        if (atlas->pages[i].renderer_object) SDL_DestroyTexture((SDL_Texture*)atlas->pages[i].renderer_object);
        atlas->pages[i].renderer_object = NULL;
    }
}

#endif /* OSTEON_SDL_IMPLEMENTED */
#endif /* OSTEON_SDL_IMPLEMENTATION */
