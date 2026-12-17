/* Shared by the C picture tests (picture_sdl.c, picture_raylib.c). Same posing, framing and rules as
 * runtimes/web/tests/picture_test.html:
 * - Both pictures are compared as premultiplied colour (the editor writes straight alpha).
 * - Partly transparent pixels are edges and are covered by the area check instead.
 * - A solid pixel only counts as different when no pixel within 1 pixel of it in the other picture matches. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define PIC_PAD 4
#define PIC_CHANNEL_TOL (48.0f / 255.0f)
#define PIC_MAX_BAD 0.005
#define PIC_MAX_COVERAGE 0.01

typedef struct pic_setup {
    osteon_skeleton_data* data;
    osteon_atlas* atlas;
    osteon_skeleton* sk;
    osteon_animation_state* state;
    osteon_mesh_builder* mesh;
    float k, cx, cy; /* skeleton scale and the centre of the drawn box */
    int w, h;        /* picture size */
} pic_setup;

/* Loads and poses the rig (animation set, advance 0, then advance t) and frames it like the editor's export. */
static int pic_prepare(pic_setup* p, const char* rig, const char* atlas, const char* anim, float t, float box_w, float box_h) {
    char err[256];
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f, sx, sy;
    int i, v, pass;
    p->data = osteon_skeleton_data_load_file(rig, err, sizeof err);
    if (!p->data) { printf("PICTURE FAIL cannot load %s: %s\n", rig, err); return 0; }
    p->atlas = osteon_atlas_load_file(atlas);
    if (!p->atlas) { printf("PICTURE FAIL cannot load %s\n", atlas); return 0; }
    p->sk = osteon_skeleton_create(p->data);
    p->state = osteon_animation_state_create(p->data);
    if (strcmp(anim, "-")) osteon_animation_state_set_animation_by_name(p->state, 0, anim, 1);
    for (pass = 0; pass < 2; pass++) {
        osteon_animation_state_update(p->state, pass ? t : 0);
        osteon_skeleton_set_to_setup_pose(p->sk);
        osteon_animation_state_apply(p->state, p->sk);
        osteon_skeleton_update_world_transform(p->sk);
    }
    p->mesh = osteon_mesh_builder_create(p->atlas);
    osteon_mesh_builder_build(p->mesh, p->sk);
    for (i = 0; i < p->mesh->batches_count; i++)
        for (v = 0; v < p->mesh->batches[i].vertex_count; v++) {
            float x = p->mesh->batches[i].positions[v * 2], y = p->mesh->batches[i].positions[v * 2 + 1];
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    if (x0 > x1) { printf("PICTURE FAIL nothing drawn\n"); return 0; }
    sx = fmaxf(1e-3f, x1 - x0); sy = fmaxf(1e-3f, y1 - y0);
    p->k = fminf((box_w - PIC_PAD * 2) / sx, (box_h - PIC_PAD * 2) / sy);
    p->w = (int)ceilf(sx * p->k) + PIC_PAD * 2;
    p->h = (int)ceilf(sy * p->k) + PIC_PAD * 2;
    p->cx = x0 + sx / 2; p->cy = y0 + sy / 2;
    return 1;
}

/* Where the skeleton's origin goes on the w x h picture (y down), at scale k. */
static float pic_origin_x(const pic_setup* p) { return p->w / 2.0f - p->k * p->cx; }
static float pic_origin_y(const pic_setup* p) { return p->h / 2.0f + p->k * p->cy; }

static void pic_free(pic_setup* p) {
    if (p->mesh) osteon_mesh_builder_free(p->mesh);
    if (p->state) osteon_animation_state_free(p->state);
    if (p->sk) osteon_skeleton_free(p->sk);
    if (p->atlas) osteon_atlas_free(p->atlas);
    if (p->data) osteon_skeleton_data_free(p->data);
}

static float pic_diff(const float* a, const float* b) {
    float d = fabsf(a[0] - b[0]), e;
    if ((e = fabsf(a[1] - b[1])) > d) d = e;
    if ((e = fabsf(a[2] - b[2])) > d) d = e;
    if ((e = fabsf(a[3] - b[3])) > d) d = e;
    return d;
}

static int pic_near_match(const float* A, int i, const float* B, int x, int y, int w, int h) {
    int dx, dy;
    for (dy = -1; dy <= 1; dy++)
        for (dx = -1; dx <= 1; dx++) {
            int nx = x + dx, ny = y + dy;
            if (nx >= 0 && ny >= 0 && nx < w && ny < h && pic_diff(A + i, B + (ny * w + nx) * 4) <= PIC_CHANNEL_TOL) return 1;
        }
    return 0;
}

/* editor: straight-alpha RGBA, rows top-down. engine: premultiplied RGBA, rows top-down. Prints the verdict line. */
static int pic_compare(const char* label, const unsigned char* editor, int ew, int eh, const unsigned char* engine, int w, int h) {
    float *E, *W;
    double coverE = 0, coverW = 0, total = 0, bad_frac, cover;
    int x, y, solid = 0, bad = 0, ok;
    if (ew != w || eh != h) { printf("PICTURE FAIL %s size: editor %dx%d, runtime %dx%d\n", label, ew, eh, w, h); return 0; }
    E = (float*)malloc(sizeof(float) * 4 * (size_t)w * (size_t)h);
    W = (float*)malloc(sizeof(float) * 4 * (size_t)w * (size_t)h);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            int i = (y * w + x) * 4, c;
            float ea = editor[i + 3] / 255.0f;
            for (c = 0; c < 3; c++) E[i + c] = editor[i + c] / 255.0f * ea;
            E[i + 3] = ea;
            for (c = 0; c < 4; c++) W[i + c] = engine[i + c] / 255.0f;
            coverE += ea; coverW += W[i + 3];
        }
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            int i = (y * w + x) * 4;
            float d;
            if (E[i + 3] < 0.98f || W[i + 3] < 0.98f) continue;
            solid++;
            d = pic_diff(E + i, W + i);
            total += d;
            if (d > PIC_CHANNEL_TOL && !(pic_near_match(E, i, W, x, y, w, h) && pic_near_match(W, i, E, x, y, w, h))) bad++;
        }
    free(E); free(W);
    bad_frac = (double)bad / (solid > 0 ? solid : 1);
    cover = fabs(coverE - coverW) / (coverE > 1 ? coverE : 1);
    ok = solid > 0 && bad_frac <= PIC_MAX_BAD && cover <= PIC_MAX_COVERAGE;
    printf("PICTURE %s %s  %dx%d  differing solid pixels %.2f%%  area difference %.2f%%  mean difference %.2f/255\n", ok ? "ok  " : "FAIL", label, w, h,
           bad_frac * 100, cover * 100, total / (solid > 0 ? solid : 1) * 255);
    return ok;
}
