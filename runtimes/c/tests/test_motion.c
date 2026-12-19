/* Plays the scenarios of motion_rig/scripts.json (crossfades, layers, masks, blends, state machines, physics) and checks every
 * sampled pose, event and state against the C++ engine.
 *   test_motion <skeleton.json> <golden.json>
 * Same checks and tolerance as runtimes/web/tests/test_motion.mjs. */
#define OSTEON_IMPLEMENTATION
#include "../osteon.h"

static int checks = 0, failures = 0, completed = 0;
static char at[256], events[4096], expected[4096], entered[128];

static void fail(const char* what, int i, int k, double expect, double got) {
    if (++failures < 25) printf("  MISMATCH %s %s %d[%d]: expected %g got %g\n", at, what, i, k, expect, got);
}
static void near_to(const char* what, int i, int k, double expect, double got) {
    checks++;
    if (!(fabs(expect - got) <= 5e-3 + 2e-4 * fabs(expect))) fail(what, i, k, expect, got);
}
static void same(const char* what, const char* expect, const char* got) {
    checks++;
    if (strcmp(expect, got) && ++failures < 25) printf("  MISMATCH %s %s: expected %s got %s\n", at, what, expect, got);
}
static void on_event(osteon_animation_state* st, int track, const osteon_event* e, void* user) {
    size_t n = strlen(events);
    (void)st; (void)user;
    snprintf(events + n, sizeof events - n, "%d:%s,", track, e->name);
}
static void on_complete(osteon_animation_state* st, int track, const osteon_track_entry* e, void* user) { (void)st; (void)track; (void)e; (void)user; completed++; }
static void on_enter(osteon_state_machine_runner* r, const char* state, void* user) { (void)r; (void)user; snprintf(entered, sizeof entered, "%s", state); }

static double num(const osteon__jv* step, int i) { return i < step->n ? osteon__jitem_num(&step->items[i]) : 0; }
static const char* str(const osteon__jv* step, int i) { return i < step->n && step->items[i].type == OSTEON__J_STR ? step->items[i].str : ""; }

/* Writes JSON again, to hand the machine inside a script to the loader. */
static void write_json(const osteon__jv* v, char** out) {
    int i; char* o = *out;
    switch (v->type) {
    case OSTEON__J_NULL: o += sprintf(o, "null"); break;
    case OSTEON__J_FALSE: o += sprintf(o, "false"); break;
    case OSTEON__J_TRUE: o += sprintf(o, "true"); break;
    case OSTEON__J_NUM: o += sprintf(o, "%.9g", v->num); break;
    case OSTEON__J_STR: o += sprintf(o, "\"%s\"", v->str); break;
    default:
        *o++ = v->type == OSTEON__J_OBJ ? '{' : '[';
        for (i = 0; i < v->n; i++) {
            if (i) *o++ = ',';
            if (v->type == OSTEON__J_OBJ) o += sprintf(o, "\"%s\":", v->keys[i]);
            write_json(&v->items[i], &o);
        }
        *o++ = v->type == OSTEON__J_OBJ ? '}' : ']';
        *o = 0;
    }
    *out = o;
}

static void check_pose(const osteon_skeleton* sk, const osteon__jv* pose) {
    const osteon__jv *bones = osteon__jget(pose, "bones"), *order = osteon__jget(pose, "drawOrder"), *slots = osteon__jget(pose, "slots");
    int i, k;
    for (i = 0; i < bones->n; i++) {
        const osteon_bone* b = &sk->bones[i]; float got[6];
        got[0] = b->a; got[1] = b->b; got[2] = b->c; got[3] = b->d; got[4] = b->world_x; got[5] = b->world_y;
        for (k = 0; k < 6; k++) near_to("bone", i, k, bones->items[i].items[k].num, got[k]);
    }
    for (i = 0; i < order->n; i++) near_to("draw order", i, 0, order->items[i].num, sk->draw_order[i]);
    for (i = 0; i < slots->n; i++) {
        const osteon__jv *slj = &slots->items[i], *color = osteon__jget(slj, "color"), *gv = osteon__jget(slj, "verts");
        int si = osteon__jint(slj, "i", 0);
        const osteon_slot* slot = &sk->slots[si];
        const osteon_attachment* att = osteon_skeleton_attachment_for(sk, slot);
        float gc[4], verts[1024];
        gc[0] = slot->color.r; gc[1] = slot->color.g; gc[2] = slot->color.b; gc[3] = slot->color.a;
        for (k = 0; k < 4; k++) near_to("slot colour", si, k, color->items[k].num, gc[k]);
        same("attachment", osteon__jstr(slj, "att", ""), att ? att->name : "");
        if (gv && att) {
            int n = osteon_skeleton_world_vertices_length(sk, slot, att);
            if (n > 1024 || n != gv->n) { fail("vertex count", si, 0, gv->n, n); continue; }
            osteon_skeleton_world_vertices(sk, slot, att, verts);
            for (k = 0; k < n; k++) near_to("vertex", si, k, gv->items[k].num, verts[k]);
        }
    }
}

static void play(const osteon_skeleton_data* data, const osteon__jv* g) {
    const osteon__jv *j = osteon__jget(g, "script"), *steps = osteon__jget(j, "steps"), *mj = osteon__jget(j, "machine"), *frames = osteon__jget(g, "frames");
    osteon_skeleton* sk = osteon_skeleton_create(data);
    osteon_animation_state* st = osteon_animation_state_create(data);
    osteon_state_machine* machine = NULL; osteon_state_machine_runner* runner = NULL;
    int si, frame = 0, before = failures, i;
    char err[256];
    st->default_mix = osteon__jnum(j, "mix", 0.2f);
    st->on_event = on_event; st->on_complete = on_complete;
    events[0] = entered[0] = 0;
    if (mj) {
        char *text = (char*)malloc(1 << 16), *o = text;
        write_json(mj, &o);
        machine = osteon_state_machine_load_json(text, (size_t)(o - text), err, sizeof err);
        free(text);
        if (!machine) { printf("  ERROR %s: %s\n", osteon__jstr(g, "name", ""), err); failures++; goto done; }
        runner = osteon_state_machine_runner_create(machine);
        runner->on_enter = on_enter;
    }
    for (si = 0; si < steps->n; si++) {
        const osteon__jv* s = &steps->items[si]; const char* op = str(s, 0); int track = (int)num(s, 1);
        if (!strcmp(op, "play")) osteon_animation_state_set_animation(st, track, osteon_skeleton_data_find_animation(data, str(s, 2)), num(s, 3) != 0);
        else if (!strcmp(op, "queue")) osteon_animation_state_add_animation_by_name(st, track, str(s, 2), num(s, 3) != 0, (float)num(s, 4));
        else if (!strcmp(op, "empty")) osteon_animation_state_set_empty(st, track, (float)num(s, 2));
        else if (!strcmp(op, "speed")) st->tracks[track]->time_scale = (float)num(s, 2);
        else if (!strcmp(op, "alpha")) st->tracks[track]->alpha = (float)num(s, 2);
        else if (!strcmp(op, "additive")) osteon_animation_state_set_track_additive(st, track, num(s, 2) != 0);
        else if (!strcmp(op, "mask")) {
            const char* names[16]; int n = 0;
            if (s->n > 2 && s->items[2].type == OSTEON__J_ARR) for (; n < s->items[2].n && n < 16; n++) names[n] = s->items[2].items[n].str;
            osteon_animation_state_set_track_mask(st, track, names, n);
        } else if (!strcmp(op, "blend")) {
            osteon_blend_clip clips[16]; int n = 0;
            for (; n < s->items[2].n && n < 16; n++) { clips[n].animation = s->items[2].items[n].items[0].str; clips[n].at = (float)s->items[2].items[n].items[1].num; }
            osteon_animation_state_set_blend(st, track, clips, n, (float)num(s, 3), s->n > 4 ? num(s, 4) != 0 : 1);
        } else if (!strcmp(op, "blendValue")) osteon_animation_state_set_blend_value(st, st->tracks[track], (float)num(s, 2));
        else if (!strcmp(op, "bool")) osteon_state_machine_runner_set_bool(runner, str(s, 1), num(s, 2) != 0);
        else if (!strcmp(op, "float")) osteon_state_machine_runner_set_number(runner, str(s, 1), (float)num(s, 2));
        else if (!strcmp(op, "trigger")) osteon_state_machine_runner_set_trigger(runner, str(s, 1));
        else if (!strcmp(op, "update")) {
            float dt = (float)num(s, 1);
            for (i = 0; i < (int)num(s, 2); i++) {
                if (runner) osteon_state_machine_runner_update(runner, dt, st); else osteon_animation_state_update(st, dt);
                osteon_skeleton_update(sk, dt);
                osteon_skeleton_set_to_setup_pose(sk);
                osteon_animation_state_apply(st, sk);
                osteon_skeleton_update_world_transform(sk);
            }
        } else if (!strcmp(op, "sample")) {
            const osteon__jv *f = &frames->items[frame], *ev = osteon__jget(f, "events");
            size_t n = 0;
            snprintf(at, sizeof at, "%s frame %d", osteon__jstr(g, "name", ""), frame++);
            same("state", osteon__jstr(f, "state", ""), runner ? runner->current_state : "");
            if (runner) same("last state entered", osteon__jstr(f, "state", ""), entered);
            expected[0] = 0;
            for (i = 0; ev && i < ev->n; i++) n += (size_t)snprintf(expected + n, sizeof expected - n, "%s,", ev->items[i].str);
            same("events", expected, events);
            events[0] = 0;
            check_pose(sk, osteon__jget(f, "pose"));
        } else { printf("  ERROR unknown step %s\n", op); failures++; }
    }
done:
    if (failures > before) printf("FAIL %s\n", osteon__jstr(g, "name", ""));
    osteon_state_machine_runner_free(runner); osteon_state_machine_free(machine);
    osteon_animation_state_free(st); osteon_skeleton_free(sk);
}

int main(int argc, char** argv) {
    char err[256];
    osteon_skeleton_data* data; size_t n; char* text; osteon__jp jp; osteon__jv golden; const osteon__jv* samples; int i;
    if (argc < 3) { printf("usage: test_motion <skeleton.json> <golden.json>\n"); return 2; }
    data = osteon_skeleton_data_load_file(argv[1], err, sizeof err);
    if (!data) { printf("ERROR %s\n", err); return 1; }
    for (i = 0; i < data->warnings_count; i++) printf("warning: %s\n", data->warnings[i]);
    text = osteon_read_file(argv[2], &n);
    if (!text) { printf("ERROR cannot read %s\n", argv[2]); return 1; }
    jp.p = text; jp.end = text + n; jp.err = NULL;
    if (!osteon__jparse(&jp, &golden, 0)) { printf("ERROR golden JSON: %s\n", jp.err); return 1; }
    samples = osteon__jget(&golden, "samples");
    for (i = 0; samples && i < samples->n; i++) play(data, &samples->items[i]);
    if (!completed) { printf("  MISMATCH on_complete was never called\n"); failures++; }
    printf("%d scenarios, %d checks, %d mismatches\n", samples ? samples->n : 0, checks, failures);
    i = failures == 0 && samples && samples->n ? 0 : 1;
    osteon__jfree(&golden); free(text); osteon_skeleton_data_free(data);
    return i;
}
