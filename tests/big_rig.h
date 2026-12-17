// A rig far bigger than usual characters, for stress tests: 500 bones in 50 chains, 200 weighted meshes of 100
// vertices, 25 IK constraints and 50 animations.
#pragma once
#include "Model.h"
#include <string>

namespace stress {
using namespace osteon;

inline SkeletonData bigRig() {
    SkeletonData d;
    BoneData root; root.name = "root"; d.bones.push_back(root);
    // 50 chains of 10 bones.
    for (int c = 0; c < 50; c++)
        for (int k = 0; k < 10; k++) {
            BoneData b;
            b.name = "c" + std::to_string(c) + "_" + std::to_string(k);
            b.parent = k == 0 ? 0 : (int)d.bones.size() - 1;
            b.x = k == 0 ? (float)(c * 10) : 15.0f;
            b.rotation = k == 0 ? (float)(c * 7) : 3.0f;
            b.length = 15;
            d.bones.push_back(b);
        }
    d.defaultSkin();
    // 200 meshes of 100 vertices, each weighted to two bones of a chain.
    for (int m = 0; m < 200; m++) {
        SlotData s; s.name = "s" + std::to_string(m); s.bone = 1 + (m % 50) * 10; s.attachment = "mesh";
        d.slots.push_back(s);
        Attachment a; a.type = AttachmentType::Mesh; a.name = "mesh"; a.width = 100; a.height = 100;
        const int side = 10, verts = side * side;
        for (int y = 0; y < side; y++)
            for (int x = 0; x < side; x++) {
                a.uvs.push_back(x / 9.0f); a.uvs.push_back(y / 9.0f);
                const int b0 = 1 + (m % 50) * 10 + (x % 9), b1 = b0 + 1;
                const float w = x / 9.0f;
                a.bones.push_back(2);
                a.bones.push_back(b0); a.vertices.insert(a.vertices.end(), {(float)x * 3, (float)y * 3, 1 - w});
                a.bones.push_back(b1); a.vertices.insert(a.vertices.end(), {(float)x * 3 - 15, (float)y * 3, w});
            }
        for (int y = 0; y + 1 < side; y++)
            for (int x = 0; x + 1 < side; x++) {
                const int i = y * side + x;
                a.triangles.insert(a.triangles.end(), {i, i + 1, i + side, i + 1, i + side + 1, i + side});
            }
        a.worldVerticesLength = verts * 2;
        a.hullLength = 36;
        d.defaultSkin().set((int)d.slots.size() - 1, a);
    }
    // IK on 25 chain ends.
    for (int c = 0; c < 25; c++) {
        IkConstraintData ik; ik.name = "ik" + std::to_string(c); ik.order = c;
        const int first = 1 + c * 10;
        ik.bones = {first + 7, first + 8}; ik.target = 1 + (c + 25) * 10; // the first bone of another chain
        d.ik.push_back(ik);
    }
    // 50 animations, each rotating 100 bones with 10 keys and translating 20.
    for (int an = 0; an < 50; an++) {
        Animation a; a.name = "anim" + std::to_string(an);
        for (int b = 0; b < 100; b++) {
            Timeline t; t.type = TimelineType::Rotate; t.target = 1 + (b * 5 + an) % 500;
            for (int k = 0; k < 10; k++) { Key key; key.time = k * 0.1f; key.v[0] = (float)((k * 13 + b) % 40 - 20); t.keys.push_back(key); }
            a.timelines.push_back(t);
        }
        for (int b = 0; b < 20; b++) {
            Timeline t; t.type = TimelineType::Translate; t.target = 1 + b * 10;
            for (int k = 0; k < 5; k++) { Key key; key.time = k * 0.25f; key.v[0] = (float)k; key.v[1] = (float)-k; t.keys.push_back(key); }
            a.timelines.push_back(t);
        }
        d.animations.push_back(a);
    }
    return d;
}

} // namespace stress
