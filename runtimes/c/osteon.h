/* Osteon2D C runtime: loads Osteon2D / Spine 4.x JSON skeletons (and .osteon projects), poses and animates them,
 * and builds triangle batches for any renderer (osteon_sdl.h and osteon_raylib.h draw them with SDL and raylib).
 *
 * Single header, C99, no dependencies. In ONE C or C++ file:
 *     #define OSTEON_IMPLEMENTATION
 *     #include "osteon.h"
 * and include it normally everywhere else.
 *
 * Written for Osteon2D from the public JSON format description; it contains no Esoteric Software code. It follows the
 * web runtime (runtimes/web/osteon.js) line by line and is checked against the C++ editor engine
 * (runtimes/tests/check_runtimes.ps1). Licensed under the Osteon 2D Community License 1.0 (LICENSE.txt).
 *
 * Quick start:
 *     char err[256];
 *     osteon_skeleton_data* data = osteon_skeleton_data_load_file("hero.json", err, sizeof err);
 *     osteon_atlas* atlas = osteon_atlas_load_file("hero.atlas");          // then give each page a texture:
 *     for (int i = 0; i < atlas->pages_count; i++) atlas->pages[i].renderer_object = my_load_texture(atlas->pages[i].path);
 *     osteon_skeleton* sk = osteon_skeleton_create(data);
 *     osteon_animation_state* state = osteon_animation_state_create(data);
 *     osteon_animation_state_set_animation_by_name(state, 0, "walk", 1);
 *     osteon_mesh_builder* builder = osteon_mesh_builder_create(atlas);
 *     every frame:
 *         osteon_animation_state_update(state, dt);
 *         osteon_skeleton_set_to_setup_pose(sk);
 *         osteon_animation_state_apply(state, sk);
 *         osteon_skeleton_update_world_transform(sk);
 *         osteon_mesh_builder_build(builder, sk);   // builder->batches: triangles per atlas page and blend mode, y UP
 */
#ifndef OSTEON_H
#define OSTEON_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OSTEON_VERSION "0.4.0"

enum { OSTEON_INHERIT_NORMAL, OSTEON_INHERIT_ONLY_TRANSLATION, OSTEON_INHERIT_NO_ROTATION_OR_REFLECTION, OSTEON_INHERIT_NO_SCALE,
       OSTEON_INHERIT_NO_SCALE_OR_REFLECTION };
enum { OSTEON_BLEND_NORMAL, OSTEON_BLEND_ADDITIVE, OSTEON_BLEND_MULTIPLY, OSTEON_BLEND_SCREEN };
enum { OSTEON_ATTACHMENT_REGION, OSTEON_ATTACHMENT_MESH, OSTEON_ATTACHMENT_LINKED_MESH, OSTEON_ATTACHMENT_BOUNDING_BOX,
       OSTEON_ATTACHMENT_PATH, OSTEON_ATTACHMENT_POINT, OSTEON_ATTACHMENT_CLIPPING };
enum { OSTEON_CURVE_LINEAR, OSTEON_CURVE_STEPPED, OSTEON_CURVE_BEZIER };
enum { OSTEON_TL_ROTATE, OSTEON_TL_TRANSLATE, OSTEON_TL_TRANSLATE_X, OSTEON_TL_TRANSLATE_Y, OSTEON_TL_SCALE, OSTEON_TL_SCALE_X,
       OSTEON_TL_SCALE_Y, OSTEON_TL_SHEAR, OSTEON_TL_SHEAR_X, OSTEON_TL_SHEAR_Y, OSTEON_TL_INHERIT, OSTEON_TL_ATTACHMENT,
       OSTEON_TL_RGBA, OSTEON_TL_RGB, OSTEON_TL_ALPHA, OSTEON_TL_RGBA2, OSTEON_TL_RGB2, OSTEON_TL_DEFORM, OSTEON_TL_SEQUENCE,
       OSTEON_TL_DRAW_ORDER, OSTEON_TL_EVENT, OSTEON_TL_IK, OSTEON_TL_TRANSFORM };
enum { OSTEON_MIX_SETUP, OSTEON_MIX_FIRST, OSTEON_MIX_REPLACE, OSTEON_MIX_ADD };

typedef struct osteon_color { float r, g, b, a; } osteon_color;

/* ------------------------------------------------------------------ setup data (read only after loading) */

typedef struct osteon_bone_data {
    const char* name; int parent; float length, x, y, rotation, scale_x, scale_y, shear_x, shear_y; int inherit, skin_required;
} osteon_bone_data;

typedef struct osteon_slot_data {
    const char* name; int bone; osteon_color color; int has_dark; osteon_color dark; const char* attachment; int blend;
} osteon_slot_data;

typedef struct osteon_attachment {
    int type; const char* name; const char* path; osteon_color color;
    float x, y, rotation, scale_x, scale_y, width, height;
    int* bones; int bones_count;        /* weighted layout: per vertex [count, bone index * count]; empty = unweighted */
    float* vertices; int vertices_count;
    int world_vertices_length;
    float* uvs; int uvs_count; int* triangles; int triangles_count; int hull_length;
    const char* parent_mesh; const char* parent_skin; int inherit_timelines;
    struct osteon_attachment* parent_geometry; /* linked meshes: the mesh whose geometry they use (NULL if missing) */
    const char* end_slot; int end_slot_index;  /* clipping */
    int seq_count, seq_start, seq_digits, seq_setup;
} osteon_attachment;

typedef struct osteon_skin_entry { int slot; const char* name; osteon_attachment* attachment; } osteon_skin_entry;

typedef struct osteon_skin_data {
    const char* name; osteon_skin_entry* entries; int entries_count;
    int* bones; int bones_count; const char** constraints; int constraints_count;
} osteon_skin_data;

typedef struct osteon_event_data {
    const char* name; int int_value; float float_value; const char* string_value; const char* audio_path; float volume, balance;
} osteon_event_data;

typedef struct osteon_ik_data {
    const char* name; int order, skin_required; int* bones; int bones_count; int target;
    float mix, softness; int bend_direction, compress, stretch, uniform;
} osteon_ik_data;

typedef struct osteon_transform_data {
    const char* name; int order, skin_required; int* bones; int bones_count; int target;
    float mix_rotate, mix_x, mix_y, mix_scale_x, mix_scale_y, mix_shear_y;
    float offset_rotation, offset_x, offset_y, offset_scale_x, offset_scale_y, offset_shear_y;
    int relative, local;
} osteon_transform_data;

typedef struct osteon_key {
    float time; float v[7]; int curve; float* bezier; int bezier_count; const char* sval; const char* sval2;
    float* deform; int* draw_order; int flag1, flag2, flag3, int_value; float volume, balance;
} osteon_key;

typedef struct osteon_timeline {
    int type, target; const char* skin; const char* attachment; int deform_length; osteon_key* keys; int keys_count;
} osteon_timeline;

typedef struct osteon_animation { const char* name; osteon_timeline* timelines; int timelines_count; float duration; } osteon_animation;

typedef struct osteon_skeleton_data {
    const char* name; const char* version; float fps;
    osteon_bone_data* bones; int bones_count;
    osteon_slot_data* slots; int slots_count;
    osteon_skin_data* skins; int skins_count;
    osteon_event_data* events; int events_count;
    osteon_animation* animations; int animations_count;
    osteon_ik_data* ik; int ik_count;
    osteon_transform_data* transforms; int transforms_count;
    const char** warnings; int warnings_count; /* things in the file this runtime skipped */
    void** allocs_; int allocs_count_, allocs_capacity_; int warnings_capacity_;
} osteon_skeleton_data;

/* Loads skeleton JSON. Returns NULL on failure and writes the reason to error (may be NULL). */
osteon_skeleton_data* osteon_skeleton_data_load_json(const char* json, size_t length, char* error, size_t error_size);
osteon_skeleton_data* osteon_skeleton_data_load_file(const char* path, char* error, size_t error_size);
void osteon_skeleton_data_free(osteon_skeleton_data* data);
int osteon_skeleton_data_find_bone(const osteon_skeleton_data* data, const char* name);
int osteon_skeleton_data_find_slot(const osteon_skeleton_data* data, const char* name);
int osteon_skeleton_data_find_skin(const osteon_skeleton_data* data, const char* name);
int osteon_skeleton_data_find_animation(const osteon_skeleton_data* data, const char* name);
int osteon_skeleton_data_find_event(const osteon_skeleton_data* data, const char* name);
/* The attachment called name for a slot in a skin, falling back to the default skin (skins[0]). */
osteon_attachment* osteon_skeleton_data_find_attachment(const osteon_skeleton_data* data, int skin, int slot, const char* name);

/* ------------------------------------------------------------------ posed skeleton */

typedef struct osteon_bone {
    int index, parent; int* children; int children_count;
    float x, y, rotation, scale_x, scale_y, shear_x, shear_y; int inherit;               /* local pose (animations write it) */
    float ax, ay, arotation, ascale_x, ascale_y, ashear_x, ashear_y;                     /* applied pose (after constraints) */
    float a, b, c, d, world_x, world_y;                                                 /* world transform, y up */
    int sorted, active;
} osteon_bone;

typedef struct osteon_slot {
    int index, bone; osteon_color color, dark; int has_dark; const char* attachment;
    float* deform; int deform_count, deform_capacity_; const char* deform_for; int sequence_index;
} osteon_slot;

typedef struct osteon_ik_state { float mix, softness; int bend_direction, compress, stretch, active; } osteon_ik_state;
typedef struct osteon_transform_state { float mix_rotate, mix_x, mix_y, mix_scale_x, mix_scale_y, mix_shear_y; int active; } osteon_transform_state;

typedef struct osteon_skeleton {
    const osteon_skeleton_data* data;
    osteon_bone* bones; int bones_count;
    osteon_slot* slots; int slots_count;
    int* draw_order;
    osteon_ik_state* ik; osteon_transform_state* transforms;
    int skin; float x, y, scale_x, scale_y; osteon_color color;
    int* cache_; int cache_count_;
} osteon_skeleton;

osteon_skeleton* osteon_skeleton_create(const osteon_skeleton_data* data);
void osteon_skeleton_free(osteon_skeleton* sk);
int osteon_skeleton_set_skin_by_name(osteon_skeleton* sk, const char* name); /* 0 if the skin does not exist */
void osteon_skeleton_update_cache(osteon_skeleton* sk);                       /* call after changing sk->skin directly */
void osteon_skeleton_set_to_setup_pose(osteon_skeleton* sk);
void osteon_skeleton_set_bones_to_setup_pose(osteon_skeleton* sk);
void osteon_skeleton_set_slots_to_setup_pose(osteon_skeleton* sk);
void osteon_skeleton_update_world_transform(osteon_skeleton* sk);
osteon_attachment* osteon_skeleton_attachment_for(const osteon_skeleton* sk, const osteon_slot* slot);
/* Number of floats osteon_skeleton_world_vertices writes for an attachment (8 for a region, 0 if not drawable). */
int osteon_skeleton_world_vertices_length(const osteon_skeleton* sk, const osteon_slot* slot, const osteon_attachment* att);
/* World x,y pairs of a region (corners BL,TL,TR,BR) or mesh. Returns the number of floats written. */
int osteon_skeleton_world_vertices(const osteon_skeleton* sk, const osteon_slot* slot, const osteon_attachment* att, float* out);
/* Bounds of everything drawn; returns 0 when nothing is. */
int osteon_skeleton_bounds(const osteon_skeleton* sk, float* x, float* y, float* width, float* height);

/* Hitboxes and hurtboxes: bounding boxes whose attachment (or slot) name starts with "hit_", "hurt_" or "push_". */
enum { OSTEON_BOX_NONE, OSTEON_BOX_HIT, OSTEON_BOX_HURT, OSTEON_BOX_PUSH };
/* The kind a name's prefix gives (any case). */
int osteon_box_kind(const char* name);
/* The kind of the bounding box a slot shows now (attachment name first, then slot name), or -1 when the slot shows none. */
int osteon_skeleton_slot_box(const osteon_skeleton* sk, const osteon_slot* slot);
/* World x,y pairs of a bounding box on a slot (att->world_vertices_length floats). Returns the number written, 0 if not a box. */
int osteon_skeleton_box_vertices(const osteon_skeleton* sk, const osteon_slot* slot, const osteon_attachment* att, float* out);
/* 1 when two polygons (x,y pairs; counts in floats) overlap or touch: the separating axis test (exact for convex polygons). */
int osteon_polygons_overlap(const float* a, int a_count, const float* b, int b_count);

/* ------------------------------------------------------------------ animation */

typedef struct osteon_event {
    int event_index; const char* name; float time; int int_value; float float_value; const char* string_value; float volume, balance;
} osteon_event;
typedef struct osteon_event_list { osteon_event* items; int count, capacity; } osteon_event_list;

/* Applies an animation to the local pose. Events the playhead passed are appended to events (may be NULL). */
void osteon_animation_apply(const osteon_animation* anim, osteon_skeleton* sk, float last_time, float time, int loop,
                            osteon_event_list* events, float alpha, int blend);

typedef struct osteon_track_entry {
    int animation, loop; float track_time, last_time, time_scale, alpha, mix_time, mix_duration, delay, animation_start, animation_end;
    struct osteon_track_entry* from; struct osteon_track_entry* next;
} osteon_track_entry;

struct osteon_animation_state;
typedef void (*osteon_event_callback)(struct osteon_animation_state* state, int track, const osteon_event* event, void* user_data);

typedef struct osteon_animation_state {
    const osteon_skeleton_data* data; float time_scale, default_mix;
    osteon_track_entry** tracks; int tracks_count;
    osteon_event_callback on_event; void* user_data;
    float* mixes_; int mixes_count_, mixes_capacity_; /* from, to, duration */
    osteon_event_list events_;
} osteon_animation_state;

osteon_animation_state* osteon_animation_state_create(const osteon_skeleton_data* data);
void osteon_animation_state_free(osteon_animation_state* state);
void osteon_animation_state_set_mix(osteon_animation_state* state, const char* from, const char* to, float duration);
/* The returned entry stays valid until the track moves on from it (or it is cleared). NULL if the name is unknown. */
osteon_track_entry* osteon_animation_state_set_animation(osteon_animation_state* state, int track, int animation, int loop);
osteon_track_entry* osteon_animation_state_set_animation_by_name(osteon_animation_state* state, int track, const char* name, int loop);
osteon_track_entry* osteon_animation_state_add_animation_by_name(osteon_animation_state* state, int track, const char* name, int loop, float delay);
void osteon_animation_state_clear_track(osteon_animation_state* state, int track);
void osteon_animation_state_clear_tracks(osteon_animation_state* state);
void osteon_animation_state_update(osteon_animation_state* state, float delta);
void osteon_animation_state_apply(osteon_animation_state* state, osteon_skeleton* sk);

/* ------------------------------------------------------------------ atlas */

typedef struct osteon_atlas_page {
    const char* name; const char* path; int width, height; const char* filter;
    void* renderer_object; /* yours: the texture for this page */
} osteon_atlas_page;

typedef struct osteon_atlas_region {
    const char* name; const char* key; int page, x, y, w, h, rotated, orig_w, orig_h, off_x, off_y, index;
} osteon_atlas_region;

typedef struct osteon_atlas {
    osteon_atlas_page* pages; int pages_count; osteon_atlas_region* regions; int regions_count;
    char* text_; int pages_capacity_, regions_capacity_;
} osteon_atlas;

/* dir is put in front of each page file name to make page.path (may be NULL or ""). */
osteon_atlas* osteon_atlas_parse(const char* text, size_t length, const char* dir);
osteon_atlas* osteon_atlas_load_file(const char* path);
void osteon_atlas_free(osteon_atlas* atlas);
const osteon_atlas_region* osteon_atlas_find(const osteon_atlas* atlas, const char* name);

/* ------------------------------------------------------------------ mesh builder */

/* Triangles of one atlas page and blend mode, in skeleton space with y UP. colors: r,g,b,a per vertex, not premultiplied.
 * uvs: page coordinates with v pointing DOWN (0,0 = top left of the page image). */
typedef struct osteon_batch {
    int page, blend; float* positions; float* uvs; float* colors; int* indices; int vertex_count, index_count;
    float color[4]; /* the attachment colour (with split_attachments, the colour of the batch's one attachment) */
    int vertex_capacity_, index_capacity_;
} osteon_batch;

typedef struct osteon_mesh_builder {
    const osteon_atlas* atlas;
    int use_clipping;      /* 1 */
    int split_attachments; /* 0; 1 = one batch per attachment */
    osteon_batch* batches; int batches_count;
    int batches_capacity_; float* clip_; int clip_count_, clip_capacity_; int clip_end_, clipping_, cur_;
    float* world_; int world_capacity_; float* uv_; int uv_capacity_;
} osteon_mesh_builder;

osteon_mesh_builder* osteon_mesh_builder_create(const osteon_atlas* atlas);
void osteon_mesh_builder_free(osteon_mesh_builder* builder);
/* Rebuilds builder->batches from the posed skeleton (the arrays are reused from frame to frame). */
void osteon_mesh_builder_build(osteon_mesh_builder* builder, const osteon_skeleton* sk);

/* Reads a whole file into a malloc'ed, zero-terminated buffer (free it with free). */
char* osteon_read_file(const char* path, size_t* length);

#ifdef __cplusplus
}
#endif
#endif /* OSTEON_H */

/* ================================================================== implementation */
#ifdef OSTEON_IMPLEMENTATION
#ifndef OSTEON_IMPLEMENTATION_DONE
#define OSTEON_IMPLEMENTATION_DONE

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

#define OSTEON__PI 3.14159265358979323846
#define OSTEON__DEG_RAD (OSTEON__PI / 180.0)
#define OSTEON__RAD_DEG (180.0 / OSTEON__PI)

/* ---------------------------------------------------------------- small JSON reader */

enum { OSTEON__J_NULL, OSTEON__J_FALSE, OSTEON__J_TRUE, OSTEON__J_NUM, OSTEON__J_STR, OSTEON__J_ARR, OSTEON__J_OBJ };
typedef struct osteon__jv { int type; double num; char* str; struct osteon__jv* items; char** keys; int n, cap; } osteon__jv;
typedef struct osteon__jp { const char* p; const char* end; const char* err; } osteon__jp;

static void osteon__jfree(osteon__jv* v) {
    int i;
    if (v->type == OSTEON__J_STR) free(v->str);
    if (v->type == OSTEON__J_ARR || v->type == OSTEON__J_OBJ) {
        for (i = 0; i < v->n; i++) { osteon__jfree(&v->items[i]); if (v->keys) free(v->keys[i]); }
        free(v->items); free(v->keys);
    }
    memset(v, 0, sizeof *v);
}

static void osteon__jws(osteon__jp* j) { while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r')) j->p++; }

static void osteon__pututf8(char** o, unsigned cp) {
    char* q = *o;
    if (cp < 0x80) *q++ = (char)cp;
    else if (cp < 0x800) { *q++ = (char)(0xC0 | (cp >> 6)); *q++ = (char)(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { *q++ = (char)(0xE0 | (cp >> 12)); *q++ = (char)(0x80 | ((cp >> 6) & 0x3F)); *q++ = (char)(0x80 | (cp & 0x3F)); }
    else { *q++ = (char)(0xF0 | (cp >> 18)); *q++ = (char)(0x80 | ((cp >> 12) & 0x3F)); *q++ = (char)(0x80 | ((cp >> 6) & 0x3F)); *q++ = (char)(0x80 | (cp & 0x3F)); }
    *o = q;
}

static int osteon__hex4(const char* p, unsigned* out) {
    unsigned v = 0; int i;
    for (i = 0; i < 4; i++) {
        char c = p[i]; v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    *out = v; return 1;
}

static char* osteon__jstring(osteon__jp* j) {
    const char* s = ++j->p; char* out; char* o;
    while (j->p < j->end && *j->p != '"') { if (*j->p == '\\') j->p++; j->p++; }
    if (j->p >= j->end) { j->err = "unterminated string"; return NULL; }
    out = o = (char*)malloc((size_t)(j->p - s) + 1);
    if (!out) { j->err = "out of memory"; return NULL; }
    while (s < j->p) {
        if (*s != '\\') { *o++ = *s++; continue; }
        s++;
        switch (*s) {
        case 'n': *o++ = '\n'; s++; break; case 't': *o++ = '\t'; s++; break; case 'r': *o++ = '\r'; s++; break;
        case 'b': *o++ = '\b'; s++; break; case 'f': *o++ = '\f'; s++; break;
        case 'u': {
            unsigned cp = 0, lo = 0;
            if (j->p - s < 5 || !osteon__hex4(s + 1, &cp)) { *o++ = '?'; s++; break; }
            s += 5;
            if (cp >= 0xD800 && cp < 0xDC00 && j->p - s >= 6 && s[0] == '\\' && s[1] == 'u' && osteon__hex4(s + 2, &lo) && lo >= 0xDC00 && lo < 0xE000) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); s += 6;
            }
            osteon__pututf8(&o, cp); break;
        }
        default: *o++ = *s++;
        }
    }
    *o = 0;
    j->p++;
    return out;
}

static double osteon__jnumber(osteon__jp* j) { /* locale independent */
    double v = 0, frac = 0, scale = 1; int neg = 0, eneg = 0, e = 0;
    if (*j->p == '-') { neg = 1; j->p++; } else if (*j->p == '+') j->p++;
    while (j->p < j->end && *j->p >= '0' && *j->p <= '9') v = v * 10 + (*j->p++ - '0');
    if (j->p < j->end && *j->p == '.') {
        j->p++;
        while (j->p < j->end && *j->p >= '0' && *j->p <= '9') { frac = frac * 10 + (*j->p++ - '0'); scale *= 10; }
        v += frac / scale;
    }
    if (j->p < j->end && (*j->p == 'e' || *j->p == 'E')) {
        j->p++;
        if (j->p < j->end && (*j->p == '-' || *j->p == '+')) eneg = *j->p++ == '-';
        while (j->p < j->end && *j->p >= '0' && *j->p <= '9') e = e * 10 + (*j->p++ - '0');
        v *= pow(10.0, eneg ? -e : e);
    }
    return neg ? -v : v;
}

static int osteon__jparse(osteon__jp* j, osteon__jv* v, int depth) {
    memset(v, 0, sizeof *v);
    if (depth > 200) { j->err = "nested too deeply"; return 0; }
    osteon__jws(j);
    if (j->p >= j->end) { j->err = "unexpected end"; return 0; }
    switch (*j->p) {
    case '{': case '[': {
        int obj = *j->p == '{';
        char close = obj ? '}' : ']';
        v->type = obj ? OSTEON__J_OBJ : OSTEON__J_ARR;
        j->p++;
        osteon__jws(j);
        if (j->p < j->end && *j->p == close) { j->p++; return 1; }
        for (;;) {
            char* key = NULL;
            osteon__jws(j);
            if (obj) {
                if (j->p >= j->end || *j->p != '"') { j->err = "expected a key"; return 0; }
                key = osteon__jstring(j);
                if (!key) return 0;
                osteon__jws(j);
                if (j->p >= j->end || *j->p != ':') { free(key); j->err = "expected ':'"; return 0; }
                j->p++;
            }
            if (v->n == v->cap) {
                int cap = v->cap ? v->cap * 2 : 4;
                osteon__jv* items = (osteon__jv*)realloc(v->items, sizeof(osteon__jv) * (size_t)cap);
                if (!items) { free(key); j->err = "out of memory"; return 0; }
                v->items = items;
                if (obj) {
                    char** keys = (char**)realloc(v->keys, sizeof(char*) * (size_t)cap);
                    if (!keys) { free(key); j->err = "out of memory"; return 0; }
                    v->keys = keys;
                }
                v->cap = cap;
            }
            if (obj) v->keys[v->n] = key;
            if (!osteon__jparse(j, &v->items[v->n], depth + 1)) { v->n++; return 0; }
            v->n++;
            osteon__jws(j);
            if (j->p < j->end && *j->p == ',') { j->p++; continue; }
            if (j->p < j->end && *j->p == close) { j->p++; return 1; }
            j->err = obj ? "expected ',' or '}'" : "expected ',' or ']'";
            return 0;
        }
    }
    case '"': v->type = OSTEON__J_STR; v->str = osteon__jstring(j); return v->str != NULL;
    case 't': if (j->end - j->p >= 4 && !strncmp(j->p, "true", 4)) { v->type = OSTEON__J_TRUE; j->p += 4; return 1; } break;
    case 'f': if (j->end - j->p >= 5 && !strncmp(j->p, "false", 5)) { v->type = OSTEON__J_FALSE; j->p += 5; return 1; } break;
    case 'n': if (j->end - j->p >= 4 && !strncmp(j->p, "null", 4)) { v->type = OSTEON__J_NULL; j->p += 4; return 1; } break;
    default:
        if (*j->p == '-' || *j->p == '+' || (*j->p >= '0' && *j->p <= '9') || *j->p == '.') { v->type = OSTEON__J_NUM; v->num = osteon__jnumber(j); return 1; }
    }
    j->err = "unexpected character";
    return 0;
}

static const osteon__jv* osteon__jget(const osteon__jv* o, const char* key) {
    int i;
    if (!o || o->type != OSTEON__J_OBJ) return NULL;
    for (i = 0; i < o->n; i++) if (!strcmp(o->keys[i], key)) return &o->items[i];
    return NULL;
}
static int osteon__jis_obj(const osteon__jv* v) { return v && v->type == OSTEON__J_OBJ; }
static int osteon__jis_arr(const osteon__jv* v) { return v && v->type == OSTEON__J_ARR; }
static float osteon__jnum(const osteon__jv* o, const char* k, float def) { const osteon__jv* v = osteon__jget(o, k); return v && v->type == OSTEON__J_NUM ? (float)v->num : def; }
static int osteon__jint(const osteon__jv* o, const char* k, int def) { const osteon__jv* v = osteon__jget(o, k); return v && v->type == OSTEON__J_NUM ? (int)v->num : def; }
static int osteon__jbool(const osteon__jv* o, const char* k, int def) {
    const osteon__jv* v = osteon__jget(o, k);
    return v && v->type == OSTEON__J_TRUE ? 1 : v && v->type == OSTEON__J_FALSE ? 0 : def;
}
static const char* osteon__jstr(const osteon__jv* o, const char* k, const char* def) { const osteon__jv* v = osteon__jget(o, k); return v && v->type == OSTEON__J_STR ? v->str : def; }
static double osteon__jitem_num(const osteon__jv* v) { return v->type == OSTEON__J_NUM ? v->num : v->type == OSTEON__J_TRUE ? 1 : 0; }

/* ---------------------------------------------------------------- data memory: everything is freed with the data */

static void* osteon__dalloc(osteon_skeleton_data* d, size_t size) {
    void* p;
    if (d->allocs_count_ == d->allocs_capacity_) {
        int cap = d->allocs_capacity_ ? d->allocs_capacity_ * 2 : 256;
        void** a = (void**)realloc(d->allocs_, sizeof(void*) * (size_t)cap);
        if (!a) return NULL;
        d->allocs_ = a; d->allocs_capacity_ = cap;
    }
    p = calloc(1, size ? size : 1);
    if (p) d->allocs_[d->allocs_count_++] = p;
    return p;
}
static const char* osteon__dstr(osteon_skeleton_data* d, const char* s) {
    size_t n; char* p;
    if (!s || !*s) return "";
    n = strlen(s);
    p = (char*)osteon__dalloc(d, n + 1);
    if (!p) return "";
    memcpy(p, s, n + 1);
    return p;
}
static void osteon__warn(osteon_skeleton_data* d, const char* a, const char* b, const char* c) {
    char buf[512];
    snprintf(buf, sizeof buf, "%s%s%s", a, b ? b : "", c ? c : "");
    if (d->warnings_count == d->warnings_capacity_) {
        int cap = d->warnings_capacity_ ? d->warnings_capacity_ * 2 : 8;
        const char** w = (const char**)realloc((void*)d->warnings, sizeof(char*) * (size_t)cap);
        if (!w) return;
        d->warnings = w; d->warnings_capacity_ = cap;
    }
    d->warnings[d->warnings_count++] = osteon__dstr(d, buf);
}

/* ---------------------------------------------------------------- data lookups */

int osteon_skeleton_data_find_bone(const osteon_skeleton_data* d, const char* n) { int i; for (i = 0; i < d->bones_count; i++) if (!strcmp(d->bones[i].name, n)) return i; return -1; }
int osteon_skeleton_data_find_slot(const osteon_skeleton_data* d, const char* n) { int i; for (i = 0; i < d->slots_count; i++) if (!strcmp(d->slots[i].name, n)) return i; return -1; }
int osteon_skeleton_data_find_skin(const osteon_skeleton_data* d, const char* n) { int i; for (i = 0; i < d->skins_count; i++) if (!strcmp(d->skins[i].name, n)) return i; return -1; }
int osteon_skeleton_data_find_animation(const osteon_skeleton_data* d, const char* n) { int i; for (i = 0; i < d->animations_count; i++) if (!strcmp(d->animations[i].name, n)) return i; return -1; }
int osteon_skeleton_data_find_event(const osteon_skeleton_data* d, const char* n) { int i; for (i = 0; i < d->events_count; i++) if (!strcmp(d->events[i].name, n)) return i; return -1; }

static osteon_attachment* osteon__skin_get(const osteon_skin_data* s, int slot, const char* name) {
    int i;
    for (i = 0; i < s->entries_count; i++) if (s->entries[i].slot == slot && !strcmp(s->entries[i].name, name)) return s->entries[i].attachment;
    return NULL;
}

osteon_attachment* osteon_skeleton_data_find_attachment(const osteon_skeleton_data* d, int skin, int slot, const char* name) {
    if (!name || !*name) return NULL;
    if (skin >= 0 && skin < d->skins_count) { osteon_attachment* a = osteon__skin_get(&d->skins[skin], slot, name); if (a) return a; }
    return d->skins_count > 0 ? osteon__skin_get(&d->skins[0], slot, name) : NULL;
}

static int osteon__deform_length(const osteon_attachment* a) { return a->bones_count > 0 ? a->vertices_count / 3 * 2 : a->vertices_count; }

/* ---------------------------------------------------------------- data loading */

static int osteon__hex2(const char* s) {
    int v = 0, i;
    for (i = 0; i < 2; i++) {
        char c = s[i]; v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0'; else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10; else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
    }
    return v;
}
static osteon_color osteon__color(const char* hex, const char* fallback) {
    char buf[9]; size_t n; osteon_color c;
    if (!hex || !*hex) hex = fallback;
    if (*hex == '#') hex++;
    n = strlen(hex);
    if (n == 6) { memcpy(buf, hex, 6); buf[6] = 'f'; buf[7] = 'f'; }
    else if (n == 8) memcpy(buf, hex, 8);
    else memcpy(buf, fallback, 8);
    c.r = osteon__hex2(buf) / 255.0f; c.g = osteon__hex2(buf + 2) / 255.0f; c.b = osteon__hex2(buf + 4) / 255.0f; c.a = osteon__hex2(buf + 6) / 255.0f;
    return c;
}
static int osteon__inherit(const char* s) {
    if (!strcmp(s, "onlyTranslation")) return OSTEON_INHERIT_ONLY_TRANSLATION;
    if (!strcmp(s, "noRotationOrReflection")) return OSTEON_INHERIT_NO_ROTATION_OR_REFLECTION;
    if (!strcmp(s, "noScale")) return OSTEON_INHERIT_NO_SCALE;
    if (!strcmp(s, "noScaleOrReflection")) return OSTEON_INHERIT_NO_SCALE_OR_REFLECTION;
    return OSTEON_INHERIT_NORMAL;
}
static int osteon__blend(const char* s) {
    if (!strcmp(s, "additive")) return OSTEON_BLEND_ADDITIVE;
    if (!strcmp(s, "multiply")) return OSTEON_BLEND_MULTIPLY;
    if (!strcmp(s, "screen")) return OSTEON_BLEND_SCREEN;
    return OSTEON_BLEND_NORMAL;
}

static float* osteon__floats(osteon_skeleton_data* d, const osteon__jv* arr, int* count) {
    float* f; int i;
    *count = 0;
    if (!osteon__jis_arr(arr) || arr->n == 0) return NULL;
    f = (float*)osteon__dalloc(d, sizeof(float) * (size_t)arr->n);
    if (!f) return NULL;
    for (i = 0; i < arr->n; i++) f[i] = (float)osteon__jitem_num(&arr->items[i]);
    *count = arr->n;
    return f;
}
static int* osteon__ints(osteon_skeleton_data* d, const osteon__jv* arr, int* count) {
    int* f; int i;
    *count = 0;
    if (!osteon__jis_arr(arr) || arr->n == 0) return NULL;
    f = (int*)osteon__dalloc(d, sizeof(int) * (size_t)arr->n);
    if (!f) return NULL;
    for (i = 0; i < arr->n; i++) f[i] = (int)osteon__jitem_num(&arr->items[i]);
    *count = arr->n;
    return f;
}
static int* osteon__bone_list(osteon_skeleton_data* d, const osteon__jv* arr, int* count) {
    int* r; int i;
    *count = 0;
    if (!osteon__jis_arr(arr) || arr->n == 0) return NULL;
    r = (int*)osteon__dalloc(d, sizeof(int) * (size_t)arr->n);
    for (i = 0; i < arr->n; i++) {
        int bi = arr->items[i].type == OSTEON__J_STR ? osteon_skeleton_data_find_bone(d, arr->items[i].str) : -1;
        if (bi >= 0) r[(*count)++] = bi;
    }
    return r;
}

static void osteon__read_vertices(osteon_skeleton_data* d, const osteon__jv* j, osteon_attachment* a, int length) {
    int n, i = 0, bc = 0, vc = 0;
    float* v = osteon__floats(d, osteon__jget(j, "vertices"), &n);
    a->world_vertices_length = length;
    if (n == length) { a->vertices = v; a->vertices_count = n; a->bones = NULL; a->bones_count = 0; return; }
    a->bones = (int*)osteon__dalloc(d, sizeof(int) * (size_t)(n + 1));
    a->vertices = (float*)osteon__dalloc(d, sizeof(float) * (size_t)(n + 1));
    while (i < n) {
        int count = (int)v[i++], k;
        a->bones[bc++] = count;
        for (k = 0; k < count && i + 3 < n + 1; k++) {
            int b = (int)v[i];
            if (b < 0 || b >= d->bones_count) { osteon__warn(d, "Weighted vertex references a missing bone", NULL, NULL); b = 0; }
            a->bones[bc++] = b;
            a->vertices[vc++] = i + 1 < n ? v[i + 1] : 0; a->vertices[vc++] = i + 2 < n ? v[i + 2] : 0; a->vertices[vc++] = i + 3 < n ? v[i + 3] : 0;
            i += 4;
        }
    }
    a->bones_count = bc; a->vertices_count = vc;
}

static osteon_attachment* osteon__read_attachment(osteon_skeleton_data* d, const osteon__jv* j, const char* att_name) {
    osteon_attachment* a = (osteon_attachment*)osteon__dalloc(d, sizeof(osteon_attachment));
    const osteon__jv* seq = osteon__jget(j, "sequence");
    const char* type = osteon__jstr(j, "type", "region");
    a->name = osteon__dstr(d, att_name); a->path = osteon__dstr(d, osteon__jstr(j, "path", ""));
    a->color = osteon__color(osteon__jstr(j, "color", ""), "ffffffff");
    a->scale_x = 1; a->scale_y = 1; a->inherit_timelines = 1; a->seq_start = 1; a->end_slot_index = -1;
    a->parent_mesh = ""; a->parent_skin = ""; a->end_slot = "";
    if (osteon__jis_obj(seq)) {
        a->seq_count = osteon__jint(seq, "count", 0); a->seq_start = osteon__jint(seq, "start", 1);
        a->seq_digits = osteon__jint(seq, "digits", 0); a->seq_setup = osteon__jint(seq, "setup", 0);
    }
    if (!strcmp(type, "region")) {
        a->type = OSTEON_ATTACHMENT_REGION; a->x = osteon__jnum(j, "x", 0); a->y = osteon__jnum(j, "y", 0);
        a->scale_x = osteon__jnum(j, "scaleX", 1); a->scale_y = osteon__jnum(j, "scaleY", 1); a->rotation = osteon__jnum(j, "rotation", 0);
        a->width = osteon__jnum(j, "width", 32); a->height = osteon__jnum(j, "height", 32);
    } else if (!strcmp(type, "mesh")) {
        a->type = OSTEON_ATTACHMENT_MESH;
        a->uvs = osteon__floats(d, osteon__jget(j, "uvs"), &a->uvs_count);
        a->triangles = osteon__ints(d, osteon__jget(j, "triangles"), &a->triangles_count);
        osteon__read_vertices(d, j, a, a->uvs_count);
        a->hull_length = osteon__jint(j, "hull", 0); a->width = osteon__jnum(j, "width", 0); a->height = osteon__jnum(j, "height", 0);
    } else if (!strcmp(type, "linkedmesh")) {
        a->type = OSTEON_ATTACHMENT_LINKED_MESH;
        a->parent_mesh = osteon__dstr(d, osteon__jstr(j, "parent", "")); a->parent_skin = osteon__dstr(d, osteon__jstr(j, "skin", ""));
        a->inherit_timelines = osteon__jbool(j, "timelines", osteon__jbool(j, "deform", 1));
        a->width = osteon__jnum(j, "width", 0); a->height = osteon__jnum(j, "height", 0);
    } else if (!strcmp(type, "boundingbox")) { a->type = OSTEON_ATTACHMENT_BOUNDING_BOX; osteon__read_vertices(d, j, a, osteon__jint(j, "vertexCount", 0) * 2); }
    else if (!strcmp(type, "path")) { a->type = OSTEON_ATTACHMENT_PATH; osteon__read_vertices(d, j, a, osteon__jint(j, "vertexCount", 0) * 2); }
    else if (!strcmp(type, "point")) { a->type = OSTEON_ATTACHMENT_POINT; a->x = osteon__jnum(j, "x", 0); a->y = osteon__jnum(j, "y", 0); a->rotation = osteon__jnum(j, "rotation", 0); }
    else if (!strcmp(type, "clipping")) {
        a->type = OSTEON_ATTACHMENT_CLIPPING; a->end_slot = osteon__dstr(d, osteon__jstr(j, "end", ""));
        a->end_slot_index = *a->end_slot ? osteon_skeleton_data_find_slot(d, a->end_slot) : -1;
        osteon__read_vertices(d, j, a, osteon__jint(j, "vertexCount", 0) * 2);
    } else { osteon__warn(d, "Unknown attachment type ", type, NULL); return NULL; }
    return a;
}

static void osteon__read_curve(osteon_skeleton_data* d, const osteon__jv* kj, osteon_key* k) {
    const osteon__jv* c = osteon__jget(kj, "curve");
    if (!c) return;
    if (c->type == OSTEON__J_STR) { if (!strcmp(c->str, "stepped")) k->curve = OSTEON_CURVE_STEPPED; }
    else if (c->type == OSTEON__J_ARR) { k->curve = OSTEON_CURVE_BEZIER; k->bezier = osteon__floats(d, c, &k->bezier_count); }
}

static osteon_key* osteon__keys(osteon_skeleton_data* d, const osteon__jv* arr, int* count) {
    osteon_key* keys; int i;
    *count = osteon__jis_arr(arr) ? arr->n : 0;
    keys = (osteon_key*)osteon__dalloc(d, sizeof(osteon_key) * (size_t)(*count ? *count : 1));
    for (i = 0; i < *count; i++) {
        keys[i].time = osteon__jnum(&arr->items[i], "time", 0);
        keys[i].sval = ""; keys[i].sval2 = ""; keys[i].volume = 1;
    }
    return keys;
}

typedef struct osteon__tlvec { osteon_timeline* items; int count, cap; } osteon__tlvec;
static osteon_timeline* osteon__tl_push(osteon__tlvec* v) {
    if (v->count == v->cap) {
        int cap = v->cap ? v->cap * 2 : 8;
        osteon_timeline* items = (osteon_timeline*)realloc(v->items, sizeof(osteon_timeline) * (size_t)cap);
        if (!items) return NULL;
        v->items = items; v->cap = cap;
    }
    memset(&v->items[v->count], 0, sizeof(osteon_timeline));
    v->items[v->count].skin = ""; v->items[v->count].attachment = "";
    return &v->items[v->count++];
}

static void osteon__curve_timeline(osteon_skeleton_data* d, osteon__tlvec* list, int type, int target, const osteon__jv* arr,
                                   const char* const* fields, const float* defs, int nfields) {
    osteon_timeline* tl = osteon__tl_push(list); int i, f;
    if (!tl) return;
    tl->type = type; tl->target = target;
    tl->keys = osteon__keys(d, arr, &tl->keys_count);
    for (i = 0; i < tl->keys_count; i++) {
        for (f = 0; f < nfields; f++) tl->keys[i].v[f] = osteon__jnum(&arr->items[i], fields[f], defs[f]);
        osteon__read_curve(d, &arr->items[i], &tl->keys[i]);
    }
}

static void osteon__color_timeline(osteon_skeleton_data* d, osteon__tlvec* list, int type, int target, const osteon__jv* arr) {
    int alpha = type == OSTEON_TL_RGBA || type == OSTEON_TL_RGBA2, two = type == OSTEON_TL_RGBA2 || type == OSTEON_TL_RGB2, i;
    osteon_timeline* tl = osteon__tl_push(list);
    if (!tl) return;
    tl->type = type; tl->target = target;
    tl->keys = osteon__keys(d, arr, &tl->keys_count);
    for (i = 0; i < tl->keys_count; i++) {
        const osteon__jv* kj = &arr->items[i];
        osteon_key* k = &tl->keys[i];
        osteon_color light = osteon__color(osteon__jstr(kj, two ? "light" : "color", ""), "ffffffff");
        int o = 3;
        k->v[0] = light.r; k->v[1] = light.g; k->v[2] = light.b;
        if (alpha) { k->v[3] = light.a; o = 4; }
        if (two) { osteon_color dark = osteon__color(osteon__jstr(kj, "dark", ""), "000000ff"); k->v[o] = dark.r; k->v[o + 1] = dark.g; k->v[o + 2] = dark.b; }
        osteon__read_curve(d, kj, k);
    }
}

static void osteon__read_animation(osteon_skeleton_data* d, osteon_animation* anim, const char* name, const osteon__jv* aj) {
    static const char* const V[] = {"value"};
    static const char* const XY[] = {"x", "y"};
    static const char* const IKF[] = {"mix", "softness"};
    static const char* const TF[] = {"mixRotate", "mixX", "mixY", "mixScaleX", "mixScaleY", "mixShearY"};
    static const float D0[] = {0, 0}, D1[] = {1, 1}, DIK[] = {1, 0}, DT[] = {1, 1, 1, 1, 1, 1};
    static const char* const DEFORM_KEYS[] = {"attachments", "deform"};
    osteon__tlvec list = {NULL, 0, 0};
    const osteon__jv* m; int i, t, dk;
    anim->name = osteon__dstr(d, name);
    if (osteon__jis_obj(m = osteon__jget(aj, "bones"))) {
        for (i = 0; i < m->n; i++) {
            int bone = osteon_skeleton_data_find_bone(d, m->keys[i]);
            const osteon__jv* tls = &m->items[i];
            if (bone < 0) { osteon__warn(d, "Animation ", name, ": unknown bone"); continue; }
            if (!osteon__jis_obj(tls)) continue;
            for (t = 0; t < tls->n; t++) {
                const char* tn = tls->keys[t]; const osteon__jv* arr = &tls->items[t];
                if (!strcmp(tn, "rotate")) osteon__curve_timeline(d, &list, OSTEON_TL_ROTATE, bone, arr, V, D0, 1);
                else if (!strcmp(tn, "translate")) osteon__curve_timeline(d, &list, OSTEON_TL_TRANSLATE, bone, arr, XY, D0, 2);
                else if (!strcmp(tn, "translatex")) osteon__curve_timeline(d, &list, OSTEON_TL_TRANSLATE_X, bone, arr, V, D0, 1);
                else if (!strcmp(tn, "translatey")) osteon__curve_timeline(d, &list, OSTEON_TL_TRANSLATE_Y, bone, arr, V, D0, 1);
                else if (!strcmp(tn, "scale")) osteon__curve_timeline(d, &list, OSTEON_TL_SCALE, bone, arr, XY, D1, 2);
                else if (!strcmp(tn, "scalex")) osteon__curve_timeline(d, &list, OSTEON_TL_SCALE_X, bone, arr, V, D1, 1);
                else if (!strcmp(tn, "scaley")) osteon__curve_timeline(d, &list, OSTEON_TL_SCALE_Y, bone, arr, V, D1, 1);
                else if (!strcmp(tn, "shear")) osteon__curve_timeline(d, &list, OSTEON_TL_SHEAR, bone, arr, XY, D0, 2);
                else if (!strcmp(tn, "shearx")) osteon__curve_timeline(d, &list, OSTEON_TL_SHEAR_X, bone, arr, V, D0, 1);
                else if (!strcmp(tn, "sheary")) osteon__curve_timeline(d, &list, OSTEON_TL_SHEAR_Y, bone, arr, V, D0, 1);
                else if (!strcmp(tn, "inherit")) {
                    osteon_timeline* tl = osteon__tl_push(&list); int k;
                    if (!tl) continue;
                    tl->type = OSTEON_TL_INHERIT; tl->target = bone;
                    tl->keys = osteon__keys(d, arr, &tl->keys_count);
                    for (k = 0; k < tl->keys_count; k++) tl->keys[k].int_value = osteon__inherit(osteon__jstr(&arr->items[k], "inherit", "normal"));
                } else osteon__warn(d, "Unsupported bone timeline ", tn, NULL);
            }
        }
    }
    if (osteon__jis_obj(m = osteon__jget(aj, "slots"))) {
        for (i = 0; i < m->n; i++) {
            int slot = osteon_skeleton_data_find_slot(d, m->keys[i]);
            const osteon__jv* tls = &m->items[i];
            if (slot < 0) { osteon__warn(d, "Animation ", name, ": unknown slot"); continue; }
            if (!osteon__jis_obj(tls)) continue;
            for (t = 0; t < tls->n; t++) {
                const char* tn = tls->keys[t]; const osteon__jv* arr = &tls->items[t];
                if (!strcmp(tn, "attachment")) {
                    osteon_timeline* tl = osteon__tl_push(&list); int k;
                    if (!tl) continue;
                    tl->type = OSTEON_TL_ATTACHMENT; tl->target = slot;
                    tl->keys = osteon__keys(d, arr, &tl->keys_count);
                    for (k = 0; k < tl->keys_count; k++) tl->keys[k].sval = osteon__dstr(d, osteon__jstr(&arr->items[k], "name", ""));
                } else if (!strcmp(tn, "rgba")) osteon__color_timeline(d, &list, OSTEON_TL_RGBA, slot, arr);
                else if (!strcmp(tn, "rgb")) osteon__color_timeline(d, &list, OSTEON_TL_RGB, slot, arr);
                else if (!strcmp(tn, "alpha")) osteon__curve_timeline(d, &list, OSTEON_TL_ALPHA, slot, arr, V, D1, 1);
                else if (!strcmp(tn, "rgba2")) osteon__color_timeline(d, &list, OSTEON_TL_RGBA2, slot, arr);
                else if (!strcmp(tn, "rgb2")) osteon__color_timeline(d, &list, OSTEON_TL_RGB2, slot, arr);
                else if (!strcmp(tn, "sequence")) {
                    osteon_timeline* tl = osteon__tl_push(&list); int k;
                    if (!tl) continue;
                    tl->type = OSTEON_TL_SEQUENCE; tl->target = slot;
                    tl->keys = osteon__keys(d, arr, &tl->keys_count);
                    for (k = 0; k < tl->keys_count; k++) {
                        const osteon__jv* kj = &arr->items[k];
                        tl->keys[k].int_value = osteon__jint(kj, "index", 0); tl->keys[k].sval = osteon__dstr(d, osteon__jstr(kj, "mode", "hold"));
                        tl->keys[k].v[0] = osteon__jnum(kj, "delay", 0);
                    }
                } else osteon__warn(d, "Unsupported slot timeline ", tn, NULL);
            }
        }
    }
    if (osteon__jis_obj(m = osteon__jget(aj, "ik"))) {
        for (i = 0; i < m->n; i++) {
            int idx = -1, c, k; osteon_timeline* tl;
            for (c = 0; c < d->ik_count; c++) if (!strcmp(d->ik[c].name, m->keys[i])) idx = c;
            if (idx < 0) continue;
            osteon__curve_timeline(d, &list, OSTEON_TL_IK, idx, &m->items[i], IKF, DIK, 2);
            tl = &list.items[list.count - 1];
            for (k = 0; k < tl->keys_count; k++) {
                const osteon__jv* kj = &m->items[i].items[k];
                tl->keys[k].flag1 = osteon__jbool(kj, "bendPositive", 1); tl->keys[k].flag2 = osteon__jbool(kj, "compress", 0); tl->keys[k].flag3 = osteon__jbool(kj, "stretch", 0);
            }
        }
    }
    if (osteon__jis_obj(m = osteon__jget(aj, "transform"))) {
        for (i = 0; i < m->n; i++) {
            int idx = -1, c, k; osteon_timeline* tl;
            for (c = 0; c < d->transforms_count; c++) if (!strcmp(d->transforms[c].name, m->keys[i])) idx = c;
            if (idx < 0) continue;
            osteon__curve_timeline(d, &list, OSTEON_TL_TRANSFORM, idx, &m->items[i], TF, DT, 6);
            tl = &list.items[list.count - 1];
            for (k = 0; k < tl->keys_count; k++) {
                const osteon__jv* kj = &m->items[i].items[k];
                if (!osteon__jget(kj, "mixY")) tl->keys[k].v[2] = tl->keys[k].v[1];
                if (!osteon__jget(kj, "mixScaleY")) tl->keys[k].v[4] = tl->keys[k].v[3];
            }
        }
    }
    /* Deform lives under "attachments" (4.2) or "deform" (4.0/4.1): skin -> slot -> attachment. */
    for (dk = 0; dk < 2; dk++) {
        int s, sl, at;
        m = osteon__jget(aj, DEFORM_KEYS[dk]);
        if (!osteon__jis_obj(m)) continue;
        for (s = 0; s < m->n; s++) {
            int si = osteon_skeleton_data_find_skin(d, m->keys[s]);
            const osteon__jv* sm = &m->items[s];
            if (si < 0 || !osteon__jis_obj(sm)) continue;
            for (sl = 0; sl < sm->n; sl++) {
                int slot = osteon_skeleton_data_find_slot(d, sm->keys[sl]);
                const osteon__jv* am = &sm->items[sl];
                if (slot < 0 || !osteon__jis_obj(am)) continue;
                for (at = 0; at < am->n; at++) {
                    const osteon__jv* arr = &am->items[at];
                    osteon_attachment* att; const osteon_attachment* geom; osteon_timeline* tl; int length, k;
                    if (dk == 0) { if (!osteon__jis_obj(arr) || !osteon__jget(arr, "deform")) continue; arr = osteon__jget(arr, "deform"); }
                    if (!osteon__jis_arr(arr)) continue;
                    att = osteon__skin_get(&d->skins[si], slot, am->keys[at]);
                    if (!att) continue;
                    geom = att->type == OSTEON_ATTACHMENT_LINKED_MESH ? att->parent_geometry : att;
                    if (!geom) continue;
                    length = osteon__deform_length(geom);
                    tl = osteon__tl_push(&list);
                    if (!tl) continue;
                    tl->type = OSTEON_TL_DEFORM; tl->target = slot; tl->skin = osteon__dstr(d, m->keys[s]); tl->attachment = osteon__dstr(d, am->keys[at]);
                    tl->deform_length = length;
                    tl->keys = osteon__keys(d, arr, &tl->keys_count);
                    for (k = 0; k < tl->keys_count; k++) {
                        const osteon__jv* kj = &arr->items[k];
                        const osteon__jv* verts = osteon__jget(kj, "vertices");
                        int off = osteon__jint(kj, "offset", 0), n;
                        if (off < 0) off = 0;
                        tl->keys[k].deform = (float*)osteon__dalloc(d, sizeof(float) * (size_t)(length ? length : 1));
                        if (osteon__jis_arr(verts))
                            for (n = 0; n < verts->n; n++) if (off + n < length) tl->keys[k].deform[off + n] = (float)osteon__jitem_num(&verts->items[n]);
                        osteon__read_curve(d, kj, &tl->keys[k]);
                    }
                }
            }
        }
    }
    if (osteon__jis_arr(m = osteon__jget(aj, "drawOrder"))) {
        int n = d->slots_count, k;
        osteon_timeline* tl = osteon__tl_push(&list);
        if (tl) {
            int* order = (int*)malloc(sizeof(int) * (size_t)(n ? n : 1));
            int* unchanged = (int*)malloc(sizeof(int) * (size_t)(n ? n : 1));
            tl->type = OSTEON_TL_DRAW_ORDER;
            tl->keys = osteon__keys(d, m, &tl->keys_count);
            for (k = 0; k < tl->keys_count && order && unchanged; k++) {
                const osteon__jv* offs = osteon__jget(&m->items[k], "offsets");
                int orig = 0, uc = 0, o, ok = 1;
                if (!osteon__jis_arr(offs)) continue;
                for (o = 0; o < n; o++) order[o] = -1;
                for (o = 0; o < offs->n; o++) {
                    const osteon__jv* oj = &offs->items[o];
                    int si = osteon_skeleton_data_find_slot(d, osteon__jstr(oj, "slot", "")), pos;
                    if (si < 0) continue;
                    while (orig != si && orig < n) unchanged[uc++] = orig++;
                    pos = orig + osteon__jint(oj, "offset", 0);
                    if (pos >= 0 && pos < n) order[pos] = orig;
                    orig++;
                }
                while (orig < n) unchanged[uc++] = orig++;
                for (o = n - 1; o >= 0; o--) if (order[o] == -1 && uc > 0) order[o] = unchanged[--uc];
                for (o = 0; o < n; o++) if (order[o] == -1) ok = 0;
                if (ok) { tl->keys[k].draw_order = (int*)osteon__dalloc(d, sizeof(int) * (size_t)(n ? n : 1)); memcpy(tl->keys[k].draw_order, order, sizeof(int) * (size_t)n); }
            }
            free(order); free(unchanged);
        }
    }
    if (osteon__jis_arr(m = osteon__jget(aj, "events"))) {
        osteon_timeline* tl = osteon__tl_push(&list); int k;
        if (tl) {
            tl->type = OSTEON_TL_EVENT;
            tl->keys = osteon__keys(d, m, &tl->keys_count);
            for (k = 0; k < tl->keys_count; k++) {
                const osteon__jv* kj = &m->items[k]; osteon_key* key = &tl->keys[k];
                key->sval = osteon__dstr(d, osteon__jstr(kj, "name", ""));
                if (osteon__jget(kj, "int")) { key->flag1 = 1; key->int_value = osteon__jint(kj, "int", 0); }
                if (osteon__jget(kj, "float")) { key->flag2 = 1; key->v[0] = osteon__jnum(kj, "float", 0); }
                if (osteon__jget(kj, "string")) { key->flag3 = 1; key->sval2 = osteon__dstr(d, osteon__jstr(kj, "string", "")); }
                key->volume = osteon__jnum(kj, "volume", 1); key->balance = osteon__jnum(kj, "balance", 0);
            }
        }
    }
    anim->timelines_count = list.count;
    anim->timelines = (osteon_timeline*)osteon__dalloc(d, sizeof(osteon_timeline) * (size_t)(list.count ? list.count : 1));
    if (list.count && anim->timelines) memcpy(anim->timelines, list.items, sizeof(osteon_timeline) * (size_t)list.count);
    free(list.items);
    for (t = 0; t < anim->timelines_count; t++) {
        osteon_timeline* tl = &anim->timelines[t]; int a, b;
        for (a = 1; a < tl->keys_count; a++) { /* stable insertion sort by time */
            osteon_key k = tl->keys[a];
            for (b = a - 1; b >= 0 && tl->keys[b].time > k.time; b--) tl->keys[b + 1] = tl->keys[b];
            tl->keys[b + 1] = k;
        }
        for (a = 0; a < tl->keys_count; a++) if (tl->keys[a].time > anim->duration) anim->duration = tl->keys[a].time;
    }
}

static int osteon__load(osteon_skeleton_data* d, const osteon__jv* root, char* err, size_t errsize) {
    const osteon__jv *sk, *arr, *m;
    int i, k;
    if (!osteon__jis_obj(root)) { snprintf(err, errsize, "Not a skeleton JSON object"); return 0; }
    sk = osteon__jget(root, "skeleton");
    d->name = "skeleton";
    d->version = osteon__dstr(d, osteon__jstr(sk, "spine", ""));
    d->fps = osteon__jnum(sk, "fps", 30);
    if (d->version[0] == '3') { snprintf(err, errsize, "Osteon2D runtimes read 4.x skeleton data; re-export this skeleton from Osteon2D."); return 0; }

    arr = osteon__jget(root, "bones");
    k = osteon__jis_arr(arr) ? arr->n : 0;
    d->bones = (osteon_bone_data*)osteon__dalloc(d, sizeof(osteon_bone_data) * (size_t)(k ? k : 1));
    for (i = 0; i < k; i++) {
        const osteon__jv* bj = &arr->items[i]; osteon_bone_data* b = &d->bones[d->bones_count];
        const char* parent = osteon__jstr(bj, "parent", "");
        b->name = osteon__dstr(d, osteon__jstr(bj, "name", "")); b->parent = -1;
        if (*parent) { b->parent = osteon_skeleton_data_find_bone(d, parent); if (b->parent < 0) { snprintf(err, errsize, "Parent bone not found: %s", parent); return 0; } }
        b->length = osteon__jnum(bj, "length", 0); b->x = osteon__jnum(bj, "x", 0); b->y = osteon__jnum(bj, "y", 0); b->rotation = osteon__jnum(bj, "rotation", 0);
        b->scale_x = osteon__jnum(bj, "scaleX", 1); b->scale_y = osteon__jnum(bj, "scaleY", 1); b->shear_x = osteon__jnum(bj, "shearX", 0); b->shear_y = osteon__jnum(bj, "shearY", 0);
        b->inherit = osteon__inherit(osteon__jstr(bj, "inherit", osteon__jstr(bj, "transform", "normal")));
        b->skin_required = osteon__jbool(bj, "skin", 0);
        d->bones_count++;
    }
    if (d->bones_count == 0) { d->bones[0].name = "root"; d->bones[0].parent = -1; d->bones[0].scale_x = d->bones[0].scale_y = 1; d->bones_count = 1; }

    arr = osteon__jget(root, "slots");
    k = osteon__jis_arr(arr) ? arr->n : 0;
    d->slots = (osteon_slot_data*)osteon__dalloc(d, sizeof(osteon_slot_data) * (size_t)(k ? k : 1));
    for (i = 0; i < k; i++) {
        const osteon__jv* sj = &arr->items[i]; osteon_slot_data* s = &d->slots[d->slots_count];
        s->name = osteon__dstr(d, osteon__jstr(sj, "name", ""));
        s->bone = osteon_skeleton_data_find_bone(d, osteon__jstr(sj, "bone", ""));
        if (s->bone < 0) { snprintf(err, errsize, "Slot bone not found for slot %s", s->name); return 0; }
        s->color = osteon__color(osteon__jstr(sj, "color", ""), "ffffffff");
        s->dark.r = s->dark.g = s->dark.b = 0; s->dark.a = 1;
        if (osteon__jget(sj, "dark")) { s->has_dark = 1; s->dark = osteon__color(osteon__jstr(sj, "dark", ""), "000000ff"); }
        s->attachment = osteon__dstr(d, osteon__jstr(sj, "attachment", ""));
        s->blend = osteon__blend(osteon__jstr(sj, "blend", "normal"));
        d->slots_count++;
    }

    arr = osteon__jget(root, "ik");
    k = osteon__jis_arr(arr) ? arr->n : 0;
    d->ik = (osteon_ik_data*)osteon__dalloc(d, sizeof(osteon_ik_data) * (size_t)(k ? k : 1));
    for (i = 0; i < k; i++) {
        const osteon__jv* cj = &arr->items[i]; osteon_ik_data* c = &d->ik[d->ik_count];
        c->name = osteon__dstr(d, osteon__jstr(cj, "name", "")); c->order = osteon__jint(cj, "order", 0); c->skin_required = osteon__jbool(cj, "skin", 0);
        c->bones = osteon__bone_list(d, osteon__jget(cj, "bones"), &c->bones_count);
        c->target = osteon_skeleton_data_find_bone(d, osteon__jstr(cj, "target", ""));
        c->mix = osteon__jnum(cj, "mix", 1); c->softness = osteon__jnum(cj, "softness", 0); c->bend_direction = osteon__jbool(cj, "bendPositive", 1) ? 1 : -1;
        c->compress = osteon__jbool(cj, "compress", 0); c->stretch = osteon__jbool(cj, "stretch", 0); c->uniform = osteon__jbool(cj, "uniform", 0);
        if (c->bones_count == 0 || c->target < 0) { osteon__warn(d, "IK constraint ignored: ", c->name, NULL); continue; }
        d->ik_count++;
    }
    arr = osteon__jget(root, "transform");
    k = osteon__jis_arr(arr) ? arr->n : 0;
    d->transforms = (osteon_transform_data*)osteon__dalloc(d, sizeof(osteon_transform_data) * (size_t)(k ? k : 1));
    for (i = 0; i < k; i++) {
        const osteon__jv* cj = &arr->items[i]; osteon_transform_data* c = &d->transforms[d->transforms_count];
        c->name = osteon__dstr(d, osteon__jstr(cj, "name", "")); c->order = osteon__jint(cj, "order", 0); c->skin_required = osteon__jbool(cj, "skin", 0);
        c->bones = osteon__bone_list(d, osteon__jget(cj, "bones"), &c->bones_count);
        c->target = osteon_skeleton_data_find_bone(d, osteon__jstr(cj, "target", ""));
        c->local = osteon__jbool(cj, "local", 0); c->relative = osteon__jbool(cj, "relative", 0) || osteon__jbool(cj, "additive", 0);
        c->offset_rotation = osteon__jnum(cj, "rotation", 0); c->offset_x = osteon__jnum(cj, "x", 0); c->offset_y = osteon__jnum(cj, "y", 0);
        c->offset_scale_x = osteon__jnum(cj, "scaleX", 0); c->offset_scale_y = osteon__jnum(cj, "scaleY", 0); c->offset_shear_y = osteon__jnum(cj, "shearY", 0);
        c->mix_rotate = osteon__jnum(cj, "mixRotate", 1); c->mix_x = osteon__jnum(cj, "mixX", 1); c->mix_y = osteon__jnum(cj, "mixY", c->mix_x);
        c->mix_scale_x = osteon__jnum(cj, "mixScaleX", 1); c->mix_scale_y = osteon__jnum(cj, "mixScaleY", c->mix_scale_x); c->mix_shear_y = osteon__jnum(cj, "mixShearY", 1);
        if (osteon__jget(cj, "properties")) osteon__warn(d, "Transform constraint '", c->name, "' uses 4.3 property links, which this runtime does not apply yet");
        if (c->bones_count == 0 || c->target < 0) { osteon__warn(d, "Transform constraint ignored: ", c->name, NULL); continue; }
        d->transforms_count++;
    }
    {
        static const char* const unsupported[] = {"path", "physics", "slider"};
        for (i = 0; i < 3; i++) {
            const osteon__jv* u = osteon__jget(root, unsupported[i]);
            if (osteon__jis_arr(u) && u->n > 0) osteon__warn(d, "'", unsupported[i], "' constraints are not supported by this runtime yet; their bones keep the animated pose");
        }
    }

    arr = osteon__jget(root, "skins");
    k = osteon__jis_arr(arr) ? arr->n : 0;
    d->skins = (osteon_skin_data*)osteon__dalloc(d, sizeof(osteon_skin_data) * (size_t)(k ? k : 1));
    for (i = 0; i < k; i++) {
        static const char* const ckeys[] = {"ik", "transform", "path", "physics", "slider", "constraints"};
        const osteon__jv* sj = &arr->items[i]; osteon_skin_data* skin = &d->skins[d->skins_count++];
        const osteon__jv* atts = osteon__jget(sj, "attachments");
        int c, total = 0, s, a;
        skin->name = osteon__dstr(d, osteon__jstr(sj, "name", ""));
        skin->bones = osteon__bone_list(d, osteon__jget(sj, "bones"), &skin->bones_count);
        for (c = 0; c < 6; c++) { const osteon__jv* l = osteon__jget(sj, ckeys[c]); if (osteon__jis_arr(l)) total += l->n; }
        skin->constraints = (const char**)osteon__dalloc(d, sizeof(char*) * (size_t)(total ? total : 1));
        for (c = 0; c < 6; c++) {
            const osteon__jv* l = osteon__jget(sj, ckeys[c]);
            if (osteon__jis_arr(l)) for (a = 0; a < l->n; a++) skin->constraints[skin->constraints_count++] = osteon__dstr(d, l->items[a].type == OSTEON__J_STR ? l->items[a].str : "");
        }
        total = 0;
        if (osteon__jis_obj(atts)) for (s = 0; s < atts->n; s++) if (osteon__jis_obj(&atts->items[s])) total += atts->items[s].n;
        skin->entries = (osteon_skin_entry*)osteon__dalloc(d, sizeof(osteon_skin_entry) * (size_t)(total ? total : 1));
        if (osteon__jis_obj(atts)) {
            for (s = 0; s < atts->n; s++) {
                int slot = osteon_skeleton_data_find_slot(d, atts->keys[s]);
                const osteon__jv* sa = &atts->items[s];
                if (slot < 0) { osteon__warn(d, "Skin '", skin->name, "': unknown slot"); continue; }
                if (!osteon__jis_obj(sa)) continue;
                for (a = 0; a < sa->n; a++) {
                    osteon_attachment* att = osteon__read_attachment(d, &sa->items[a], sa->keys[a]);
                    osteon_attachment* existing;
                    if (!att) continue;
                    existing = osteon__skin_get(skin, slot, att->name);
                    if (existing) { int e; for (e = 0; e < skin->entries_count; e++) if (skin->entries[e].attachment == existing) skin->entries[e].attachment = att; continue; }
                    skin->entries[skin->entries_count].slot = slot; skin->entries[skin->entries_count].name = att->name;
                    skin->entries[skin->entries_count].attachment = att; skin->entries_count++;
                }
            }
        }
    }
    i = osteon_skeleton_data_find_skin(d, "default");
    if (i > 0) { osteon_skin_data s0 = d->skins[i]; memmove(&d->skins[1], &d->skins[0], sizeof(osteon_skin_data) * (size_t)i); d->skins[0] = s0; }
    if (d->skins_count == 0) { d->skins[0].name = "default"; d->skins_count = 1; }
    /* Linked meshes use the geometry of their parent mesh (looked up in the same slot). */
    for (i = 0; i < d->skins_count; i++) {
        osteon_skin_data* s = &d->skins[i];
        for (k = 0; k < s->entries_count; k++) {
            osteon_attachment* a = s->entries[k].attachment;
            if (a->type != OSTEON_ATTACHMENT_LINKED_MESH) continue;
            a->parent_geometry = osteon_skeleton_data_find_attachment(d, *a->parent_skin ? osteon_skeleton_data_find_skin(d, a->parent_skin) : 0, s->entries[k].slot, a->parent_mesh);
            if (a->parent_geometry && a->parent_geometry->type == OSTEON_ATTACHMENT_LINKED_MESH) a->parent_geometry = NULL;
        }
    }

    m = osteon__jget(root, "events");
    if (osteon__jis_obj(m)) {
        d->events = (osteon_event_data*)osteon__dalloc(d, sizeof(osteon_event_data) * (size_t)(m->n ? m->n : 1));
        for (i = 0; i < m->n; i++) {
            const osteon__jv* ej = &m->items[i]; osteon_event_data* e = &d->events[d->events_count++];
            e->name = osteon__dstr(d, m->keys[i]); e->int_value = osteon__jint(ej, "int", 0); e->float_value = osteon__jnum(ej, "float", 0);
            e->string_value = osteon__dstr(d, osteon__jstr(ej, "string", "")); e->audio_path = osteon__dstr(d, osteon__jstr(ej, "audio", ""));
            e->volume = osteon__jnum(ej, "volume", 1); e->balance = osteon__jnum(ej, "balance", 0);
        }
    }
    m = osteon__jget(root, "animations");
    if (osteon__jis_obj(m)) {
        d->animations = (osteon_animation*)osteon__dalloc(d, sizeof(osteon_animation) * (size_t)(m->n ? m->n : 1));
        for (i = 0; i < m->n; i++) osteon__read_animation(d, &d->animations[d->animations_count++], m->keys[i], &m->items[i]);
    }
    return 1;
}

osteon_skeleton_data* osteon_skeleton_data_load_json(const char* json, size_t length, char* error, size_t error_size) {
    char dummy[8];
    osteon__jp jp; osteon__jv root; osteon_skeleton_data* d;
    if (!error) { error = dummy; error_size = sizeof dummy; }
    if (error_size) error[0] = 0;
    jp.p = json; jp.end = json + length; jp.err = NULL;
    if (length >= 3 && (unsigned char)json[0] == 0xEF && (unsigned char)json[1] == 0xBB && (unsigned char)json[2] == 0xBF) jp.p += 3;
    if (!osteon__jparse(&jp, &root, 0)) {
        snprintf(error, error_size, "Invalid JSON (%s) at byte %d", jp.err ? jp.err : "?", (int)(jp.p - json));
        osteon__jfree(&root);
        return NULL;
    }
    d = (osteon_skeleton_data*)calloc(1, sizeof(osteon_skeleton_data));
    if (!d) { osteon__jfree(&root); snprintf(error, error_size, "Out of memory"); return NULL; }
    if (!osteon__load(d, &root, error, error_size)) { osteon__jfree(&root); osteon_skeleton_data_free(d); return NULL; }
    osteon__jfree(&root);
    return d;
}

char* osteon_read_file(const char* path, size_t* length) {
    FILE* f = NULL; long n; char* buf;
#if defined(_MSC_VER)
    if (fopen_s(&f, path, "rb") != 0) f = NULL;
#else
    f = fopen(path, "rb");
#endif
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    buf = (char*)malloc((size_t)n + 1);
    if (buf && fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); buf = NULL; }
    fclose(f);
    if (!buf) return NULL;
    buf[n] = 0;
    if (length) *length = (size_t)n;
    return buf;
}

osteon_skeleton_data* osteon_skeleton_data_load_file(const char* path, char* error, size_t error_size) {
    size_t n; char* text = osteon_read_file(path, &n); osteon_skeleton_data* d;
    if (!text) { if (error && error_size) snprintf(error, error_size, "Cannot read %s", path); return NULL; }
    d = osteon_skeleton_data_load_json(text, n, error, error_size);
    free(text);
    return d;
}

void osteon_skeleton_data_free(osteon_skeleton_data* d) {
    int i;
    if (!d) return;
    for (i = 0; i < d->allocs_count_; i++) free(d->allocs_[i]);
    free(d->allocs_); free((void*)d->warnings); free(d);
}

/* ---------------------------------------------------------------- skeleton */

enum { OSTEON__CACHE_BONE, OSTEON__CACHE_IK, OSTEON__CACHE_TRANSFORM };

static float osteon__wrap_deg(float d) { d = fmodf(d, 360); if (d > 180) d -= 360; else if (d <= -180) d += 360; return d; }
static float osteon__wrap_rad(float r) { if (r > OSTEON__PI) return r - 2 * (float)OSTEON__PI; if (r < -OSTEON__PI) return r + 2 * (float)OSTEON__PI; return r; }
static float osteon__atan2_deg(float y, float x) { return (float)(atan2(y, x) * OSTEON__RAD_DEG); }

osteon_skeleton* osteon_skeleton_create(const osteon_skeleton_data* data) {
    osteon_skeleton* sk = (osteon_skeleton*)calloc(1, sizeof(osteon_skeleton)); int i;
    if (!sk) return NULL;
    sk->data = data;
    sk->bones_count = data->bones_count; sk->slots_count = data->slots_count;
    sk->bones = (osteon_bone*)calloc((size_t)(data->bones_count ? data->bones_count : 1), sizeof(osteon_bone));
    sk->slots = (osteon_slot*)calloc((size_t)(data->slots_count ? data->slots_count : 1), sizeof(osteon_slot));
    sk->draw_order = (int*)calloc((size_t)(data->slots_count ? data->slots_count : 1), sizeof(int));
    sk->ik = (osteon_ik_state*)calloc((size_t)(data->ik_count ? data->ik_count : 1), sizeof(osteon_ik_state));
    sk->transforms = (osteon_transform_state*)calloc((size_t)(data->transforms_count ? data->transforms_count : 1), sizeof(osteon_transform_state));
    sk->cache_ = (int*)calloc((size_t)(data->bones_count + data->ik_count + data->transforms_count + 1) * 2, sizeof(int));
    if (!sk->bones || !sk->slots || !sk->draw_order || !sk->ik || !sk->transforms || !sk->cache_) { osteon_skeleton_free(sk); return NULL; }
    for (i = 0; i < sk->bones_count; i++) {
        osteon_bone* b = &sk->bones[i]; int c, n = 0;
        b->index = i; b->parent = data->bones[i].parent; b->scale_x = b->scale_y = 1; b->a = b->d = 1; b->active = 1;
        for (c = 0; c < data->bones_count; c++) if (data->bones[c].parent == i) n++;
        b->children = (int*)calloc((size_t)(n ? n : 1), sizeof(int));
        for (c = 0; c < data->bones_count; c++) if (data->bones[c].parent == i) b->children[b->children_count++] = c;
    }
    for (i = 0; i < sk->slots_count; i++) {
        sk->slots[i].index = i; sk->slots[i].bone = data->slots[i].bone; sk->slots[i].attachment = ""; sk->slots[i].deform_for = "";
        sk->slots[i].sequence_index = -1; sk->draw_order[i] = i;
    }
    for (i = 0; i < data->ik_count; i++) sk->ik[i].active = 1;
    for (i = 0; i < data->transforms_count; i++) sk->transforms[i].active = 1;
    sk->scale_x = sk->scale_y = 1; sk->color.r = sk->color.g = sk->color.b = sk->color.a = 1;
    osteon_skeleton_update_cache(sk);
    osteon_skeleton_set_to_setup_pose(sk);
    return sk;
}

void osteon_skeleton_free(osteon_skeleton* sk) {
    int i;
    if (!sk) return;
    if (sk->bones) for (i = 0; i < sk->bones_count; i++) free(sk->bones[i].children);
    if (sk->slots) for (i = 0; i < sk->slots_count; i++) free(sk->slots[i].deform);
    free(sk->bones); free(sk->slots); free(sk->draw_order); free(sk->ik); free(sk->transforms); free(sk->cache_); free(sk);
}

int osteon_skeleton_set_skin_by_name(osteon_skeleton* sk, const char* name) {
    int i = osteon_skeleton_data_find_skin(sk->data, name);
    if (i < 0) return 0;
    sk->skin = i;
    osteon_skeleton_update_cache(sk);
    osteon_skeleton_set_slots_to_setup_pose(sk);
    return 1;
}

static void osteon__sort_bone(osteon_skeleton* sk, int i) {
    osteon_bone* b;
    if (i < 0) return;
    b = &sk->bones[i];
    if (b->sorted) return;
    if (b->parent >= 0) osteon__sort_bone(sk, b->parent);
    b->sorted = 1;
    sk->cache_[sk->cache_count_ * 2] = OSTEON__CACHE_BONE; sk->cache_[sk->cache_count_ * 2 + 1] = i; sk->cache_count_++;
}
static void osteon__sort_reset(osteon_skeleton* sk, const int* list, int n) {
    int i;
    for (i = 0; i < n; i++) {
        osteon_bone* b = &sk->bones[list[i]];
        if (!b->active) continue;
        if (b->sorted) osteon__sort_reset(sk, b->children, b->children_count);
        b->sorted = 0;
    }
}
static int osteon__contains_int(const int* list, int n, int v) { int i; for (i = 0; i < n; i++) if (list[i] == v) return 1; return 0; }
static int osteon__contains_str(const char* const* list, int n, const char* v) { int i; for (i = 0; i < n; i++) if (!strcmp(list[i], v)) return 1; return 0; }

void osteon_skeleton_update_cache(osteon_skeleton* sk) {
    const osteon_skeleton_data* data = sk->data;
    const osteon_skin_data* skin = sk->skin >= 0 && sk->skin < data->skins_count ? &data->skins[sk->skin] : NULL;
    int n = data->ik_count + data->transforms_count, i, j;
    int* order = (int*)malloc(sizeof(int) * (size_t)(n ? n : 1) * 3);
    int count = 0;
    sk->cache_count_ = 0;
    for (i = 0; i < sk->bones_count; i++) {
        osteon_bone* b = &sk->bones[i];
        b->active = !data->bones[i].skin_required || (skin && osteon__contains_int(skin->bones, skin->bones_count, i));
        if (b->parent >= 0 && !sk->bones[b->parent].active) b->active = 0;
        b->sorted = !b->active;
    }
    if (!order) return;
    for (i = 0; i < n; i++) { /* stable insertion sort by order */
        int ord = i < data->ik_count ? data->ik[i].order : data->transforms[i - data->ik_count].order;
        int type = i < data->ik_count ? OSTEON__CACHE_IK : OSTEON__CACHE_TRANSFORM;
        int idx = i < data->ik_count ? i : i - data->ik_count;
        int pos = count;
        while (pos > 0 && order[(pos - 1) * 3] > ord) pos--;
        memmove(&order[(pos + 1) * 3], &order[pos * 3], sizeof(int) * 3 * (size_t)(count - pos));
        order[pos * 3] = ord; order[pos * 3 + 1] = type; order[pos * 3 + 2] = idx;
        count++;
    }
    for (j = 0; j < count; j++) {
        int type = order[j * 3 + 1], idx = order[j * 3 + 2], act, k;
        if (type == OSTEON__CACHE_IK) {
            const osteon_ik_data* cd = &data->ik[idx];
            act = sk->bones[cd->target].active && (!cd->skin_required || (skin && osteon__contains_str(skin->constraints, skin->constraints_count, cd->name)));
            for (k = 0; k < cd->bones_count; k++) act = act && sk->bones[cd->bones[k]].active;
            sk->ik[idx].active = act;
            if (!act) continue;
            osteon__sort_bone(sk, cd->target);
            osteon__sort_bone(sk, cd->bones[0]);
            if (cd->bones_count == 1) {
                sk->cache_[sk->cache_count_ * 2] = OSTEON__CACHE_IK; sk->cache_[sk->cache_count_ * 2 + 1] = idx; sk->cache_count_++;
                osteon__sort_reset(sk, sk->bones[cd->bones[0]].children, sk->bones[cd->bones[0]].children_count);
            } else {
                int child = cd->bones[cd->bones_count - 1];
                osteon__sort_bone(sk, child);
                sk->cache_[sk->cache_count_ * 2] = OSTEON__CACHE_IK; sk->cache_[sk->cache_count_ * 2 + 1] = idx; sk->cache_count_++;
                osteon__sort_reset(sk, sk->bones[cd->bones[0]].children, sk->bones[cd->bones[0]].children_count);
                sk->bones[child].sorted = 1;
            }
        } else {
            const osteon_transform_data* cd = &data->transforms[idx];
            act = sk->bones[cd->target].active && (!cd->skin_required || (skin && osteon__contains_str(skin->constraints, skin->constraints_count, cd->name)));
            for (k = 0; k < cd->bones_count; k++) act = act && sk->bones[cd->bones[k]].active;
            sk->transforms[idx].active = act;
            if (!act) continue;
            osteon__sort_bone(sk, cd->target);
            for (k = 0; k < cd->bones_count; k++) { if (cd->local) osteon__sort_bone(sk, sk->bones[cd->bones[k]].parent); osteon__sort_bone(sk, cd->bones[k]); }
            sk->cache_[sk->cache_count_ * 2] = OSTEON__CACHE_TRANSFORM; sk->cache_[sk->cache_count_ * 2 + 1] = idx; sk->cache_count_++;
            for (k = 0; k < cd->bones_count; k++) osteon__sort_reset(sk, sk->bones[cd->bones[k]].children, sk->bones[cd->bones[k]].children_count);
            for (k = 0; k < cd->bones_count; k++) sk->bones[cd->bones[k]].sorted = 1;
        }
    }
    for (i = 0; i < sk->bones_count; i++) osteon__sort_bone(sk, i);
    free(order);
}

void osteon_skeleton_set_to_setup_pose(osteon_skeleton* sk) { osteon_skeleton_set_bones_to_setup_pose(sk); osteon_skeleton_set_slots_to_setup_pose(sk); }

void osteon_skeleton_set_bones_to_setup_pose(osteon_skeleton* sk) {
    int i;
    for (i = 0; i < sk->bones_count; i++) {
        osteon_bone* b = &sk->bones[i]; const osteon_bone_data* bd = &sk->data->bones[i];
        b->x = bd->x; b->y = bd->y; b->rotation = bd->rotation; b->scale_x = bd->scale_x; b->scale_y = bd->scale_y;
        b->shear_x = bd->shear_x; b->shear_y = bd->shear_y; b->inherit = bd->inherit;
    }
    for (i = 0; i < sk->data->ik_count; i++) {
        osteon_ik_state* s = &sk->ik[i]; const osteon_ik_data* c = &sk->data->ik[i];
        s->mix = c->mix; s->softness = c->softness; s->bend_direction = c->bend_direction; s->compress = c->compress; s->stretch = c->stretch;
    }
    for (i = 0; i < sk->data->transforms_count; i++) {
        osteon_transform_state* t = &sk->transforms[i]; const osteon_transform_data* c = &sk->data->transforms[i];
        t->mix_rotate = c->mix_rotate; t->mix_x = c->mix_x; t->mix_y = c->mix_y; t->mix_scale_x = c->mix_scale_x; t->mix_scale_y = c->mix_scale_y; t->mix_shear_y = c->mix_shear_y;
    }
}

void osteon_skeleton_set_slots_to_setup_pose(osteon_skeleton* sk) {
    int i;
    for (i = 0; i < sk->slots_count; i++) {
        osteon_slot* s = &sk->slots[i]; const osteon_slot_data* sd = &sk->data->slots[i];
        sk->draw_order[i] = i;
        s->color = sd->color; s->has_dark = sd->has_dark; s->dark = sd->dark;
        if (strcmp(s->attachment, sd->attachment)) { s->deform_count = 0; s->deform_for = ""; }
        s->attachment = sd->attachment;
        s->sequence_index = -1;
    }
}

static void osteon__parent_matrix(const osteon_skeleton* sk, const osteon_bone* bone, float* m) {
    if (bone->parent < 0) { m[0] = sk->scale_x; m[1] = 0; m[2] = 0; m[3] = sk->scale_y; m[4] = sk->x; m[5] = sk->y; return; }
    {
        const osteon_bone* p = &sk->bones[bone->parent];
        m[0] = p->a; m[1] = p->b; m[2] = p->c; m[3] = p->d; m[4] = p->world_x; m[5] = p->world_y;
    }
}

static void osteon__update_bone(osteon_skeleton* sk, osteon_bone* bone, float x, float y, float rot, float sx, float sy, float shx, float shy) {
    float skX = sk->scale_x, skY = sk->scale_y, pa, pb, pc, pd;
    const osteon_bone* p;
    bone->ax = x; bone->ay = y; bone->arotation = rot; bone->ascale_x = sx; bone->ascale_y = sy; bone->ashear_x = shx; bone->ashear_y = shy;
    if (bone->parent < 0) {
        double rx0 = (rot + shx) * OSTEON__DEG_RAD, ry0 = (rot + 90 + shy) * OSTEON__DEG_RAD;
        bone->a = (float)(cos(rx0) * sx * skX); bone->b = (float)(cos(ry0) * sy * skX);
        bone->c = (float)(sin(rx0) * sx * skY); bone->d = (float)(sin(ry0) * sy * skY);
        bone->world_x = x * skX + sk->x; bone->world_y = y * skY + sk->y;
        return;
    }
    p = &sk->bones[bone->parent];
    pa = p->a; pb = p->b; pc = p->c; pd = p->d;
    bone->world_x = pa * x + pb * y + p->world_x;
    bone->world_y = pc * x + pd * y + p->world_y;
    switch (bone->inherit) {
    case OSTEON_INHERIT_NORMAL: {
        double rx = (rot + shx) * OSTEON__DEG_RAD, ry = (rot + 90 + shy) * OSTEON__DEG_RAD;
        float la = (float)(cos(rx) * sx), lb = (float)(cos(ry) * sy), lc = (float)(sin(rx) * sx), ld = (float)(sin(ry) * sy);
        bone->a = pa * la + pb * lc; bone->b = pa * lb + pb * ld; bone->c = pc * la + pd * lc; bone->d = pc * lb + pd * ld;
        return;
    }
    case OSTEON_INHERIT_ONLY_TRANSLATION: {
        double rx = (rot + shx) * OSTEON__DEG_RAD, ry = (rot + 90 + shy) * OSTEON__DEG_RAD;
        bone->a = (float)(cos(rx) * sx); bone->b = (float)(cos(ry) * sy); bone->c = (float)(sin(rx) * sx); bone->d = (float)(sin(ry) * sy);
        break;
    }
    case OSTEON_INHERIT_NO_ROTATION_OR_REFLECTION: {
        float isx = 1 / skX, isy = 1 / skY, s, prx, la, lb, lc, ld;
        double rx, ry;
        pa *= isx; pc *= isy;
        s = pa * pa + pc * pc;
        if (s > 0.0001f) { s = fabsf(pa * pd * isy - pb * isx * pc) / s; pb = pc * s; pd = pa * s; prx = osteon__atan2_deg(pc, pa); }
        else { pa = 0; pc = 0; prx = 90 - osteon__atan2_deg(pd, pb); }
        rx = (rot + shx - prx) * OSTEON__DEG_RAD; ry = (rot + shy - prx + 90) * OSTEON__DEG_RAD;
        la = (float)(cos(rx) * sx); lb = (float)(cos(ry) * sy); lc = (float)(sin(rx) * sx); ld = (float)(sin(ry) * sy);
        bone->a = pa * la - pb * lc; bone->b = pa * lb - pb * ld; bone->c = pc * la + pd * lc; bone->d = pc * lb + pd * ld;
        break;
    }
    default: { /* NO_SCALE, NO_SCALE_OR_REFLECTION */
        double r = rot * OSTEON__DEG_RAD;
        float cs = (float)cos(r), sn = (float)sin(r);
        float za = (pa * cs + pb * sn) / skX, zc = (pc * cs + pd * sn) / skY, s, zb, zd, la, lb, lc, ld;
        s = sqrtf(za * za + zc * zc);
        if (s > 0.00001f) s = 1 / s;
        za *= s; zc *= s;
        s = sqrtf(za * za + zc * zc);
        if (bone->inherit == OSTEON_INHERIT_NO_SCALE && ((pa * pd - pb * pc < 0) != ((skX < 0) != (skY < 0)))) s = -s;
        r = OSTEON__PI / 2 + atan2(zc, za);
        zb = (float)(cos(r) * s); zd = (float)(sin(r) * s);
        la = (float)(cos(shx * OSTEON__DEG_RAD) * sx); lb = (float)(cos((90 + shy) * OSTEON__DEG_RAD) * sy);
        lc = (float)(sin(shx * OSTEON__DEG_RAD) * sx); ld = (float)(sin((90 + shy) * OSTEON__DEG_RAD) * sy);
        bone->a = za * la + zb * lc; bone->b = za * lb + zb * ld; bone->c = zc * la + zd * lc; bone->d = zc * lb + zd * ld;
    }
    }
    bone->a *= skX; bone->b *= skX; bone->c *= skY; bone->d *= skY;
}

static void osteon__decompose(float ra, float rb, float rc, float rd, float* out) { /* rotation, scaleX, scaleY, shearY */
    float sx = sqrtf(ra * ra + rc * rc), det = ra * rd - rb * rc, ly = sqrtf(rb * rb + rd * rd);
    if (sx > 0.0001f) {
        float rot = osteon__atan2_deg(rc, ra), sy = det < 0 ? -ly : ly;
        float yAngle = det < 0 ? osteon__atan2_deg(-rd, -rb) : osteon__atan2_deg(rd, rb);
        out[0] = rot; out[1] = sx; out[2] = sy; out[3] = ly > 0.0001f ? osteon__wrap_deg(yAngle - rot - 90) : 0;
        return;
    }
    out[0] = 90 - osteon__atan2_deg(rd, rb); out[1] = 0; out[2] = ly; out[3] = 0;
}
static void osteon__mul_inv(const osteon_bone* bone, float ma, float mb, float mc, float md, float* out) {
    float det = ma * md - mb * mc, id = fabsf(det) < 1e-12f ? 0 : 1 / det;
    float ia = md * id, ib = -mb * id, ic = -mc * id, idd = ma * id;
    out[0] = ia * bone->a + ib * bone->c; out[1] = ia * bone->b + ib * bone->d; out[2] = ic * bone->a + idd * bone->c; out[3] = ic * bone->b + idd * bone->d;
}
static void osteon__decompose_into(osteon_bone* bone, const float* m) {
    float dec[4];
    osteon__decompose(m[0], m[1], m[2], m[3], dec);
    bone->arotation = dec[0]; bone->ascale_x = dec[1]; bone->ascale_y = dec[2]; bone->ashear_y = dec[3];
}

/* Recomputes the applied local pose from the bone's current world transform. */
static void osteon__update_applied_transform(osteon_skeleton* sk, osteon_bone* bone) {
    float pm[6], m[4], pa, pb, pc, pd, pid, dx, dy, skX = sk->scale_x, skY = sk->scale_y;
    int mode;
    osteon__parent_matrix(sk, bone, pm);
    pa = pm[0]; pb = pm[1]; pc = pm[2]; pd = pm[3];
    pid = pa * pd - pb * pc;
    pid = fabsf(pid) < 1e-12f ? 0 : 1 / pid;
    dx = bone->world_x - pm[4]; dy = bone->world_y - pm[5];
    bone->ax = (dx * pd - dy * pb) * pid;
    bone->ay = (dy * pa - dx * pc) * pid;
    bone->ashear_x = 0;
    mode = bone->parent < 0 ? OSTEON_INHERIT_NORMAL : bone->inherit;
    switch (mode) {
    case OSTEON_INHERIT_NORMAL: osteon__mul_inv(bone, pa, pb, pc, pd, m); osteon__decompose_into(bone, m); return;
    case OSTEON_INHERIT_ONLY_TRANSLATION: osteon__mul_inv(bone, skX, 0, 0, skY, m); osteon__decompose_into(bone, m); return;
    case OSTEON_INHERIT_NO_ROTATION_OR_REFLECTION: {
        float isx = 1 / skX, isy = 1 / skY, qa = pa * isx, qc = pc * isy, qb = pb, qd = pd, s = qa * qa + qc * qc, prx;
        if (s > 0.0001f) { s = fabsf(qa * pd * isy - pb * isx * qc) / s; qb = qc * s; qd = qa * s; prx = osteon__atan2_deg(qc, qa); }
        else { qa = 0; qc = 0; prx = 90 - osteon__atan2_deg(pd, pb); }
        osteon__mul_inv(bone, skX * qa, -skX * qb, skY * qc, skY * qd, m);
        osteon__decompose_into(bone, m);
        bone->arotation += prx;
        return;
    }
    default: {
        float wa = bone->a / skX, wc = bone->c / skY;
        double theta = atan2(wc, wa), rr, zr;
        float ia = pd, ib = -pb, ic = -pc, id = pa;
        float dirx = (float)(cos(theta) * skX), diry = (float)(sin(theta) * skY);
        float lx = ia * dirx + ib * diry, ly = ic * dirx + id * diry, cs, sn, za, zc, zl, sgn = 1, zb, zd, dec[4];
        if (pa * pd - pb * pc < 0) { lx = -lx; ly = -ly; }
        rr = atan2(ly, lx); cs = (float)cos(rr); sn = (float)sin(rr);
        za = (pa * cs + pb * sn) / skX; zc = (pc * cs + pd * sn) / skY;
        zl = sqrtf(za * za + zc * zc);
        if (zl > 0.00001f) { za /= zl; zc /= zl; }
        if (bone->inherit == OSTEON_INHERIT_NO_SCALE && ((pa * pd - pb * pc < 0) != ((skX < 0) != (skY < 0)))) sgn = -1;
        zr = OSTEON__PI / 2 + atan2(zc, za);
        zb = (float)(cos(zr) * sgn); zd = (float)(sin(zr) * sgn);
        osteon__mul_inv(bone, skX * za, skX * zb, skY * zc, skY * zd, m);
        osteon__decompose(m[0], m[1], m[2], m[3], dec);
        bone->arotation = (float)(rr * OSTEON__RAD_DEG); bone->ashear_x = dec[0]; bone->ascale_x = dec[1]; bone->ascale_y = dec[2]; bone->ashear_y = dec[3];
    }
    }
}

static void osteon__apply_ik1(osteon_skeleton* sk, osteon_bone* bone, float targetX, float targetY, int compress, int stretch, int uniform, float alpha) {
    float pm[6], pa, pb, pc, pd, rotationIk = -bone->ashear_x - bone->arotation, tx, ty, sx, sy;
    osteon__parent_matrix(sk, bone, pm);
    pa = pm[0]; pb = pm[1]; pc = pm[2]; pd = pm[3];
    if (bone->inherit == OSTEON_INHERIT_ONLY_TRANSLATION) {
        tx = (targetX - bone->world_x) * (sk->scale_x < 0 ? -1 : 1);
        ty = (targetY - bone->world_y) * (sk->scale_y < 0 ? -1 : 1);
    } else {
        float xx, yy, dd;
        if (bone->inherit == OSTEON_INHERIT_NO_ROTATION_OR_REFLECTION) {
            float den = pa * pa + pc * pc, s, sa, sc;
            s = fabsf(pa * pd - pb * pc) / (den > 0.0001f ? den : 0.0001f);
            sa = pa / sk->scale_x; sc = pc / sk->scale_y;
            pb = -sc * s * sk->scale_x; pd = sa * s * sk->scale_y;
            rotationIk += osteon__atan2_deg(sc, sa);
        }
        xx = targetX - pm[4]; yy = targetY - pm[5]; dd = pa * pd - pb * pc;
        if (fabsf(dd) <= 0.0001f) { tx = 0; ty = 0; }
        else { tx = (xx * pd - yy * pb) / dd - bone->ax; ty = (yy * pa - xx * pc) / dd - bone->ay; }
    }
    rotationIk += osteon__atan2_deg(ty, tx);
    if (bone->ascale_x < 0) rotationIk += 180;
    if (rotationIk > 180) rotationIk -= 360;
    else if (rotationIk < -180) rotationIk += 360;
    sx = bone->ascale_x; sy = bone->ascale_y;
    if (compress || stretch) {
        float b;
        if (bone->inherit == OSTEON_INHERIT_NO_SCALE || bone->inherit == OSTEON_INHERIT_NO_SCALE_OR_REFLECTION) { tx = targetX - bone->world_x; ty = targetY - bone->world_y; }
        b = sk->data->bones[bone->index].length * sx;
        if (b > 0.0001f) {
            float dd = tx * tx + ty * ty;
            if ((compress && dd < b * b) || (stretch && dd > b * b)) {
                float s = (sqrtf(dd) / b - 1) * alpha + 1;
                sx *= s;
                if (uniform) sy *= s;
            }
        }
    }
    osteon__update_bone(sk, bone, bone->ax, bone->ay, bone->arotation + rotationIk * alpha, sx, sy, bone->ashear_x, bone->ashear_y);
}

static void osteon__apply_ik2(osteon_skeleton* sk, osteon_bone* parent, osteon_bone* child, float targetX, float targetY, int bendDir,
                              int stretch, int uniform, float softness, float alpha) {
    float px, py, psx, psy, sx, sy, csx, cx, cy, cwx, cwy, a, b, c, d, id, x, y, dx, dy, l1, l2, a1 = 0, a2 = 0, tx, ty, dd, pp[6], os, rotation;
    int os1, os2, s2, u;
    if (parent->inherit != OSTEON_INHERIT_NORMAL || child->inherit != OSTEON_INHERIT_NORMAL) return;
    px = parent->ax; py = parent->ay;
    psx = parent->ascale_x; psy = parent->ascale_y; sx = psx; sy = psy; csx = child->ascale_x;
    if (psx < 0) { psx = -psx; os1 = 180; s2 = -1; } else { os1 = 0; s2 = 1; }
    if (psy < 0) { psy = -psy; s2 = -s2; }
    if (csx < 0) { csx = -csx; os2 = 180; } else os2 = 0;
    cx = child->ax;
    a = parent->a; b = parent->b; c = parent->c; d = parent->d;
    u = fabsf(psx - psy) <= 0.0001f;
    if (!u || stretch) { cy = 0; cwx = a * cx + parent->world_x; cwy = c * cx + parent->world_y; }
    else { cy = child->ay; cwx = a * cx + b * cy + parent->world_x; cwy = c * cx + d * cy + parent->world_y; }
    osteon__parent_matrix(sk, parent, pp);
    a = pp[0]; b = pp[1]; c = pp[2]; d = pp[3];
    id = a * d - b * c;
    x = cwx - pp[4]; y = cwy - pp[5];
    id = fabsf(id) <= 0.0001f ? 0 : 1 / id;
    dx = (x * d - y * b) * id - px; dy = (y * a - x * c) * id - py;
    l1 = sqrtf(dx * dx + dy * dy);
    l2 = sk->data->bones[child->index].length * csx;
    if (l1 < 0.0001f) {
        osteon__apply_ik1(sk, parent, targetX, targetY, 0, stretch, 0, alpha);
        osteon__update_bone(sk, child, cx, cy, 0, child->ascale_x, child->ascale_y, child->ashear_x, child->ashear_y);
        return;
    }
    x = targetX - pp[4]; y = targetY - pp[5];
    tx = (x * d - y * b) * id - px; ty = (y * a - x * c) * id - py;
    dd = tx * tx + ty * ty;
    if (softness != 0) {
        float td, sdist;
        softness *= psx * (csx + 1) * 0.5f;
        td = sqrtf(dd); sdist = td - l1 - l2 * psy + softness;
        if (sdist > 0) {
            float p = sdist / (softness * 2);
            if (p > 1) p = 1;
            p -= 1;
            p = (sdist - softness * (1 - p * p)) / td;
            tx -= p * tx; ty -= p * ty;
            dd = tx * tx + ty * ty;
        }
    }
    if (u) {
        float cs;
        l2 *= psx;
        cs = (dd - l1 * l1 - l2 * l2) / (2 * l1 * l2);
        if (cs < -1) { cs = -1; a2 = (float)OSTEON__PI * bendDir; }
        else if (cs > 1) {
            cs = 1; a2 = 0;
            if (stretch) { a = (sqrtf(dd) / (l1 + l2) - 1) * alpha + 1; sx *= a; if (uniform) sy *= a; }
        } else a2 = (float)acos(cs) * bendDir;
        a = l1 + l2 * cs;
        b = l2 * (float)sin(a2);
        a1 = (float)atan2(ty * a - tx * b, tx * a + ty * b);
    } else {
        float aa, bb, ta, c1, c2;
        int solved = 0;
        a = psx * l2; b = psy * l2;
        aa = a * a; bb = b * b; ta = (float)atan2(ty, tx);
        c = bb * l1 * l1 + aa * dd - aa * bb;
        c1 = -2 * bb * l1; c2 = bb - aa;
        d = c1 * c1 - 4 * c2 * c;
        if (d >= 0) {
            float q = sqrtf(d), r0, r1, r;
            if (c1 < 0) q = -q;
            q = -(c1 + q) * 0.5f;
            r0 = q / c2; r1 = c / q; r = fabsf(r0) < fabsf(r1) ? r0 : r1;
            r0 = dd - r * r;
            if (r0 >= 0) { y = sqrtf(r0) * bendDir; a1 = ta - (float)atan2(y, r); a2 = (float)atan2(y / psy, (r - l1) / psx); solved = 1; }
        }
        if (!solved) {
            float minAngle = (float)OSTEON__PI, minX = l1 - a, minDist = minX * minX, minY = 0;
            float maxAngle = 0, maxX = l1 + a, maxDist = maxX * maxX, maxY = 0;
            c = -a * l1 / (aa - bb);
            if (c >= -1 && c <= 1) {
                c = (float)acos(c);
                x = a * (float)cos(c) + l1; y = b * (float)sin(c);
                d = x * x + y * y;
                if (d < minDist) { minAngle = c; minDist = d; minX = x; minY = y; }
                if (d > maxDist) { maxAngle = c; maxDist = d; maxX = x; maxY = y; }
            }
            if (dd <= (minDist + maxDist) * 0.5f) { a1 = ta - (float)atan2(minY * bendDir, minX); a2 = minAngle * bendDir; }
            else { a1 = ta - (float)atan2(maxY * bendDir, maxX); a2 = maxAngle * bendDir; }
        }
    }
    os = (float)atan2(cy, cx) * s2;
    rotation = parent->arotation;
    a1 = (float)((a1 - os) * OSTEON__RAD_DEG) + os1 - rotation;
    if (a1 > 180) a1 -= 360; else if (a1 < -180) a1 += 360;
    osteon__update_bone(sk, parent, px, py, rotation + a1 * alpha, sx, sy, 0, 0);
    rotation = child->arotation;
    a2 = (float)(((a2 + os) * OSTEON__RAD_DEG - child->ashear_x) * s2) + os2 - rotation;
    if (a2 > 180) a2 -= 360; else if (a2 < -180) a2 += 360;
    osteon__update_bone(sk, child, cx, cy, rotation + a2 * alpha, child->ascale_x, child->ascale_y, child->ashear_x, child->ashear_y);
}

static void osteon__apply_ik(osteon_skeleton* sk, int index) {
    const osteon_ik_data* d = &sk->data->ik[index]; const osteon_ik_state* c = &sk->ik[index];
    const osteon_bone* target;
    if (c->mix == 0) return;
    target = &sk->bones[d->target];
    if (d->bones_count == 1) osteon__apply_ik1(sk, &sk->bones[d->bones[0]], target->world_x, target->world_y, c->compress, c->stretch, d->uniform, c->mix);
    else osteon__apply_ik2(sk, &sk->bones[d->bones[0]], &sk->bones[d->bones[1]], target->world_x, target->world_y, c->bend_direction, c->stretch, d->uniform, c->softness, c->mix);
}

static void osteon__transform_world(osteon_skeleton* sk, const osteon_transform_data* d, const osteon_transform_state* c, int relative) {
    const osteon_bone* t = &sk->bones[d->target];
    float ta = t->a, tb = t->b, tc = t->c, td = t->d;
    float degRadReflect = (float)(ta * td - tb * tc > 0 ? OSTEON__DEG_RAD : -OSTEON__DEG_RAD);
    float offsetRotation = d->offset_rotation * degRadReflect, offsetShearY = d->offset_shear_y * degRadReflect;
    int i;
    for (i = 0; i < d->bones_count; i++) {
        osteon_bone* b = &sk->bones[d->bones[i]];
        if (c->mix_rotate != 0) {
            float a = b->a, bb = b->b, cc = b->c, dd = b->d, r, cs, sn;
            r = relative ? osteon__wrap_rad((float)atan2(tc, ta) + offsetRotation) * c->mix_rotate
                         : osteon__wrap_rad((float)atan2(tc, ta) - (float)atan2(cc, a) + offsetRotation) * c->mix_rotate;
            cs = (float)cos(r); sn = (float)sin(r);
            b->a = cs * a - sn * cc; b->b = cs * bb - sn * dd; b->c = sn * a + cs * cc; b->d = sn * bb + cs * dd;
        }
        if (c->mix_x != 0 || c->mix_y != 0) {
            float wx = d->offset_x * t->a + d->offset_y * t->b + t->world_x, wy = d->offset_x * t->c + d->offset_y * t->d + t->world_y;
            if (relative) { b->world_x += wx * c->mix_x; b->world_y += wy * c->mix_y; }
            else { b->world_x += (wx - b->world_x) * c->mix_x; b->world_y += (wy - b->world_y) * c->mix_y; }
        }
        if (c->mix_scale_x != 0) {
            float s;
            if (relative) s = (sqrtf(ta * ta + tc * tc) - 1 + d->offset_scale_x) * c->mix_scale_x + 1;
            else { s = sqrtf(b->a * b->a + b->c * b->c); if (s != 0) s = (s + (sqrtf(ta * ta + tc * tc) - s + d->offset_scale_x) * c->mix_scale_x) / s; }
            b->a *= s; b->c *= s;
        }
        if (c->mix_scale_y != 0) {
            float s;
            if (relative) s = (sqrtf(tb * tb + td * td) - 1 + d->offset_scale_y) * c->mix_scale_y + 1;
            else { s = sqrtf(b->b * b->b + b->d * b->d); if (s != 0) s = (s + (sqrtf(tb * tb + td * td) - s + d->offset_scale_y) * c->mix_scale_y) / s; }
            b->b *= s; b->d *= s;
        }
        if (c->mix_shear_y > 0) {
            float by = (float)atan2(b->d, b->b), r, s;
            if (relative) { r = osteon__wrap_rad((float)atan2(td, tb) - (float)atan2(tc, ta)); r = by + (r - (float)OSTEON__PI / 2 + offsetShearY) * c->mix_shear_y; }
            else { r = (float)atan2(td, tb) - (float)atan2(tc, ta) - (by - (float)atan2(b->c, b->a)); r = osteon__wrap_rad(r); r = by + (r + offsetShearY) * c->mix_shear_y; }
            s = sqrtf(b->b * b->b + b->d * b->d);
            b->b = (float)cos(r) * s; b->d = (float)sin(r) * s;
        }
        osteon__update_applied_transform(sk, b);
    }
}

static void osteon__transform_local(osteon_skeleton* sk, const osteon_transform_data* d, const osteon_transform_state* c, int relative) {
    const osteon_bone* t = &sk->bones[d->target];
    int i;
    for (i = 0; i < d->bones_count; i++) {
        osteon_bone* b = &sk->bones[d->bones[i]];
        float rotation = b->arotation, x = b->ax, y = b->ay, sx = b->ascale_x, sy = b->ascale_y, shy = b->ashear_y;
        if (relative) {
            rotation += (t->arotation + d->offset_rotation) * c->mix_rotate;
            x += (t->ax + d->offset_x) * c->mix_x;
            y += (t->ay + d->offset_y) * c->mix_y;
            sx *= ((t->ascale_x - 1 + d->offset_scale_x) * c->mix_scale_x) + 1;
            sy *= ((t->ascale_y - 1 + d->offset_scale_y) * c->mix_scale_y) + 1;
            shy += (t->ashear_y + d->offset_shear_y) * c->mix_shear_y;
        } else {
            if (c->mix_rotate != 0) rotation += osteon__wrap_deg(t->arotation - rotation + d->offset_rotation) * c->mix_rotate;
            x += (t->ax - x + d->offset_x) * c->mix_x;
            y += (t->ay - y + d->offset_y) * c->mix_y;
            if (c->mix_scale_x != 0 && sx != 0) sx = (sx + (t->ascale_x - sx + d->offset_scale_x) * c->mix_scale_x) / sx * sx;
            if (c->mix_scale_y != 0 && sy != 0) sy = (sy + (t->ascale_y - sy + d->offset_scale_y) * c->mix_scale_y) / sy * sy;
            if (c->mix_shear_y != 0) shy += osteon__wrap_deg(t->ashear_y - shy + d->offset_shear_y) * c->mix_shear_y;
        }
        osteon__update_bone(sk, b, x, y, rotation, sx, sy, b->ashear_x, shy);
    }
}

static void osteon__apply_transform(osteon_skeleton* sk, int index) {
    const osteon_transform_data* d = &sk->data->transforms[index]; const osteon_transform_state* c = &sk->transforms[index];
    if (c->mix_rotate == 0 && c->mix_x == 0 && c->mix_y == 0 && c->mix_scale_x == 0 && c->mix_scale_y == 0 && c->mix_shear_y == 0) return;
    if (d->local) osteon__transform_local(sk, d, c, d->relative);
    else osteon__transform_world(sk, d, c, d->relative);
}

void osteon_skeleton_update_world_transform(osteon_skeleton* sk) {
    int i;
    for (i = 0; i < sk->bones_count; i++) {
        osteon_bone* b = &sk->bones[i];
        b->ax = b->x; b->ay = b->y; b->arotation = b->rotation; b->ascale_x = b->scale_x; b->ascale_y = b->scale_y; b->ashear_x = b->shear_x; b->ashear_y = b->shear_y;
    }
    for (i = 0; i < sk->cache_count_; i++) {
        int type = sk->cache_[i * 2], idx = sk->cache_[i * 2 + 1];
        if (type == OSTEON__CACHE_BONE) { osteon_bone* b = &sk->bones[idx]; osteon__update_bone(sk, b, b->x, b->y, b->rotation, b->scale_x, b->scale_y, b->shear_x, b->shear_y); }
        else if (type == OSTEON__CACHE_IK) osteon__apply_ik(sk, idx);
        else osteon__apply_transform(sk, idx);
    }
}

osteon_attachment* osteon_skeleton_attachment_for(const osteon_skeleton* sk, const osteon_slot* slot) {
    return osteon_skeleton_data_find_attachment(sk->data, sk->skin, slot->index, slot->attachment);
}

static const osteon_attachment* osteon__geometry(const osteon_attachment* att) {
    return att->type == OSTEON_ATTACHMENT_LINKED_MESH ? att->parent_geometry : att;
}

int osteon_skeleton_world_vertices_length(const osteon_skeleton* sk, const osteon_slot* slot, const osteon_attachment* att) {
    const osteon_attachment* g;
    (void)sk; (void)slot;
    if (!att) return 0;
    if (att->type == OSTEON_ATTACHMENT_REGION) return 8;
    if (att->type != OSTEON_ATTACHMENT_MESH && att->type != OSTEON_ATTACHMENT_LINKED_MESH) return 0;
    g = osteon__geometry(att);
    return g ? g->world_vertices_length : 0;
}

int osteon_skeleton_world_vertices(const osteon_skeleton* sk, const osteon_slot* slot, const osteon_attachment* att, float* out) {
    const osteon_bone* bone = &sk->bones[slot->bone];
    const osteon_attachment* geom;
    int count, use_deform, i, b = 0, vi = 0, fi = 0, w;
    if (att->type == OSTEON_ATTACHMENT_REGION) {
        float hw = att->width / 2 * att->scale_x, hh = att->height / 2 * att->scale_y;
        float c = (float)cos(att->rotation * OSTEON__DEG_RAD), s = (float)sin(att->rotation * OSTEON__DEG_RAD);
        float pts[8];
        pts[0] = -hw; pts[1] = -hh; pts[2] = -hw; pts[3] = hh; pts[4] = hw; pts[5] = hh; pts[6] = hw; pts[7] = -hh;
        for (i = 0; i < 8; i += 2) {
            float lx = pts[i] * c - pts[i + 1] * s + att->x, ly = pts[i] * s + pts[i + 1] * c + att->y;
            out[i] = lx * bone->a + ly * bone->b + bone->world_x;
            out[i + 1] = lx * bone->c + ly * bone->d + bone->world_y;
        }
        return 8;
    }
    if (att->type != OSTEON_ATTACHMENT_MESH && att->type != OSTEON_ATTACHMENT_LINKED_MESH) return 0;
    geom = osteon__geometry(att);
    if (!geom) return 0;
    use_deform = slot->deform_count > 0 && !strcmp(slot->deform_for, att->name) && slot->deform_count == osteon__deform_length(geom);
    count = geom->world_vertices_length;
    if (geom->bones_count == 0) {
        const float* v = geom->vertices;
        for (i = 0; i < count; i++) out[i] = 0;
        for (i = 0; i + 1 < count && i + 1 < geom->vertices_count; i += 2) {
            float vx = v[i], vy = v[i + 1];
            if (use_deform) { vx += slot->deform[i]; vy += slot->deform[i + 1]; }
            out[i] = vx * bone->a + vy * bone->b + bone->world_x;
            out[i + 1] = vx * bone->c + vy * bone->d + bone->world_y;
        }
        return count;
    }
    for (w = 0; w < count; w += 2) {
        float wx = 0, wy = 0;
        int n = b < geom->bones_count ? geom->bones[b++] : 0, k;
        for (k = 0; k < n; k++) {
            const osteon_bone* bn = &sk->bones[geom->bones[b++]];
            float vx = geom->vertices[vi], vy = geom->vertices[vi + 1], weight = geom->vertices[vi + 2];
            if (use_deform) { vx += slot->deform[fi]; vy += slot->deform[fi + 1]; }
            wx += (vx * bn->a + vy * bn->b + bn->world_x) * weight;
            wy += (vx * bn->c + vy * bn->d + bn->world_y) * weight;
            vi += 3; fi += 2;
        }
        out[w] = wx; out[w + 1] = wy;
    }
    return count;
}

static int osteon__prefix_nocase(const char* s, const char* pre) {
    for (; *pre; s++, pre++) {
        char c = *s, p = *pre;
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != p) return 0;
    }
    return 1;
}

int osteon_box_kind(const char* name) {
    if (!name) return OSTEON_BOX_NONE;
    if (osteon__prefix_nocase(name, "hit_")) return OSTEON_BOX_HIT;
    if (osteon__prefix_nocase(name, "hurt_")) return OSTEON_BOX_HURT;
    if (osteon__prefix_nocase(name, "push_")) return OSTEON_BOX_PUSH;
    return OSTEON_BOX_NONE;
}

int osteon_skeleton_slot_box(const osteon_skeleton* sk, const osteon_slot* slot) {
    const osteon_attachment* att;
    int k;
    if (!slot->attachment || !slot->attachment[0] || !sk->bones[slot->bone].active) return -1;
    att = osteon_skeleton_attachment_for(sk, slot);
    if (!att || att->type != OSTEON_ATTACHMENT_BOUNDING_BOX) return -1;
    k = osteon_box_kind(att->name);
    return k != OSTEON_BOX_NONE ? k : osteon_box_kind(sk->data->slots[slot->index].name);
}

int osteon_skeleton_box_vertices(const osteon_skeleton* sk, const osteon_slot* slot, const osteon_attachment* att, float* out) {
    osteon_attachment geom;
    if (!att || att->type != OSTEON_ATTACHMENT_BOUNDING_BOX) return 0;
    geom = *att; /* the same vertex layout as an unlinked mesh */
    geom.type = OSTEON_ATTACHMENT_MESH;
    return osteon_skeleton_world_vertices(sk, slot, &geom, out);
}

static int osteon__separated(const float* p, int pn, const float* a, int an, const float* b, int bn) {
    int i, k, n = pn / 2;
    for (i = 0; i < n; i++) {
        int j = (i + 1) % n;
        float ax = -(p[j * 2 + 1] - p[i * 2 + 1]), ay = p[j * 2] - p[i * 2];
        float amn = 1e30f, amx = -1e30f, bmn = 1e30f, bmx = -1e30f;
        if (ax == 0 && ay == 0) continue;
        for (k = 0; k + 1 < an; k += 2) { float d = a[k] * ax + a[k + 1] * ay; if (d < amn) amn = d; if (d > amx) amx = d; }
        for (k = 0; k + 1 < bn; k += 2) { float d = b[k] * ax + b[k + 1] * ay; if (d < bmn) bmn = d; if (d > bmx) bmx = d; }
        if (amx < bmn || bmx < amn) return 1;
    }
    return 0;
}

int osteon_polygons_overlap(const float* a, int a_count, const float* b, int b_count) {
    if (!a || !b || a_count < 6 || b_count < 6) return 0;
    return !osteon__separated(a, a_count, a, a_count, b, b_count) && !osteon__separated(b, b_count, a, a_count, b, b_count);
}

int osteon_skeleton_bounds(const osteon_skeleton* sk, float* x, float* y, float* width, float* height) {
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f, buf[64];
    int i;
    for (i = 0; i < sk->slots_count; i++) {
        const osteon_slot* slot = &sk->slots[sk->draw_order[i]];
        const osteon_attachment* att;
        float* v; int n, k;
        if (!sk->bones[slot->bone].active) continue;
        att = osteon_skeleton_attachment_for(sk, slot);
        if (!att) continue;
        n = osteon_skeleton_world_vertices_length(sk, slot, att);
        if (n <= 0) continue;
        v = n <= 64 ? buf : (float*)malloc(sizeof(float) * (size_t)n);
        if (!v) continue;
        n = osteon_skeleton_world_vertices(sk, slot, att, v);
        for (k = 0; k + 1 < n; k += 2) {
            if (v[k] < x0) x0 = v[k];
            if (v[k] > x1) x1 = v[k];
            if (v[k + 1] < y0) y0 = v[k + 1];
            if (v[k + 1] > y1) y1 = v[k + 1];
        }
        if (v != buf) free(v);
    }
    if (x0 > x1) return 0;
    *x = x0; *y = y0; *width = x1 - x0; *height = y1 - y0;
    return 1;
}

/* ---------------------------------------------------------------- animation */

static int osteon__key_before(const osteon_timeline* tl, float time) {
    int i = -1, k;
    for (k = 0; k < tl->keys_count; k++) { if (tl->keys[k].time <= time) i = k; else break; }
    return i;
}

static float osteon__bezier(double time, double t0, double v0, double cx1, double cy1, double cx2, double cy2, double t1, double v1) {
    double s, u2, bxs, w; int i;
    if (time <= t0) return (float)v0;
    if (time >= t1) return (float)v1;
    s = (time - t0) / (t1 - t0);
    for (i = 0; i < 8; i++) {
        double u = 1 - s, d, bx0, ns;
        d = 3 * u * u * (cx1 - t0) + 6 * u * s * (cx2 - cx1) + 3 * s * s * (t1 - cx2);
        if (fabs(d) < 1e-9) break;
        bx0 = u * u * u * t0 + 3 * u * u * s * cx1 + 3 * u * s * s * cx2 + s * s * s * t1;
        ns = s - (bx0 - time) / d;
        if (ns < 0 || ns > 1) break;
        s = ns;
    }
    u2 = 1 - s;
    bxs = u2 * u2 * u2 * t0 + 3 * u2 * u2 * s * cx1 + 3 * u2 * s * s * cx2 + s * s * s * t1;
    if (fabs(bxs - time) > 1e-6) {
        double lo = 0, hi = 1;
        for (i = 0; i < 50; i++) {
            double uu, bx;
            s = (lo + hi) / 2;
            uu = 1 - s;
            bx = uu * uu * uu * t0 + 3 * uu * uu * s * cx1 + 3 * uu * s * s * cx2 + s * s * s * t1;
            if (bx < time) lo = s; else hi = s;
        }
    }
    w = 1 - s;
    return (float)(w * w * w * v0 + 3 * w * w * s * cy1 + 3 * w * s * s * cy2 + s * s * s * v1);
}

static float osteon__value(const osteon_timeline* tl, int vi, float time) {
    const osteon_key *k0, *k1; float span, t; int i;
    if (tl->keys_count == 0) return 0;
    i = osteon__key_before(tl, time);
    if (i < 0) return tl->keys[0].v[vi];
    k0 = &tl->keys[i];
    if (i + 1 >= tl->keys_count) return k0->v[vi];
    k1 = &tl->keys[i + 1];
    if (k0->curve == OSTEON_CURVE_STEPPED) return k0->v[vi];
    if (k0->curve == OSTEON_CURVE_BEZIER && k0->bezier_count >= vi * 4 + 4) {
        const float* bz = k0->bezier + vi * 4;
        return osteon__bezier(time, k0->time, k0->v[vi], bz[0], bz[1], bz[2], bz[3], k1->time, k1->v[vi]);
    }
    span = k1->time - k0->time; t = span > 0 ? (time - k0->time) / span : 0;
    return k0->v[vi] + (k1->v[vi] - k0->v[vi]) * t;
}

static float osteon__curve_percent(const osteon_timeline* tl, int i, float time) {
    const osteon_key *k0 = &tl->keys[i], *k1 = &tl->keys[i + 1];
    float span;
    if (k0->curve == OSTEON_CURVE_STEPPED) return 0;
    span = k1->time - k0->time;
    if (span <= 0) return 0;
    if (k0->curve == OSTEON_CURVE_BEZIER && k0->bezier_count >= 4) return osteon__bezier(time, k0->time, 0, k0->bezier[0], k0->bezier[1], k0->bezier[2], k0->bezier[3], k1->time, 1);
    return (time - k0->time) / span;
}

static float osteon__offset_value(float cur, float setup, float v, float alpha, int blend, int before) {
    if (before) { if (blend == OSTEON_MIX_SETUP) return setup; if (blend == OSTEON_MIX_FIRST) return cur + (setup - cur) * alpha; return cur; }
    switch (blend) {
    case OSTEON_MIX_SETUP: return setup + v * alpha;
    case OSTEON_MIX_FIRST: case OSTEON_MIX_REPLACE: return cur + (setup + v - cur) * alpha;
    default: return cur + v * alpha;
    }
}
static float osteon__scale_value(float cur, float setup, float v, float alpha, int blend, int before) {
    float x;
    if (before) { if (blend == OSTEON_MIX_SETUP) return setup; if (blend == OSTEON_MIX_FIRST) return cur + (setup - cur) * alpha; return cur; }
    x = v * setup;
    if (alpha == 1) return blend == OSTEON_MIX_ADD ? cur + x - setup : x;
    switch (blend) {
    case OSTEON_MIX_SETUP: return setup + (x - setup) * alpha;
    case OSTEON_MIX_FIRST: case OSTEON_MIX_REPLACE: return cur + (x - cur) * alpha;
    default: return cur + (x - setup) * alpha;
    }
}

static void osteon__apply_bone(const osteon_timeline* tl, osteon_skeleton* sk, float time, float alpha, int blend) {
    osteon_bone* b = &sk->bones[tl->target];
    const osteon_bone_data* d = &sk->data->bones[tl->target];
    int before;
    if (!b->active) return;
    before = time < tl->keys[0].time;
#define OSTEON__V(i, def) (before ? (def) : osteon__value(tl, i, time))
    switch (tl->type) {
    case OSTEON_TL_ROTATE:
        if (before) {
            if (blend == OSTEON_MIX_SETUP) b->rotation = d->rotation;
            else if (blend == OSTEON_MIX_FIRST) b->rotation += (d->rotation - b->rotation) * alpha;
        } else {
            float r = osteon__value(tl, 0, time);
            switch (blend) {
            case OSTEON_MIX_SETUP: b->rotation = d->rotation + r * alpha; break;
            case OSTEON_MIX_FIRST: case OSTEON_MIX_REPLACE: r += d->rotation - b->rotation; b->rotation += r * alpha; break;
            case OSTEON_MIX_ADD: b->rotation += r * alpha; break;
            }
        }
        break;
    case OSTEON_TL_TRANSLATE: b->x = osteon__offset_value(b->x, d->x, OSTEON__V(0, 0), alpha, blend, before); b->y = osteon__offset_value(b->y, d->y, OSTEON__V(1, 0), alpha, blend, before); break;
    case OSTEON_TL_TRANSLATE_X: b->x = osteon__offset_value(b->x, d->x, OSTEON__V(0, 0), alpha, blend, before); break;
    case OSTEON_TL_TRANSLATE_Y: b->y = osteon__offset_value(b->y, d->y, OSTEON__V(0, 0), alpha, blend, before); break;
    case OSTEON_TL_SCALE: b->scale_x = osteon__scale_value(b->scale_x, d->scale_x, OSTEON__V(0, 1), alpha, blend, before); b->scale_y = osteon__scale_value(b->scale_y, d->scale_y, OSTEON__V(1, 1), alpha, blend, before); break;
    case OSTEON_TL_SCALE_X: b->scale_x = osteon__scale_value(b->scale_x, d->scale_x, OSTEON__V(0, 1), alpha, blend, before); break;
    case OSTEON_TL_SCALE_Y: b->scale_y = osteon__scale_value(b->scale_y, d->scale_y, OSTEON__V(0, 1), alpha, blend, before); break;
    case OSTEON_TL_SHEAR: b->shear_x = osteon__offset_value(b->shear_x, d->shear_x, OSTEON__V(0, 0), alpha, blend, before); b->shear_y = osteon__offset_value(b->shear_y, d->shear_y, OSTEON__V(1, 0), alpha, blend, before); break;
    case OSTEON_TL_SHEAR_X: b->shear_x = osteon__offset_value(b->shear_x, d->shear_x, OSTEON__V(0, 0), alpha, blend, before); break;
    case OSTEON_TL_SHEAR_Y: b->shear_y = osteon__offset_value(b->shear_y, d->shear_y, OSTEON__V(0, 0), alpha, blend, before); break;
    case OSTEON_TL_INHERIT:
        if (before) { if (blend == OSTEON_MIX_SETUP || blend == OSTEON_MIX_FIRST) b->inherit = d->inherit; }
        else b->inherit = tl->keys[osteon__key_before(tl, time)].int_value;
        break;
    }
#undef OSTEON__V
}

static osteon_color osteon__mix_color(osteon_color c, osteon_color setup, osteon_color v, float alpha, int blend, int rgb_only) {
    osteon_color out = c;
    if (alpha == 1) { out.r = v.r; out.g = v.g; out.b = v.b; if (!rgb_only) out.a = v.a; return out; }
    if (blend == OSTEON_MIX_SETUP) { out.r = setup.r; out.g = setup.g; out.b = setup.b; if (!rgb_only) out.a = setup.a; }
    out.r += (v.r - out.r) * alpha; out.g += (v.g - out.g) * alpha; out.b += (v.b - out.b) * alpha;
    if (!rgb_only) out.a += (v.a - out.a) * alpha;
    return out;
}

static void osteon__slot_set_attachment(osteon_slot* s, const char* name) {
    if (strcmp(s->attachment, name)) { s->attachment = name; s->deform_count = 0; s->deform_for = ""; }
}

static void osteon__apply_slot(const osteon_timeline* tl, osteon_skeleton* sk, float time, float alpha, int blend) {
    osteon_slot* s = &sk->slots[tl->target];
    const osteon_slot_data* sd = &sk->data->slots[tl->target];
    int before, has_alpha;
    osteon_color light;
    if (!sk->bones[s->bone].active) return;
    before = time < tl->keys[0].time;
    if (tl->type == OSTEON_TL_ATTACHMENT) {
        if (before) { if (blend == OSTEON_MIX_SETUP || blend == OSTEON_MIX_FIRST) s->attachment = sd->attachment; return; }
        osteon__slot_set_attachment(s, tl->keys[osteon__key_before(tl, time)].sval);
        return;
    }
    if (before) {
        if (blend == OSTEON_MIX_SETUP) { s->color = sd->color; s->dark = sd->dark; }
        else if (blend == OSTEON_MIX_FIRST) { s->color = osteon__mix_color(s->color, sd->color, sd->color, alpha, blend, 0); s->dark = osteon__mix_color(s->dark, sd->dark, sd->dark, alpha, blend, 1); }
        return;
    }
    if (tl->type == OSTEON_TL_ALPHA) {
        float a = osteon__value(tl, 0, time);
        if (alpha == 1) s->color.a = a;
        else { if (blend == OSTEON_MIX_SETUP) s->color.a = sd->color.a; s->color.a += (a - s->color.a) * alpha; }
        return;
    }
    has_alpha = tl->type == OSTEON_TL_RGBA || tl->type == OSTEON_TL_RGBA2;
    light.r = osteon__value(tl, 0, time); light.g = osteon__value(tl, 1, time); light.b = osteon__value(tl, 2, time);
    light.a = has_alpha ? osteon__value(tl, 3, time) : s->color.a;
    s->color = osteon__mix_color(s->color, sd->color, light, alpha, blend, !has_alpha);
    if (tl->type == OSTEON_TL_RGBA2 || tl->type == OSTEON_TL_RGB2) {
        int o = has_alpha ? 4 : 3;
        osteon_color dark;
        dark.r = osteon__value(tl, o, time); dark.g = osteon__value(tl, o + 1, time); dark.b = osteon__value(tl, o + 2, time); dark.a = 1;
        s->dark = osteon__mix_color(s->dark, sd->dark, dark, alpha, blend, 1);
    }
}

static void osteon__apply_deform(const osteon_timeline* tl, osteon_skeleton* sk, float time, float alpha, int blend) {
    osteon_slot* s = &sk->slots[tl->target];
    const osteon_attachment *cur, *geom;
    int match, n, j, i = -1, have;
    float p = 0;
    if (!sk->bones[s->bone].active) return;
    cur = osteon_skeleton_attachment_for(sk, s);
    if (!cur) return;
    match = !strcmp(cur->name, tl->attachment);
    if (!match && cur->type == OSTEON_ATTACHMENT_LINKED_MESH && cur->inherit_timelines) match = !strcmp(cur->parent_mesh, tl->attachment);
    if (!match) return;
    geom = osteon__geometry(cur);
    if (!geom) return;
    n = osteon__deform_length(geom);
    if (strcmp(s->deform_for, cur->name)) { s->deform_count = 0; s->deform_for = cur->name; }
    if (s->deform_count != n) {
        if (s->deform_capacity_ < n) {
            float* f = (float*)realloc(s->deform, sizeof(float) * (size_t)n);
            if (!f) return;
            s->deform = f; s->deform_capacity_ = n;
        }
        for (j = 0; j < n; j++) s->deform[j] = 0;
        s->deform_count = n;
    }
    have = time >= tl->keys[0].time;
    if (have) {
        i = osteon__key_before(tl, time);
        if (i + 1 < tl->keys_count) p = osteon__curve_percent(tl, i, time);
    } else if (blend != OSTEON_MIX_SETUP && blend != OSTEON_MIX_FIRST) return;
    for (j = 0; j < n; j++) {
        float target = 0;
        if (have) {
            const float* ka = tl->keys[i].deform;
            float av = j < tl->deform_length ? ka[j] : 0;
            if (i + 1 >= tl->keys_count) target = av;
            else { float bv = j < tl->deform_length ? tl->keys[i + 1].deform[j] : 0; target = av + (bv - av) * p; }
        }
        if (blend == OSTEON_MIX_SETUP) s->deform[j] = target * alpha;
        else if (blend == OSTEON_MIX_ADD) s->deform[j] += target * alpha;
        else s->deform[j] += (target - s->deform[j]) * alpha;
    }
}

static void osteon__apply_sequence(const osteon_timeline* tl, osteon_skeleton* sk, float time, int blend) {
    osteon_slot* s = &sk->slots[tl->target];
    const osteon_attachment* att;
    const osteon_key* k;
    const char* mode;
    int count, index;
    if (!sk->bones[s->bone].active) return;
    att = osteon_skeleton_attachment_for(sk, s);
    if (!att || att->seq_count <= 0) return;
    if (time < tl->keys[0].time) { if (blend == OSTEON_MIX_SETUP || blend == OSTEON_MIX_FIRST) s->sequence_index = -1; return; }
    k = &tl->keys[osteon__key_before(tl, time)]; count = att->seq_count; mode = k->sval;
    index = k->int_value;
    if (strcmp(mode, "hold") && *mode && k->v[0] > 0) {
        int n = count * 2 - 2;
        index += (int)((time - k->time) / k->v[0] + 0.0001f);
        if (!strcmp(mode, "once")) index = index < count - 1 ? index : count - 1;
        else if (!strcmp(mode, "loop")) index = index % count;
        else if (!strcmp(mode, "pingpong")) { index = n == 0 ? 0 : index % n; if (index >= count) index = n - index; }
        else if (!strcmp(mode, "onceReverse")) { index = count - 1 - index; if (index < 0) index = 0; }
        else if (!strcmp(mode, "loopReverse")) index = count - 1 - (index % count);
        else if (!strcmp(mode, "pingpongReverse")) { index = n == 0 ? 0 : (index + count - 1) % n; if (index >= count) index = n - index; }
    }
    if (index > count - 1) index = count - 1;
    if (index < 0) index = 0;
    s->sequence_index = index;
}

static void osteon__apply_draw_order(const osteon_timeline* tl, osteon_skeleton* sk, float time, int blend) {
    const osteon_key* k;
    int i;
    if (time < tl->keys[0].time) {
        if (blend == OSTEON_MIX_SETUP || blend == OSTEON_MIX_FIRST) for (i = 0; i < sk->slots_count; i++) sk->draw_order[i] = i;
        return;
    }
    k = &tl->keys[osteon__key_before(tl, time)];
    if (!k->draw_order) { for (i = 0; i < sk->slots_count; i++) sk->draw_order[i] = i; }
    else memcpy(sk->draw_order, k->draw_order, sizeof(int) * (size_t)sk->slots_count);
}

static void osteon__event_push(osteon_event_list* list, const osteon_event* e) {
    if (list->count == list->capacity) {
        int cap = list->capacity ? list->capacity * 2 : 8;
        osteon_event* items = (osteon_event*)realloc(list->items, sizeof(osteon_event) * (size_t)cap);
        if (!items) return;
        list->items = items; list->capacity = cap;
    }
    list->items[list->count++] = *e;
}

static void osteon__fire_events(const osteon_timeline* tl, const osteon_skeleton_data* data, float last_time, float time, osteon_event_list* out) {
    int i;
    for (i = 0; i < tl->keys_count; i++) {
        const osteon_key* k = &tl->keys[i];
        osteon_event e;
        if (!(k->time > last_time && k->time <= time)) continue;
        e.event_index = osteon_skeleton_data_find_event(data, k->sval); e.name = k->sval; e.time = k->time; e.int_value = k->int_value;
        e.float_value = k->v[0]; e.string_value = ""; e.volume = k->volume; e.balance = k->balance;
        if (e.event_index >= 0) {
            const osteon_event_data* ed = &data->events[e.event_index];
            if (!k->flag1) e.int_value = ed->int_value;
            if (!k->flag2) e.float_value = ed->float_value;
            e.string_value = k->flag3 ? k->sval2 : ed->string_value;
        }
        osteon__event_push(out, &e);
    }
}

static float osteon__mix_value(float cur, float setup, float target, int before, float alpha, int blend) {
    if (before) { if (blend == OSTEON_MIX_SETUP) return setup; if (blend == OSTEON_MIX_FIRST) return cur + (setup - cur) * alpha; return cur; }
    return blend == OSTEON_MIX_SETUP ? setup + (target - setup) * alpha : cur + (target - cur) * alpha;
}

static void osteon__apply_constraint(const osteon_timeline* tl, osteon_skeleton* sk, float time, float alpha, int blend) {
    int before = time < tl->keys[0].time;
#define OSTEON__CV(i) (before ? 0 : osteon__value(tl, i, time))
    if (tl->type == OSTEON_TL_IK) {
        osteon_ik_state* c; const osteon_ik_data* d;
        if (tl->target < 0 || tl->target >= sk->data->ik_count) return;
        c = &sk->ik[tl->target]; d = &sk->data->ik[tl->target];
        c->mix = osteon__mix_value(c->mix, d->mix, OSTEON__CV(0), before, alpha, blend);
        c->softness = osteon__mix_value(c->softness, d->softness, OSTEON__CV(1), before, alpha, blend);
        if (before) { if (blend == OSTEON_MIX_SETUP || blend == OSTEON_MIX_FIRST) { c->bend_direction = d->bend_direction; c->compress = d->compress; c->stretch = d->stretch; } }
        else { const osteon_key* k = &tl->keys[osteon__key_before(tl, time)]; c->bend_direction = k->flag1 ? 1 : -1; c->compress = k->flag2; c->stretch = k->flag3; }
    } else if (tl->type == OSTEON_TL_TRANSFORM) {
        osteon_transform_state* c; const osteon_transform_data* d;
        if (tl->target < 0 || tl->target >= sk->data->transforms_count) return;
        c = &sk->transforms[tl->target]; d = &sk->data->transforms[tl->target];
        c->mix_rotate = osteon__mix_value(c->mix_rotate, d->mix_rotate, OSTEON__CV(0), before, alpha, blend);
        c->mix_x = osteon__mix_value(c->mix_x, d->mix_x, OSTEON__CV(1), before, alpha, blend);
        c->mix_y = osteon__mix_value(c->mix_y, d->mix_y, OSTEON__CV(2), before, alpha, blend);
        c->mix_scale_x = osteon__mix_value(c->mix_scale_x, d->mix_scale_x, OSTEON__CV(3), before, alpha, blend);
        c->mix_scale_y = osteon__mix_value(c->mix_scale_y, d->mix_scale_y, OSTEON__CV(4), before, alpha, blend);
        c->mix_shear_y = osteon__mix_value(c->mix_shear_y, d->mix_shear_y, OSTEON__CV(5), before, alpha, blend);
    }
#undef OSTEON__CV
}

void osteon_animation_apply(const osteon_animation* anim, osteon_skeleton* sk, float last_time, float time, int loop,
                            osteon_event_list* events, float alpha, int blend) {
    float duration = anim->duration;
    int i;
    if (loop && duration > 0) { time = fmodf(time, duration); if (last_time > 0) last_time = fmodf(last_time, duration); }
    for (i = 0; i < anim->timelines_count; i++) {
        const osteon_timeline* tl = &anim->timelines[i];
        if (tl->keys_count == 0) continue;
        switch (tl->type) {
        case OSTEON_TL_EVENT:
            if (events) {
                if (last_time > time) { osteon__fire_events(tl, sk->data, last_time, duration, events); osteon__fire_events(tl, sk->data, -1, time, events); }
                else osteon__fire_events(tl, sk->data, last_time, time, events);
            }
            break;
        case OSTEON_TL_ROTATE: case OSTEON_TL_TRANSLATE: case OSTEON_TL_TRANSLATE_X: case OSTEON_TL_TRANSLATE_Y: case OSTEON_TL_SCALE:
        case OSTEON_TL_SCALE_X: case OSTEON_TL_SCALE_Y: case OSTEON_TL_SHEAR: case OSTEON_TL_SHEAR_X: case OSTEON_TL_SHEAR_Y: case OSTEON_TL_INHERIT:
            if (tl->target >= 0 && tl->target < sk->bones_count) osteon__apply_bone(tl, sk, time, alpha, blend);
            break;
        case OSTEON_TL_ATTACHMENT: case OSTEON_TL_RGBA: case OSTEON_TL_RGB: case OSTEON_TL_ALPHA: case OSTEON_TL_RGBA2: case OSTEON_TL_RGB2:
            if (tl->target >= 0 && tl->target < sk->slots_count) osteon__apply_slot(tl, sk, time, alpha, blend);
            break;
        case OSTEON_TL_DEFORM: if (tl->target >= 0 && tl->target < sk->slots_count) osteon__apply_deform(tl, sk, time, alpha, blend); break;
        case OSTEON_TL_SEQUENCE: if (tl->target >= 0 && tl->target < sk->slots_count) osteon__apply_sequence(tl, sk, time, blend); break;
        case OSTEON_TL_DRAW_ORDER: if (alpha >= 0.5f || blend == OSTEON_MIX_SETUP) osteon__apply_draw_order(tl, sk, time, blend); break;
        default: osteon__apply_constraint(tl, sk, time, alpha, blend);
        }
    }
}

/* ---------------------------------------------------------------- animation state */

osteon_animation_state* osteon_animation_state_create(const osteon_skeleton_data* data) {
    osteon_animation_state* s = (osteon_animation_state*)calloc(1, sizeof(osteon_animation_state));
    if (!s) return NULL;
    s->data = data; s->time_scale = 1; s->default_mix = 0.2f;
    return s;
}

static void osteon__free_entry(osteon_track_entry* e) {
    while (e) {
        osteon_track_entry* next = e->next;
        osteon__free_entry(e->from);
        free(e);
        e = next;
    }
}

void osteon_animation_state_free(osteon_animation_state* s) {
    if (!s) return;
    osteon_animation_state_clear_tracks(s);
    free(s->tracks); free(s->mixes_); free(s->events_.items); free(s);
}

void osteon_animation_state_set_mix(osteon_animation_state* s, const char* from, const char* to, float duration) {
    int f = osteon_skeleton_data_find_animation(s->data, from), t = osteon_skeleton_data_find_animation(s->data, to), i;
    for (i = 0; i < s->mixes_count_; i++) if ((int)s->mixes_[i * 3] == f && (int)s->mixes_[i * 3 + 1] == t) { s->mixes_[i * 3 + 2] = duration; return; }
    if (s->mixes_count_ == s->mixes_capacity_) {
        int cap = s->mixes_capacity_ ? s->mixes_capacity_ * 2 : 8;
        float* m = (float*)realloc(s->mixes_, sizeof(float) * 3 * (size_t)cap);
        if (!m) return;
        s->mixes_ = m; s->mixes_capacity_ = cap;
    }
    s->mixes_[s->mixes_count_ * 3] = (float)f; s->mixes_[s->mixes_count_ * 3 + 1] = (float)t; s->mixes_[s->mixes_count_ * 3 + 2] = duration;
    s->mixes_count_++;
}

static float osteon__mix_duration(const osteon_animation_state* s, int from, int to) {
    int i;
    for (i = 0; i < s->mixes_count_; i++) if ((int)s->mixes_[i * 3] == from && (int)s->mixes_[i * 3 + 1] == to) return s->mixes_[i * 3 + 2];
    return s->default_mix;
}

static osteon_track_entry* osteon__new_entry(const osteon_animation_state* s, int animation, int loop) {
    osteon_track_entry* e = (osteon_track_entry*)calloc(1, sizeof(osteon_track_entry));
    if (!e) return NULL;
    e->animation = animation; e->loop = loop; e->last_time = -1; e->time_scale = 1; e->alpha = 1;
    if (animation >= 0 && animation < s->data->animations_count) e->animation_end = s->data->animations[animation].duration;
    return e;
}

static int osteon__ensure_track(osteon_animation_state* s, int track) {
    if (track < 0) return 0;
    if (track >= s->tracks_count) {
        osteon_track_entry** t = (osteon_track_entry**)realloc(s->tracks, sizeof(osteon_track_entry*) * (size_t)(track + 1));
        int i;
        if (!t) return 0;
        for (i = s->tracks_count; i <= track; i++) t[i] = NULL;
        s->tracks = t; s->tracks_count = track + 1;
    }
    return 1;
}

osteon_track_entry* osteon_animation_state_set_animation(osteon_animation_state* s, int track, int animation, int loop) {
    osteon_track_entry *e, *cur;
    if (!osteon__ensure_track(s, track)) return NULL;
    e = osteon__new_entry(s, animation, loop);
    if (!e) return NULL;
    cur = s->tracks[track];
    if (cur && cur->animation >= 0) {
        osteon__free_entry(cur->next); cur->next = NULL;  /* queued animations are dropped */
        osteon__free_entry(cur->from); cur->from = NULL;  /* only one level of crossfade is kept */
        e->from = cur; e->mix_duration = osteon__mix_duration(s, cur->animation, animation);
    } else osteon__free_entry(cur);
    s->tracks[track] = e;
    return e;
}

osteon_track_entry* osteon_animation_state_set_animation_by_name(osteon_animation_state* s, int track, const char* name, int loop) {
    int a = osteon_skeleton_data_find_animation(s->data, name);
    return a < 0 ? NULL : osteon_animation_state_set_animation(s, track, a, loop);
}

osteon_track_entry* osteon_animation_state_add_animation_by_name(osteon_animation_state* s, int track, const char* name, int loop, float delay) {
    int animation = osteon_skeleton_data_find_animation(s->data, name);
    osteon_track_entry *last, *e;
    if (animation < 0) return NULL;
    if (track >= s->tracks_count || track < 0 || !s->tracks[track]) return osteon_animation_state_set_animation(s, track, animation, loop);
    last = s->tracks[track];
    while (last->next) last = last->next;
    e = osteon__new_entry(s, animation, loop);
    if (!e) return NULL;
    if (delay <= 0) {
        delay = last->animation_end - last->animation_start + delay - osteon__mix_duration(s, last->animation, animation);
        if (delay < 0) delay = 0;
    }
    e->delay = delay;
    last->next = e;
    return e;
}

void osteon_animation_state_clear_track(osteon_animation_state* s, int track) {
    if (track >= 0 && track < s->tracks_count) { osteon__free_entry(s->tracks[track]); s->tracks[track] = NULL; }
}

void osteon_animation_state_clear_tracks(osteon_animation_state* s) {
    int i;
    for (i = 0; i < s->tracks_count; i++) osteon__free_entry(s->tracks[i]);
    s->tracks_count = 0;
}

void osteon_animation_state_update(osteon_animation_state* s, float delta) {
    int i;
    delta *= s->time_scale;
    for (i = 0; i < s->tracks_count; i++) {
        osteon_track_entry* t = s->tracks[i];
        float d;
        if (!t) continue;
        d = delta * t->time_scale;
        t->last_time = t->track_time;
        t->track_time += d;
        if (t->from) {
            t->mix_time += d;
            if (t->mix_time >= t->mix_duration) { osteon__free_entry(t->from); t->from = NULL; }
            else { t->from->last_time = t->from->track_time; t->from->track_time += d; }
        }
        if (t->next) {
            float dur = t->animation_end - t->animation_start;
            if (t->track_time >= t->next->delay || (!t->loop && t->track_time >= dur && t->next->delay <= t->track_time)) {
                osteon_track_entry* n = t->next;
                osteon__free_entry(t->from); t->from = NULL;
                n->from = t; n->mix_duration = osteon__mix_duration(s, t->animation, n->animation);
                t->next = NULL;
                s->tracks[i] = n;
            }
        }
    }
}

void osteon_animation_state_apply(osteon_animation_state* s, osteon_skeleton* sk) {
    int ti, i;
    s->events_.count = 0;
    for (ti = 0; ti < s->tracks_count; ti++) {
        osteon_track_entry* t = s->tracks[ti];
        const osteon_animation* a;
        int blend, before;
        float alpha, dur, time, last;
        if (!t || t->animation < 0 || t->animation >= s->data->animations_count) continue;
        blend = ti == 0 ? OSTEON_MIX_FIRST : OSTEON_MIX_REPLACE;
        alpha = t->alpha;
        if (t->from && t->from->animation >= 0 && t->from->animation < s->data->animations_count) {
            float m;
            osteon_animation_apply(&s->data->animations[t->from->animation], sk, t->from->last_time, t->from->track_time, t->from->loop, NULL, 1, blend);
            blend = OSTEON_MIX_REPLACE;
            m = t->mix_duration > 0 ? t->mix_time / t->mix_duration : 1;
            alpha *= m < 1 ? m : 1;
        }
        a = &s->data->animations[t->animation]; dur = a->duration;
        time = t->loop ? t->track_time : (t->track_time < dur ? t->track_time : dur);
        last = t->last_time < 0 ? -1 : (t->loop ? t->last_time : (t->last_time < dur ? t->last_time : dur));
        before = s->events_.count;
        osteon_animation_apply(a, sk, last, time, t->loop, &s->events_, alpha, blend);
        if (s->on_event) for (i = before; i < s->events_.count; i++) s->on_event(s, ti, &s->events_.items[i], s->user_data);
    }
}

/* ---------------------------------------------------------------- atlas */

static int osteon__atlas_nums(const char* v, int* out, int max) {
    int n = 0;
    while (*v && n < max) {
        int neg = 0, x = 0, any = 0;
        while (*v == ' ' || *v == '\t') v++;
        if (*v == '-') { neg = 1; v++; } else if (*v == '+') v++;
        while (*v >= '0' && *v <= '9') { x = x * 10 + (*v++ - '0'); any = 1; }
        out[n++] = any ? (neg ? -x : x) : 0;
        while (*v && *v != ',') v++;
        if (*v == ',') v++; else break;
    }
    return n;
}

static char* osteon__trim(char* s) {
    char* e;
    while (*s == ' ' || *s == '\t' || *s == '\r') s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
    return s;
}

osteon_atlas* osteon_atlas_parse(const char* text, size_t length, const char* dir) {
    osteon_atlas* atlas = (osteon_atlas*)calloc(1, sizeof(osteon_atlas));
    size_t dirlen = dir ? strlen(dir) : 0, extra;
    char *buf, *line, *paths;
    int need_page = 1, lines = 1, i;
    osteon_atlas_region* cur = NULL;
    if (!atlas) return NULL;
    for (i = 0; i < (int)length; i++) if (text[i] == '\n') lines++;
    /* one buffer: the text (split into lines in place), then page paths, then region keys */
    extra = (size_t)lines * (dirlen + 2) + (size_t)lines * 16 + length + 16;
    buf = atlas->text_ = (char*)malloc(length + 1 + extra);
    atlas->pages = (osteon_atlas_page*)calloc((size_t)lines, sizeof(osteon_atlas_page));
    atlas->regions = (osteon_atlas_region*)calloc((size_t)lines, sizeof(osteon_atlas_region));
    if (!buf || !atlas->pages || !atlas->regions) { osteon_atlas_free(atlas); return NULL; }
    memcpy(buf, text, length); buf[length] = 0;
    paths = buf + length + 1;
    line = buf;
    while (line) {
        char* nl = strchr(line, '\n');
        char *l, *colon;
        if (nl) *nl = 0;
        l = osteon__trim(line);
        line = nl ? nl + 1 : NULL;
        if (!*l) { need_page = 1; cur = NULL; continue; }
        colon = strchr(l, ':');
        if (colon) {
            int n[4], c;
            char* k = l; char* v = colon + 1;
            *colon = 0;
            k = osteon__trim(k); v = osteon__trim(v);
            if (cur) {
                c = osteon__atlas_nums(v, n, 4);
                if (!strcmp(k, "bounds") && c >= 4) { cur->x = n[0]; cur->y = n[1]; cur->w = n[2]; cur->h = n[3]; }
                else if (!strcmp(k, "xy") && c >= 2) { cur->x = n[0]; cur->y = n[1]; }
                else if (!strcmp(k, "size") && c >= 2) { cur->w = n[0]; cur->h = n[1]; }
                else if (!strcmp(k, "offsets") && c >= 4) { cur->off_x = n[0]; cur->off_y = n[1]; cur->orig_w = n[2]; cur->orig_h = n[3]; }
                else if (!strcmp(k, "orig") && c >= 2) { cur->orig_w = n[0]; cur->orig_h = n[1]; }
                else if (!strcmp(k, "offset") && c >= 2) { cur->off_x = n[0]; cur->off_y = n[1]; }
                else if (!strcmp(k, "rotate")) cur->rotated = !strcmp(v, "true") || !strcmp(v, "90");
                else if (!strcmp(k, "index")) cur->index = c > 0 ? n[0] : -1;
            } else if (atlas->pages_count > 0) {
                osteon_atlas_page* page = &atlas->pages[atlas->pages_count - 1];
                c = osteon__atlas_nums(v, n, 2);
                if (!strcmp(k, "size") && c >= 2) { page->width = n[0]; page->height = n[1]; }
                else if (!strcmp(k, "filter")) page->filter = v;
            }
            continue;
        }
        if (need_page) {
            osteon_atlas_page* page = &atlas->pages[atlas->pages_count++];
            size_t nl2 = strlen(l);
            page->name = l; page->filter = "Linear,Linear";
            page->path = paths;
            if (dirlen) { memcpy(paths, dir, dirlen); paths += dirlen; if (dir[dirlen - 1] != '/' && dir[dirlen - 1] != '\\') *paths++ = '/'; }
            memcpy(paths, l, nl2 + 1); paths += nl2 + 1;
            need_page = 0; cur = NULL;
        } else if (atlas->pages_count > 0) {
            cur = &atlas->regions[atlas->regions_count++];
            cur->name = l; cur->key = l; cur->page = atlas->pages_count - 1; cur->index = -1;
        }
    }
    for (i = 0; i < atlas->regions_count; i++) {
        osteon_atlas_region* r = &atlas->regions[i];
        if (r->orig_w <= 0) r->orig_w = r->w;
        if (r->orig_h <= 0) r->orig_h = r->h;
        if (r->index >= 0) { r->key = paths; paths += snprintf(paths, strlen(r->name) + 16, "%s_%d", r->name, r->index) + 1; }
    }
    return atlas;
}

osteon_atlas* osteon_atlas_load_file(const char* path) {
    size_t n, dl = 0; char* text = osteon_read_file(path, &n); char dir[1024]; const char* p; osteon_atlas* a;
    if (!text) return NULL;
    for (p = path; *p; p++) if (*p == '/' || *p == '\\') dl = (size_t)(p - path) + 1;
    if (dl >= sizeof dir) dl = 0;
    memcpy(dir, path, dl); dir[dl] = 0;
    a = osteon_atlas_parse(text, n, dir);
    free(text);
    return a;
}

void osteon_atlas_free(osteon_atlas* atlas) {
    if (!atlas) return;
    free(atlas->pages); free(atlas->regions); free(atlas->text_); free(atlas);
}

const osteon_atlas_region* osteon_atlas_find(const osteon_atlas* atlas, const char* name) {
    int i;
    for (i = atlas->regions_count - 1; i >= 0; i--) if (atlas->regions[i].index >= 0 && !strcmp(atlas->regions[i].key, name)) return &atlas->regions[i];
    for (i = 0; i < atlas->regions_count; i++) if (!strcmp(atlas->regions[i].name, name)) return &atlas->regions[i];
    return NULL;
}

static void osteon__page_uv(const osteon_atlas_region* r, const osteon_atlas_page* p, float u, float v, float* out) {
    float ix = u * r->orig_w - r->off_x, iy = v * r->orig_h - (r->orig_h - r->off_y - r->h), px, py;
    if (r->rotated) { px = r->x + (r->h - iy); py = r->y + ix; }
    else { px = r->x + ix; py = r->y + iy; }
    out[0] = p->width > 0 ? px / p->width : 0;
    out[1] = p->height > 0 ? py / p->height : 0;
}

/* ---------------------------------------------------------------- mesh builder */

osteon_mesh_builder* osteon_mesh_builder_create(const osteon_atlas* atlas) {
    osteon_mesh_builder* b = (osteon_mesh_builder*)calloc(1, sizeof(osteon_mesh_builder));
    if (!b) return NULL;
    b->atlas = atlas; b->use_clipping = 1; b->cur_ = -1; b->clip_end_ = -1;
    return b;
}

void osteon_mesh_builder_free(osteon_mesh_builder* b) {
    int i;
    if (!b) return;
    for (i = 0; i < b->batches_capacity_; i++) { free(b->batches[i].positions); free(b->batches[i].uvs); free(b->batches[i].colors); free(b->batches[i].indices); }
    free(b->batches); free(b->clip_); free(b->world_); free(b->uv_); free(b);
}

static int osteon__grow(void** p, int* cap, int need, size_t elem) {
    if (need <= *cap) return 1;
    {
        int c = *cap ? *cap : 64;
        void* n;
        while (c < need) c *= 2;
        n = realloc(*p, elem * (size_t)c);
        if (!n) return 0;
        *p = n; *cap = c;
    }
    return 1;
}

static osteon_batch* osteon__batch_for(osteon_mesh_builder* b, int page, int blend) {
    osteon_batch* batch;
    if (b->cur_ >= 0 && b->batches[b->cur_].page == page && b->batches[b->cur_].blend == blend) return &b->batches[b->cur_];
    if (b->batches_count == b->batches_capacity_) {
        int cap = b->batches_capacity_ ? b->batches_capacity_ * 2 : 8;
        osteon_batch* n = (osteon_batch*)realloc(b->batches, sizeof(osteon_batch) * (size_t)cap);
        if (!n) return NULL;
        memset(n + b->batches_capacity_, 0, sizeof(osteon_batch) * (size_t)(cap - b->batches_capacity_));
        b->batches = n; b->batches_capacity_ = cap;
    }
    batch = &b->batches[b->batches_count];
    batch->page = page; batch->blend = blend; batch->vertex_count = 0; batch->index_count = 0;
    b->cur_ = b->batches_count++;
    return batch;
}

static int osteon__batch_reserve(osteon_batch* batch, int vertices, int indices) {
    int need = batch->vertex_count + vertices;
    if (need > batch->vertex_capacity_) {
        int c = batch->vertex_capacity_ ? batch->vertex_capacity_ : 64;
        float* p;
        while (c < need) c *= 2;
        if (!(p = (float*)realloc(batch->positions, sizeof(float) * 2 * (size_t)c))) return 0;
        batch->positions = p;
        if (!(p = (float*)realloc(batch->uvs, sizeof(float) * 2 * (size_t)c))) return 0;
        batch->uvs = p;
        if (!(p = (float*)realloc(batch->colors, sizeof(float) * 4 * (size_t)c))) return 0;
        batch->colors = p;
        batch->vertex_capacity_ = c;
    }
    return osteon__grow((void**)&batch->indices, &batch->index_capacity_, batch->index_count + indices, sizeof(int));
}

static float osteon__polygon_area(const float* p, int n) {
    float a = 0; int i;
    for (i = 0; i < n; i++) { int j = (i + 1) % n; a += p[i * 2] * p[j * 2 + 1] - p[j * 2] * p[i * 2 + 1]; }
    return a / 2;
}
static int osteon__point_in_tri(float px, float py, float ax, float ay, float bx, float by, float cx, float cy) {
    float d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
    float d2 = (px - cx) * (by - cy) - (bx - cx) * (py - cy);
    float d3 = (px - ax) * (cy - ay) - (cx - ax) * (py - ay);
    int neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
    return !(neg && pos);
}

/* Ear clipping of the clip polygon into counter-clockwise triangles (6 floats each) in b->clip_. */
static void osteon__convexes(osteon_mesh_builder* b, const float* poly, int n) {
    int* idx; int count = n, guard = 0, i;
    b->clip_count_ = 0;
    if (n < 3) return;
    idx = (int*)malloc(sizeof(int) * (size_t)n);
    if (!idx || !osteon__grow((void**)&b->clip_, &b->clip_capacity_, n * 6, sizeof(float))) { free(idx); return; }
    for (i = 0; i < n; i++) idx[i] = i;
    if (osteon__polygon_area(poly, n) < 0) for (i = 0; i < n / 2; i++) { int t = idx[i]; idx[i] = idx[n - 1 - i]; idx[n - 1 - i] = t; }
    while (count > 3 && guard < 10000) {
        int clipped = 0;
        guard++;
        for (i = 0; i < count; i++) {
            int i0 = idx[(i + count - 1) % count], i1 = idx[i], i2 = idx[(i + 1) % count], j, inside = 0;
            float ax = poly[i0 * 2], ay = poly[i0 * 2 + 1], bx = poly[i1 * 2], by = poly[i1 * 2 + 1], cx = poly[i2 * 2], cy = poly[i2 * 2 + 1];
            float* t;
            if ((bx - ax) * (cy - ay) - (by - ay) * (cx - ax) <= 0) continue; /* reflex */
            for (j = 0; j < count; j++) {
                int q = idx[j];
                if (q == i0 || q == i1 || q == i2) continue;
                if (osteon__point_in_tri(poly[q * 2], poly[q * 2 + 1], ax, ay, bx, by, cx, cy)) { inside = 1; break; }
            }
            if (inside) continue;
            t = b->clip_ + b->clip_count_++ * 6;
            t[0] = ax; t[1] = ay; t[2] = bx; t[3] = by; t[4] = cx; t[5] = cy;
            memmove(&idx[i], &idx[i + 1], sizeof(int) * (size_t)(count - i - 1));
            count--;
            clipped = 1;
            break;
        }
        if (!clipped) break;
    }
    if (count == 3) {
        float* t = b->clip_ + b->clip_count_++ * 6;
        t[0] = poly[idx[0] * 2]; t[1] = poly[idx[0] * 2 + 1]; t[2] = poly[idx[1] * 2]; t[3] = poly[idx[1] * 2 + 1]; t[4] = poly[idx[2] * 2]; t[5] = poly[idx[2] * 2 + 1];
    }
    free(idx);
}

static void osteon__world_polygon(const osteon_skeleton* sk, const osteon_slot* slot, const osteon_attachment* att, float* out) {
    const osteon_bone* bone = &sk->bones[slot->bone];
    int n = att->world_vertices_length, i, b = 0, vi = 0, w;
    if (att->bones_count == 0) {
        for (i = 0; i + 1 < n; i += 2) {
            float vx = i + 1 < att->vertices_count ? att->vertices[i] : 0, vy = i + 1 < att->vertices_count ? att->vertices[i + 1] : 0;
            out[i] = vx * bone->a + vy * bone->b + bone->world_x; out[i + 1] = vx * bone->c + vy * bone->d + bone->world_y;
        }
        return;
    }
    for (w = 0; w < n; w += 2) {
        float wx = 0, wy = 0;
        int cnt = b < att->bones_count ? att->bones[b++] : 0, k;
        for (k = 0; k < cnt; k++) {
            const osteon_bone* bn = &sk->bones[att->bones[b++]];
            float vx = att->vertices[vi], vy = att->vertices[vi + 1], weight = att->vertices[vi + 2];
            wx += (vx * bn->a + vy * bn->b + bn->world_x) * weight; wy += (vx * bn->c + vy * bn->d + bn->world_y) * weight;
            vi += 3;
        }
        out[w] = wx; out[w + 1] = wy;
    }
}

static void osteon__frame_name(const osteon_attachment* a, int frame, char* out, size_t size) {
    const char* path = *a->path ? a->path : a->name;
    char digits[32];
    int len;
    if (a->seq_count <= 0) { snprintf(out, size, "%s", path); return; }
    len = snprintf(digits, sizeof digits, "%d", a->seq_start + frame);
    snprintf(out, size, "%s%.*s%s", path, a->seq_digits > len ? a->seq_digits - len : 0, "0000000000000000", digits);
}

static float osteon__side(float ax, float ay, float bx, float by, float px, float py) { return (bx - ax) * (py - ay) - (by - ay) * (px - ax); }

static void osteon__clip_triangle(osteon_mesh_builder* b, osteon_batch* batch, const float* w, const float* uv, int i0, int i1, int i2, const float* col) {
    int c;
    for (c = 0; c < b->clip_count_; c++) {
        const float* convex = b->clip_ + c * 6;
        float poly[2][16][4];
        int n = 3, e, cur = 0, k;
        int ids[3]; ids[0] = i0; ids[1] = i1; ids[2] = i2;
        for (k = 0; k < 3; k++) { poly[0][k][0] = w[ids[k] * 2]; poly[0][k][1] = w[ids[k] * 2 + 1]; poly[0][k][2] = uv[ids[k] * 2]; poly[0][k][3] = uv[ids[k] * 2 + 1]; }
        for (e = 0; e < 3; e++) {
            float ex = convex[e * 2], ey = convex[e * 2 + 1], fx = convex[((e + 1) % 3) * 2], fy = convex[((e + 1) % 3) * 2 + 1];
            int m = 0, i;
            if (n == 0) break;
            for (i = 0; i < n; i++) {
                const float* p = poly[cur][i]; const float* pv = poly[cur][(i + n - 1) % n];
                float sc = osteon__side(ex, ey, fx, fy, p[0], p[1]), sp = osteon__side(ex, ey, fx, fy, pv[0], pv[1]);
                if (sc >= 0) {
                    if (sp < 0 && m < 16) { float t = sp / (sp - sc); int q; for (q = 0; q < 4; q++) poly[1 - cur][m][q] = pv[q] + (p[q] - pv[q]) * t; m++; }
                    if (m < 16) { memcpy(poly[1 - cur][m], p, sizeof(float) * 4); m++; }
                } else if (sp >= 0 && m < 16) { float t = sp / (sp - sc); int q; for (q = 0; q < 4; q++) poly[1 - cur][m][q] = pv[q] + (p[q] - pv[q]) * t; m++; }
            }
            cur = 1 - cur; n = m;
        }
        if (n < 3) continue;
        if (!osteon__batch_reserve(batch, n, (n - 2) * 3)) return;
        {
            int base = batch->vertex_count;
            for (k = 0; k < n; k++) {
                int v = batch->vertex_count++;
                batch->positions[v * 2] = poly[cur][k][0]; batch->positions[v * 2 + 1] = poly[cur][k][1];
                batch->uvs[v * 2] = poly[cur][k][2]; batch->uvs[v * 2 + 1] = poly[cur][k][3];
                memcpy(&batch->colors[v * 4], col, sizeof(float) * 4);
            }
            for (k = 1; k < n - 1; k++) { batch->indices[batch->index_count++] = base; batch->indices[batch->index_count++] = base + k; batch->indices[batch->index_count++] = base + k + 1; }
        }
    }
}

static void osteon__add_attachment(osteon_mesh_builder* b, const osteon_skeleton* sk, const osteon_slot* slot, const osteon_attachment* att) {
    static const int region_tris[6] = {0, 1, 2, 2, 3, 0};
    static const float region_uvs[8] = {0, 1, 0, 0, 1, 0, 1, 1};
    const osteon_slot_data* sd = &sk->data->slots[slot->index];
    int frame = slot->sequence_index >= 0 ? slot->sequence_index : att->seq_setup;
    char name[512];
    const osteon_atlas_region* region;
    const osteon_atlas_page* page;
    const float* src_uv; const int* tris; int vcount, tcount, i;
    float col[4];
    osteon_batch* batch;
    osteon__frame_name(att, frame, name, sizeof name);
    region = osteon_atlas_find(b->atlas, name);
    if (!region) return;
    page = &b->atlas->pages[region->page];
    if (att->type == OSTEON_ATTACHMENT_REGION) { vcount = 4; tris = region_tris; tcount = 6; src_uv = region_uvs; }
    else {
        const osteon_attachment* geom = osteon__geometry(att);
        if (!geom || geom->uvs_count == 0) return;
        vcount = geom->world_vertices_length / 2; src_uv = geom->uvs; tris = geom->triangles; tcount = geom->triangles_count;
        if (geom->uvs_count < vcount * 2) return;
    }
    if (!osteon__grow((void**)&b->world_, &b->world_capacity_, vcount * 2 + 8, sizeof(float))) return;
    if (osteon_skeleton_world_vertices(sk, slot, att, b->world_) < vcount * 2) return;
    if (!osteon__grow((void**)&b->uv_, &b->uv_capacity_, vcount * 2, sizeof(float))) return;
    col[0] = sk->color.r * slot->color.r * att->color.r; col[1] = sk->color.g * slot->color.g * att->color.g;
    col[2] = sk->color.b * slot->color.b * att->color.b; col[3] = sk->color.a * slot->color.a * att->color.a;
    for (i = 0; i < vcount; i++) osteon__page_uv(region, page, src_uv[i * 2], src_uv[i * 2 + 1], b->uv_ + i * 2); /* page v points down */
    if (b->split_attachments) b->cur_ = -1;
    batch = osteon__batch_for(b, region->page, sd->blend);
    if (!batch) return;
    memcpy(batch->color, col, sizeof col);
    if (b->clipping_) { for (i = 0; i + 2 < tcount; i += 3) osteon__clip_triangle(b, batch, b->world_, b->uv_, tris[i], tris[i + 1], tris[i + 2], col); }
    else {
        int base = batch->vertex_count;
        if (!osteon__batch_reserve(batch, vcount, tcount)) return;
        for (i = 0; i < vcount; i++) {
            int v = batch->vertex_count++;
            batch->positions[v * 2] = b->world_[i * 2]; batch->positions[v * 2 + 1] = b->world_[i * 2 + 1];
            batch->uvs[v * 2] = b->uv_[i * 2]; batch->uvs[v * 2 + 1] = b->uv_[i * 2 + 1];
            memcpy(&batch->colors[v * 4], col, sizeof col);
        }
        for (i = 0; i < tcount; i++) batch->indices[batch->index_count++] = base + tris[i];
    }
}

void osteon_mesh_builder_build(osteon_mesh_builder* b, const osteon_skeleton* sk) {
    int i;
    b->batches_count = 0; b->cur_ = -1; b->clipping_ = 0;
    for (i = 0; i < sk->slots_count; i++) {
        const osteon_slot* slot = &sk->slots[sk->draw_order[i]];
        const osteon_attachment* att = osteon_skeleton_attachment_for(sk, slot);
        if (!sk->bones[slot->bone].active) { if (b->clipping_ && slot->index == b->clip_end_) b->clipping_ = 0; continue; }
        if (att && att->type == OSTEON_ATTACHMENT_CLIPPING && b->use_clipping) {
            if (osteon__grow((void**)&b->world_, &b->world_capacity_, att->world_vertices_length + 8, sizeof(float))) {
                osteon__world_polygon(sk, slot, att, b->world_);
                osteon__convexes(b, b->world_, att->world_vertices_length / 2);
            } else b->clip_count_ = 0;
            b->clip_end_ = att->end_slot_index;
            b->clipping_ = b->clip_count_ > 0;
            continue;
        }
        if (att && (att->type == OSTEON_ATTACHMENT_REGION || att->type == OSTEON_ATTACHMENT_MESH || att->type == OSTEON_ATTACHMENT_LINKED_MESH))
            osteon__add_attachment(b, sk, slot, att);
        if (b->clipping_ && slot->index == b->clip_end_) b->clipping_ = 0;
    }
}

#endif /* OSTEON_IMPLEMENTATION_DONE */
#endif /* OSTEON_IMPLEMENTATION */
