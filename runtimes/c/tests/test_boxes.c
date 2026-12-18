/* Checks the C runtime's hitbox helpers on runtimes/tests/boxes/rig.json.
 *   test_boxes <rig.json> */
#define OSTEON_IMPLEMENTATION
#include "../osteon.h"

static int checks = 0, failures = 0;
static void check(const char* what, int ok) { checks++; if (!ok) { failures++; printf("  FAIL %s\n", what); } }

/* Boxes of `kind` (or all with -1) the pose shows; the last one's vertices go to `out`. */
static int boxes(const osteon_skeleton* sk, int kind, float* out) {
    int i, n = 0;
    for (i = 0; i < sk->slots_count; i++) {
        const osteon_slot* slot = &sk->slots[i];
        int k = osteon_skeleton_slot_box(sk, slot);
        if (k < 0 || (kind >= 0 && k != kind)) continue;
        if (osteon_skeleton_box_vertices(sk, slot, osteon_skeleton_attachment_for(sk, slot), out) == 8) n++;
    }
    return n;
}

int main(int argc, char** argv) {
    char err[256];
    float hit[8], hurt[8], tmp[8];
    float a[8] = {0, 0, 0, 10, 10, 10, 10, 0}, b[8] = {5, 5, 5, 15, 15, 15, 15, 5}, c[8] = {11, 0, 11, 10, 20, 10, 20, 0};
    float t1[6] = {0, 12, 12, 0, 12, 12}, t2[6] = {0, 0, 5.9f, 0, 0, 5.9f};
    int f, on[4];
    osteon_skeleton_data* data;
    osteon_skeleton* sk;
    const osteon_animation* punch;
    if (argc < 2) return 2;
    data = osteon_skeleton_data_load_file(argv[1], err, sizeof err);
    if (!data) { printf("%s\n", err); return 2; }
    sk = osteon_skeleton_create(data);
    osteon_skeleton_set_to_setup_pose(sk);
    osteon_skeleton_update_world_transform(sk);
    check("three boxes", boxes(sk, -1, tmp) == 3);
    check("one hitbox", boxes(sk, OSTEON_BOX_HIT, hit) == 1);
    check("one hurtbox (slot prefix)", boxes(sk, OSTEON_BOX_HURT, hurt) == 1);
    check("hitbox corners", fabs(hit[0] - 105) < 1e-3 && fabs(hit[1] - 40) < 1e-3 && fabs(hit[4] - 95) < 1e-3 && fabs(hit[5] - 60) < 1e-3);
    check("hit overlaps hurt", osteon_polygons_overlap(hit, 8, hurt, 8));
    punch = &data->animations[osteon_skeleton_data_find_animation(data, "punch")];
    for (f = 1; f <= 4; f++) {
        osteon_skeleton_set_to_setup_pose(sk);
        osteon_animation_apply(punch, sk, -1, f / 30.0f, 0, NULL, 1, OSTEON_MIX_SETUP);
        osteon_skeleton_update_world_transform(sk);
        on[f - 1] = boxes(sk, OSTEON_BOX_HIT, tmp);
    }
    check("punch frames", on[0] == 0 && on[1] == 1 && on[2] == 1 && on[3] == 0);
    check("kinds", osteon_box_kind("HIT_a") == OSTEON_BOX_HIT && osteon_box_kind("push_b") == OSTEON_BOX_PUSH && osteon_box_kind("hitbox") == OSTEON_BOX_NONE);
    check("overlap", osteon_polygons_overlap(a, 8, b, 8) && !osteon_polygons_overlap(a, 8, c, 8));
    check("apart along a diagonal", !osteon_polygons_overlap(t1, 6, t2, 6));
    osteon_skeleton_free(sk);
    osteon_skeleton_data_free(data);
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
