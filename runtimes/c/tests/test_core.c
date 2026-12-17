/* Checks the C runtime core against poses dumped from the C++ engine (osteon_golden).
 *   test_core <skeleton.json> <golden.json>
 * Same checks and tolerance as runtimes/web/tests/test_core.mjs. */
#define OSTEON_IMPLEMENTATION
#include "../osteon.h"

static int checks = 0, failures = 0;

static void near(const char* label, const char* what, int i, int k, double expect, double got) {
    double tol = 2e-3 + 1e-4 * fabs(expect);
    checks++;
    if (!(fabs(expect - got) <= tol)) {
        failures++;
        if (failures < 25) printf("  MISMATCH %s %s %d[%d]: expected %g got %g\n", label, what, i, k, expect, got);
    }
}

static int split(char* s, char** parts, int max) {
    int n = 0;
    parts[n++] = s;
    for (; *s && n < max; s++) if (*s == ':') { *s = 0; parts[n++] = s + 1; }
    return n;
}

int main(int argc, char** argv) {
    char err[256];
    osteon_skeleton_data* data;
    size_t glen;
    char* gtext;
    osteon__jp jp;
    osteon__jv golden;
    const osteon__jv* samples;
    int s, i, k;
    float* verts = NULL;
    int verts_cap = 0;
    if (argc < 3) { printf("usage: test_core <skeleton.json> <golden.json>\n"); return 2; }
    data = osteon_skeleton_data_load_file(argv[1], err, sizeof err);
    if (!data) { printf("ERROR %s\n", err); return 1; }
    for (i = 0; i < data->warnings_count; i++) printf("warning: %s\n", data->warnings[i]);
    gtext = osteon_read_file(argv[2], &glen);
    if (!gtext) { printf("ERROR cannot read %s\n", argv[2]); return 1; }
    jp.p = gtext; jp.end = gtext + glen; jp.err = NULL;
    if (!osteon__jparse(&jp, &golden, 0)) { printf("ERROR golden JSON: %s\n", jp.err); return 1; }
    samples = osteon__jget(&golden, "samples");
    for (s = 0; samples && s < samples->n; s++) {
        const osteon__jv* sj = &samples->items[s];
        char label[256], buf[256];
        char* p[8];
        int np, before = failures;
        const osteon__jv *bones = osteon__jget(sj, "bones"), *order = osteon__jget(sj, "drawOrder"), *slots = osteon__jget(sj, "slots");
        osteon_skeleton* sk = osteon_skeleton_create(data);
        snprintf(label, sizeof label, "%s", osteon__jstr(sj, "name", ""));
        snprintf(buf, sizeof buf, "%s", label);
        np = split(buf, p, 8);
        if (!strcmp(p[0], "apply")) {
            int a = osteon_skeleton_data_find_animation(data, p[1]);
            if (np > 3) { sk->skin = osteon_skeleton_data_find_skin(data, p[3]); if (sk->skin < 0) sk->skin = 0; }
            osteon_skeleton_update_cache(sk);
            osteon_skeleton_set_to_setup_pose(sk);
            if (a >= 0) osteon_animation_apply(&data->animations[a], sk, -1, (float)atof(p[2]), 0, NULL, 1, OSTEON_MIX_SETUP);
            osteon_skeleton_update_world_transform(sk);
        } else {
            osteon_animation_state* st = osteon_animation_state_create(data);
            if (np > 5) { sk->skin = osteon_skeleton_data_find_skin(data, p[5]); if (sk->skin < 0) sk->skin = 0; }
            osteon_skeleton_update_cache(sk);
            osteon_animation_state_set_animation_by_name(st, 0, p[1], 1);
            osteon_animation_state_update(st, (float)atof(p[3]));
            osteon_skeleton_set_to_setup_pose(sk);
            osteon_animation_state_apply(st, sk);
            osteon_animation_state_set_animation_by_name(st, 0, p[2], 1);
            osteon_animation_state_update(st, (float)atof(p[4]));
            osteon_skeleton_set_to_setup_pose(sk);
            osteon_animation_state_apply(st, sk);
            osteon_skeleton_update_world_transform(sk);
            osteon_animation_state_free(st);
        }
        for (i = 0; bones && i < bones->n && i < sk->bones_count; i++) {
            const osteon_bone* b = &sk->bones[i];
            float got[6];
            got[0] = b->a; got[1] = b->b; got[2] = b->c; got[3] = b->d; got[4] = b->world_x; got[5] = b->world_y;
            for (k = 0; k < 6 && k < bones->items[i].n; k++) near(label, "bone", i, k, bones->items[i].items[k].num, got[k]);
        }
        for (i = 0; order && i < order->n; i++) {
            checks++;
            if (i >= sk->slots_count || (int)order->items[i].num != sk->draw_order[i]) { failures++; printf("  MISMATCH drawOrder %s at %d\n", label, i); }
        }
        for (i = 0; slots && i < slots->n; i++) {
            const osteon__jv* slj = &slots->items[i];
            int si = osteon__jint(slj, "i", 0);
            const osteon__jv *color = osteon__jget(slj, "color"), *gv = osteon__jget(slj, "verts");
            const osteon_slot* slot = &sk->slots[si];
            float gc[4];
            gc[0] = slot->color.r; gc[1] = slot->color.g; gc[2] = slot->color.b; gc[3] = slot->color.a;
            for (k = 0; color && k < 4 && k < color->n; k++) near(label, "slot color", si, k, color->items[k].num, gc[k]);
            if (gv) {
                const osteon_attachment* att = osteon_skeleton_attachment_for(sk, slot);
                int n = att ? osteon_skeleton_world_vertices_length(sk, slot, att) : 0;
                if (n > verts_cap) { verts_cap = n; verts = (float*)realloc(verts, sizeof(float) * (size_t)n); }
                if (att && n > 0) n = osteon_skeleton_world_vertices(sk, slot, att, verts);
                checks++;
                if (n != gv->n) { failures++; printf("  MISMATCH no vertices %s slot %d (%d vs %d)\n", label, si, n, gv->n); continue; }
                for (k = 0; k < n; k++) near(label, "slot vert", si, k, gv->items[k].num, verts[k]);
            }
        }
        printf("%s%s\n", failures == before ? "ok   " : "FAIL ", label);
        osteon_skeleton_free(sk);
    }
    printf("%d checks, %d mismatches\n", checks, failures);
    osteon__jfree(&golden);
    free(gtext); free(verts);
    osteon_skeleton_data_free(data);
    return failures == 0 ? 0 : 1;
}
