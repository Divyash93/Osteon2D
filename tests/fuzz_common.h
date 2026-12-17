// Shared by the fuzz tests and the long-running fuzzer (tools/fuzz.cpp): a rig that uses every feature, byte-level
// mutations, and "exercise", which poses whatever loaded through every animation.
#pragma once
#include "Animation.h"
#include "Skeleton.h"
#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace fuzz {
using namespace osteon;

inline SkeletonData richRig() {
    SkeletonData d;
    BoneData root; root.name = "root"; d.bones.push_back(root);
    for (int i = 1; i <= 4; i++) { BoneData b; b.name = "b" + std::to_string(i); b.parent = i - 1; b.x = 20; b.length = 20; d.bones.push_back(b); }
    d.defaultSkin();
    for (int i = 0; i < 3; i++) { SlotData s; s.name = "s" + std::to_string(i); s.bone = 1 + i; s.attachment = "a"; d.slots.push_back(s); }
    Attachment reg; reg.type = AttachmentType::Region; reg.name = "a"; reg.width = 30; reg.height = 30;
    d.defaultSkin().set(0, reg);
    Attachment mesh; mesh.type = AttachmentType::Mesh; mesh.name = "a"; mesh.width = 40; mesh.height = 40;
    mesh.uvs = {0, 0, 1, 0, 1, 1, 0, 1}; mesh.triangles = {0, 1, 2, 0, 2, 3}; mesh.hullLength = 4;
    mesh.worldVerticesLength = 8;
    mesh.bones = {2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2};
    // two influences per vertex: (bone, x, y, weight)
    mesh.bones = {};
    for (int v = 0; v < 4; v++) {
        mesh.bones.push_back(2); mesh.bones.push_back(1); mesh.bones.push_back(2);
        for (int k = 0; k < 2; k++) { mesh.vertices.push_back((float)(v * 5)); mesh.vertices.push_back((float)(k * 3)); mesh.vertices.push_back(0.5f); }
    }
    d.defaultSkin().set(1, mesh);
    Attachment path; path.type = AttachmentType::Path; path.name = "a"; path.vertices = {0, 0, 10, 0, 20, 0, 30, 0, 40, 0, 50, 0}; path.worldVerticesLength = 12; path.lengths = {50};
    d.defaultSkin().set(2, path);
    IkConstraintData ik; ik.name = "ik"; ik.bones = {2, 3}; ik.target = 4; d.ik.push_back(ik);
    TransformConstraintData tc; tc.name = "tc"; tc.order = 1; tc.bones = {1}; tc.target = 4; d.transforms.push_back(tc);
    PathConstraintData pc; pc.name = "pc"; pc.order = 2; pc.bones = {3}; pc.target = 2; d.paths.push_back(pc);
    PhysicsConstraintData ph; ph.name = "ph"; ph.order = 3; ph.bone = 4; ph.rotate = 1; d.physics.push_back(ph);
    Animation an; an.name = "idle";
    auto key = [](float t, float v0, float v1 = 0) { Key k; k.time = t; k.v[0] = v0; k.v[1] = v1; return k; };
    Timeline rot; rot.type = TimelineType::Rotate; rot.target = 2; rot.keys = {key(0, 0), key(1, 40), key(2, 0)};
    Timeline tr; tr.type = TimelineType::Translate; tr.target = 1; tr.keys = {key(0, 0, 0), key(1, 5, 5)};
    tr.keys[0].curve = CurveType::Bezier; tr.keys[0].bezier = {0.3f, 0.f, 0.6f, 5.f, 0.3f, 0.f, 0.6f, 5.f};
    an.timelines = {rot, tr};
    Animation drive; drive.name = "drive";
    Timeline r2; r2.type = TimelineType::Rotate; r2.target = 3; r2.keys = {key(0, 0), key(1, 90)};
    drive.timelines = {r2};
    d.animations = {an, drive};
    SliderConstraintData sl; sl.name = "sl"; sl.order = 4; sl.animation = "drive"; sl.time = 10; d.sliders.push_back(sl);
    return d;
}

inline void exercise(SkeletonData& d) {
    Skeleton sk(d);
    sk.updateWorldTransform(Physics::None);
    std::vector<float> out;
    for (auto& slot : sk.slots)
        if (const Attachment* a = sk.attachmentFor(slot)) sk.worldVertices(slot, *a, out);
    float x0, y0, x1, y1;
    sk.bounds(x0, y0, x1, y1);
    for (auto& an : d.animations) {
        for (float t : {0.0f, 0.3f, 1.0f, 2.5f}) {
            sk.setToSetupPose();
            applyAnimation(an, sk, t, t, false, nullptr, 1, MixBlend::Setup);
            sk.updateWorldTransform(Physics::Update);
        }
    }
    AnimationState st;
    st.data = &d;
    if (!d.animations.empty()) {
        st.setAnimation(0, 0, true);
        for (int i = 0; i < 5; i++) { st.update(0.2f); sk.setToSetupPose(); st.apply(sk); sk.updateWorldTransform(Physics::Update); }
    }
}

/** One to four random edits: flip bits, overwrite bytes with interesting values, cut, duplicate or delete a run, or
 *  insert garbage. Never empty unless the input was. */
inline void mutateBytes(std::vector<uint8_t>& b, std::mt19937& rng) {
    if (b.empty()) return;
    const int edits = 1 + (int)(rng() % 4);
    static const uint8_t special[] = {0, 1, 0x7f, 0x80, 0xff, 0xfe, 0x10, 0x40};
    for (int e = 0; e < edits && !b.empty(); e++) {
        const size_t i = rng() % b.size();
        switch (rng() % 7) {
        case 0: b[i] ^= (uint8_t)(1u << (rng() % 8)); break;
        case 1: b[i] = special[rng() % sizeof special]; break;
        case 2: { // a 32-bit big or small number, as lengths and counts often are
            const uint32_t v = (rng() % 2) ? 0xffffffffu : (uint32_t)(rng() % 70000);
            for (int k = 0; k < 4 && i + k < b.size(); k++) b[i + k] = (uint8_t)(v >> (8 * (3 - k)));
            break;
        }
        case 3: b.resize(i + 1); break;
        case 4: { size_t n = std::min<size_t>(1 + rng() % 64, b.size() - i); b.insert(b.begin() + i, b.begin() + i, b.begin() + i + n); break; }
        case 5: { size_t n = std::min<size_t>(1 + rng() % 64, b.size() - i); if (n < b.size()) b.erase(b.begin() + i, b.begin() + i + n); break; }
        default: for (int k = 0, n = 1 + (int)(rng() % 16); k < n; k++) b.insert(b.begin() + i, (uint8_t)rng()); break;
        }
    }
}

inline void mutateText(std::string& s, std::mt19937& rng) {
    std::vector<uint8_t> b(s.begin(), s.end());
    if (rng() % 2) {
        mutateBytes(b, rng);
    } else if (!b.empty()) { // swap a number for an extreme one
        static const char* nums[] = {"-1", "0", "99999999", "-2147483648", "nan", "1e39", "", ","};
        size_t i = rng() % b.size();
        while (i < b.size() && !(b[i] >= '0' && b[i] <= '9')) i++;
        size_t j = i;
        while (j < b.size() && b[j] >= '0' && b[j] <= '9') j++;
        std::string n = nums[rng() % 8];
        b.erase(b.begin() + i, b.begin() + j);
        b.insert(b.begin() + std::min(i, b.size()), n.begin(), n.end());
    }
    s.assign(b.begin(), b.end());
}

} // namespace fuzz
