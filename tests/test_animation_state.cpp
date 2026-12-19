// AnimationState: crossfades (bones only one clip moves, cut short, speeds, turning the short way), fading a track out,
// additive tracks, bone masks and 1D blends.
#include "Test.h"
#include "Animation.h"
#include <cmath>

using namespace osteon;

namespace {

Timeline rotate(int bone, float v0, float v1, float duration = 1) {
    Timeline t;
    t.type = TimelineType::Rotate;
    t.target = bone;
    Key a, b;
    a.v[0] = v0;
    b.time = duration;
    b.v[0] = v1;
    t.keys = {a, b};
    return t;
}

Animation clip(const char* name, std::vector<Timeline> timelines) {
    Animation a;
    a.name = name;
    a.timelines = std::move(timelines);
    return a;
}

/** root > body > arm > hand, and a slot on the hand. */
SkeletonData rig() {
    SkeletonData d;
    const char* names[] = {"root", "body", "arm", "hand"};
    for (int i = 0; i < 4; i++) {
        BoneData b;
        b.name = names[i];
        b.parent = i - 1;
        d.bones.push_back(b);
    }
    SlotData s;
    s.name = "hand";
    s.bone = 3;
    d.slots.push_back(s);
    d.defaultSkin();
    return d;
}

struct Player {
    SkeletonData d;
    Skeleton sk;
    AnimationState st;
    explicit Player(SkeletonData data) : d(std::move(data)), sk(d), st(&d) {}
    void step(float dt) { st.update(dt); show(); }
    void show() { sk.setToSetupPose(); st.apply(sk); }
    float rotation(int bone) const { return sk.bones[bone].rotation; }
};

} // namespace

TEST(crossfade_brings_back_bones_only_the_old_clip_moves) {
    SkeletonData d = rig();
    d.bones[1].rotation = 5;
    d.animations = {clip("a", {rotate(1, 60, 60)}), clip("b", {rotate(2, 10, 10)})};
    Player p(d);
    p.st.defaultMix = 0.2f;
    p.st.setAnimation(0, 0, true);
    p.step(0.1f);
    CHECK_NEAR(p.rotation(1), 65, 1e-3);
    p.st.setAnimation(0, 1, true);
    p.step(0.1f);
    CHECK_NEAR(p.rotation(1), 35, 1e-2); // halfway back to the setup pose
    CHECK_NEAR(p.rotation(2), 5, 1e-2);
    p.step(0.099f);
    CHECK(std::fabs(p.rotation(1) - 5) < 1); // nearly there, so nothing jumps when it ends
    p.step(0.1f);
    CHECK_NEAR(p.rotation(1), 5, 1e-3);
    CHECK(p.st.tracks[0]->from == nullptr);
}

TEST(crossfade_cut_short_goes_on_from_the_pose_it_reached) {
    SkeletonData d = rig();
    d.animations = {clip("a", {rotate(1, 0, 0)}), clip("b", {rotate(1, 90, 90)}), clip("c", {rotate(1, 20, 20)})};
    Player p(d);
    p.st.defaultMix = 0.3f;
    p.st.setAnimation(0, 0, true);
    p.step(0.1f);
    float last = p.rotation(1);
    float biggest = 0;
    for (int i = 0; i < 60; i++) {
        if (i == 0 || i == 12) p.st.setAnimation(0, 1, true);
        if (i == 6 || i == 18) p.st.setAnimation(0, 2, true);
        p.step(1 / 60.0f);
        biggest = std::max(biggest, std::fabs(p.rotation(1) - last));
        last = p.rotation(1);
    }
    CHECK(biggest < 90 / 18.0f + 0.01f); // never faster than one whole crossfade
    CHECK_NEAR(p.rotation(1), 20, 1e-3);
    // Asking again and again without playing on does not pile clips up.
    for (int i = 0; i < 100; i++) p.st.setAnimation(0, i % 2, true);
    int chain = 0;
    for (auto* e = p.st.tracks[0].get(); e; e = e->from.get()) chain++;
    CHECK(chain <= 2);
}

TEST(crossfade_time_does_not_depend_on_clip_speed) {
    SkeletonData d = rig();
    d.animations = {clip("a", {rotate(1, 0, 100)}), clip("b", {rotate(1, 50, 50)})};
    for (float speed : {0.0f, 0.5f, 1.0f, 2.0f}) {
        Player p(d);
        p.st.defaultMix = 0.2f;
        auto a = p.st.setAnimation(0, 0, true);
        a->timeScale = 2;
        p.step(0.1f);
        CHECK_NEAR(a->trackTime, 0.2, 1e-5);
        p.st.setAnimation(0, 1, true)->timeScale = speed;
        p.step(0.1f);
        CHECK(p.st.tracks[0]->from != nullptr);
        CHECK_NEAR(a->trackTime, 0.4, 1e-5); // the old clip keeps its own speed
        CHECK_NEAR(p.rotation(1), 45, 1e-2);
        p.step(0.101f);
        CHECK(p.st.tracks[0]->from == nullptr);
    }
}

TEST(crossfade_turns_the_short_way_without_flipping) {
    SkeletonData d = rig();
    d.animations = {clip("a", {rotate(1, 170, 170)}), clip("b", {rotate(1, -170, -170)}), clip("c", {rotate(1, -80, 80)})};
    Player p(d);
    p.st.defaultMix = 0.4f;
    p.st.setAnimation(0, 0, true);
    p.step(0.01f);
    p.st.setAnimation(0, 1, true);
    p.step(0.2f);
    CHECK_NEAR(std::fabs(wrapDeg(p.rotation(1))), 180, 1e-2);
    // The target moves through the point where the other way becomes shorter: the turn chosen at the start is kept.
    Player q(d);
    q.st.defaultMix = 1;
    q.st.setAnimation(0, 0, true);
    q.step(0.01f);
    q.st.setAnimation(0, 2, false);
    q.step(0.001f);
    float last = q.rotation(1);
    for (int i = 0; i < 110; i++) {
        q.step(0.01f);
        CHECK(std::fabs(wrapDeg(q.rotation(1) - last)) < 8);
        last = q.rotation(1);
    }
    CHECK_NEAR(wrapDeg(q.rotation(1)), 80, 1e-2);
}

TEST(track_fades_out_and_layers_stay_on_top) {
    SkeletonData d = rig();
    d.animations = {clip("walk", {rotate(1, 10, 10), rotate(2, 20, 20)}), clip("wave", {rotate(2, 80, 80)})};
    Player p(d);
    p.st.setAnimation(0, 0, true);
    p.st.setAnimation(1, 1, true);
    p.step(0.1f);
    CHECK_NEAR(p.rotation(1), 10, 1e-3);
    CHECK_NEAR(p.rotation(2), 80, 1e-3);
    p.st.setEmpty(1, 0.2f);
    p.step(0.1f);
    CHECK_NEAR(p.rotation(2), 50, 1e-2); // back toward walk's arm, not the setup pose
    p.step(0.2f);
    CHECK_NEAR(p.rotation(2), 20, 1e-3);
    p.st.setEmpty(0, 0);
    p.step(0);
    CHECK_NEAR(p.rotation(1), 0, 1e-3);
}

TEST(additive_track_adds_to_the_tracks_below) {
    SkeletonData d = rig();
    d.animations = {clip("walk", {rotate(2, 20, 20)}), clip("breathe", {rotate(2, 5, 5)}), clip("shake", {rotate(1, 8, 8)})};
    Player p(d);
    p.st.defaultMix = 0.2f;
    p.st.setTrackAdditive(1, true);
    p.st.setAnimation(0, 0, true);
    p.st.setAnimation(1, 1, true);
    p.step(0.1f);
    CHECK_NEAR(p.rotation(2), 25, 1e-3);
    p.st.setAnimation(1, 2, true); // crossfades on additive tracks mix what is added
    p.step(0.1f);
    CHECK_NEAR(p.rotation(2), 22.5, 1e-2);
    CHECK_NEAR(p.rotation(1), 4, 1e-2);
    p.st.setTrackAdditive(1, false);
    p.step(0.2f);
    CHECK_NEAR(p.rotation(1), 8, 1e-3);
}

TEST(track_mask_limits_bones_and_their_slots) {
    SkeletonData d = rig();
    Timeline color;
    color.type = TimelineType::Alpha;
    color.target = 0;
    Key k; k.v[0] = 0.5f;
    color.keys = {k};
    d.animations = {clip("walk", {rotate(1, 10, 10), rotate(2, 20, 20)}), clip("shoot", {rotate(1, 70, 70), rotate(2, 80, 80), rotate(3, 30, 30), color})};
    const std::vector<char> arm = boneMask(d, {"arm"});
    CHECK((arm == std::vector<char>{0, 0, 1, 1}));
    CHECK((boneMask(d, {"arm"}, false) == std::vector<char>{0, 0, 1, 0}));
    Player p(d);
    p.st.setAnimation(0, 0, true);
    p.st.setTrackMask(1, arm);
    p.st.setAnimation(1, 1, true);
    p.step(0.1f);
    CHECK_NEAR(p.rotation(1), 10, 1e-3);
    CHECK_NEAR(p.rotation(2), 80, 1e-3);
    CHECK_NEAR(p.rotation(3), 30, 1e-3);
    CHECK_NEAR(p.sk.slots[0].color.a, 0.5, 1e-5);
    p.st.setTrackMask(1, boneMask(d, {"body"}, false));
    p.step(0.1f);
    CHECK_NEAR(p.rotation(1), 70, 1e-3);
    CHECK_NEAR(p.rotation(2), 20, 1e-3);
    CHECK_NEAR(p.sk.slots[0].color.a, 1, 1e-5);
}

TEST(crossfade_mixes_deforms_and_colours_and_switches_attachments) {
    SkeletonData d = rig();
    Attachment mesh;
    mesh.type = AttachmentType::Mesh;
    mesh.name = "m";
    mesh.vertices = {0, 0, 10, 0, 0, 10};
    mesh.uvs = {0, 0, 1, 0, 0, 1};
    mesh.triangles = {0, 1, 2};
    mesh.worldVerticesLength = 6;
    d.defaultSkin().set(0, mesh);
    d.slots[0].attachment = "m";
    Timeline def;
    def.type = TimelineType::Deform;
    def.target = 0;
    def.skin = "default";
    def.attachment = "m";
    Key k; k.deform = {4, 0, 0, 0, 0, 0};
    def.keys = {k};
    Timeline alpha;
    alpha.type = TimelineType::Alpha;
    alpha.target = 0;
    Key a; a.v[0] = 0;
    alpha.keys = {a};
    d.animations = {clip("a", {def, alpha}), clip("b", {rotate(1, 0, 0)})};
    Player p(d);
    p.st.defaultMix = 0.2f;
    p.st.setAnimation(0, 0, true);
    p.step(0.01f);
    CHECK_NEAR(p.sk.slots[0].deform[0], 4, 1e-4);
    p.st.setAnimation(0, 1, true);
    p.step(0.05f);
    CHECK_NEAR(p.sk.slots[0].deform[0], 3, 1e-3);
    CHECK_NEAR(p.sk.slots[0].color.a, 0.25, 1e-3);
    p.step(0.2f);
    CHECK(p.sk.slots[0].deform.empty() || p.sk.slots[0].deform[0] == 0);
    CHECK_NEAR(p.sk.slots[0].color.a, 1, 1e-5);
}
