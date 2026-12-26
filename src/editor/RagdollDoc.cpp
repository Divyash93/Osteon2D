// Ragdoll document operations (Window > Ragdoll): writing it next to an exported skeleton, and keeping a test as an animation.
#include "Document.h"
#include "KeyReduce.h"
#include "Util.h"
#include <algorithm>
#include <cmath>

namespace osteon {

std::string Document::exportRagdoll(const std::string& skeletonPath, float scale) const {
    if (ragdoll.empty()) return {};
    const std::string path = stripExtension(skeletonPath) + ".ragdoll.json";
    RagdollData r = ragdoll;
    if (scale > 0 && scale != 1) scaleRagdoll(r, scale);
    if (!writeTextFile(path, writeRagdoll(r))) return {};
    return path;
}

void Document::beginRagdollTake(RagdollTake& take, const Skeleton& sk, const Ragdoll& rag) const {
    take.clear();
    for (int i = 0; i < rag.bodyCount(); i++) if (rag.bodyLoose(i)) take.parts.push_back(rag.bodyBone(i));
    for (const Bone& b : sk.bones) for (float v : {b.rotation, b.x, b.y, b.scaleX, b.scaleY, b.shearX, b.shearY}) take.start.push_back(v);
}

void Document::addRagdollFrame(RagdollTake& take, const Skeleton& sk, float time) const {
    if (take.parts.empty() || take.start.size() != sk.bones.size() * 7) return;
    if (!take.frames.empty() && time <= take.frames.back().time) return;
    RagdollTake::Frame f;
    f.time = time;
    Skeleton& s = const_cast<Skeleton&>(sk); // only read: the applied pose is worked out on a copy of the bone
    for (size_t i = 0; i < take.parts.size(); i++) {
        Bone b = sk.bones[take.parts[i]];
        b.updateAppliedTransform(s);
        const float last = take.frames.empty() ? take.start[take.parts[i] * 7] : take.frames.back().pose[i * 3];
        f.pose.push_back(last + wrapDeg(b.arotation - last)); // no jump from 180 to -180
        f.pose.push_back(b.ax);
        f.pose.push_back(b.ay);
    }
    take.frames.push_back(std::move(f));
}

int Document::bakeRagdoll(const RagdollTake& take, const std::string& name) {
    if (take.frames.size() < 2 || take.start.size() != data.bones.size() * 7) return -1;
    // Where it lies still, the animation ends.
    size_t last = take.frames.size() - 1;
    auto moved = [&](size_t a, size_t b) {
        for (size_t i = 0; i < take.frames[a].pose.size(); i++)
            if (std::fabs(take.frames[a].pose[i] - take.frames[b].pose[i]) > 0.05f) return true;
        return false;
    };
    while (last > 1 && !moved(last - 1, take.frames.size() - 1)) last--;
    const float fps = std::max(1.0f, data.fps);
    const int frames = std::max(1, (int)std::ceil(take.frames[last].time * fps - 1e-3f));

    checkpoint("Ragdoll to animation");
    Animation baked;
    baked.name = data.uniqueAnimationName(name);
    auto touches = [&](const std::vector<int>& bones) {
        return std::any_of(bones.begin(), bones.end(), [&](int b) { return std::find(take.parts.begin(), take.parts.end(), b) != take.parts.end(); });
    };
    for (int i = 0; i < (int)data.ik.size(); i++) {
        if (!touches(data.ik[i].bones)) continue;
        Timeline tl;
        tl.type = TimelineType::Ik; tl.target = i;
        Key k;
        k.v[0] = 0; k.v[1] = data.ik[i].softness;
        k.flag1 = data.ik[i].bendDirection > 0; k.flag2 = data.ik[i].compress; k.flag3 = data.ik[i].stretch;
        tl.keys.push_back(k);
        baked.timelines.push_back(tl);
    }
    for (int i = 0; i < (int)data.transforms.size(); i++)
        if (touches(data.transforms[i].bones)) { Timeline tl; tl.type = TimelineType::Transform; tl.target = i; tl.keys.push_back(Key()); baked.timelines.push_back(tl); }
    for (int i = 0; i < (int)data.paths.size(); i++)
        if (touches(data.paths[i].bones)) { Timeline tl; tl.type = TimelineType::PathMix; tl.target = i; tl.keys.push_back(Key()); baked.timelines.push_back(tl); }

    // Bones that are not parts stay as they were when it began.
    auto add = [&](TimelineType type, int bone, float a, float b, float rest) {
        if (std::fabs(a - rest) < 1e-4f && std::fabs(b - rest) < 1e-4f) return;
        Timeline tl;
        tl.type = type; tl.target = bone;
        Key k;
        k.v[0] = a; k.v[1] = b;
        tl.keys.push_back(k);
        baked.timelines.push_back(tl);
    };
    for (int b = 0; b < (int)data.bones.size(); b++) {
        const float* s = &take.start[b * 7];
        const BoneData& d = data.bones[b];
        if (!touches({b})) {
            add(TimelineType::Rotate, b, s[0] - d.rotation, 0, 0);
            add(TimelineType::Translate, b, s[1] - d.x, s[2] - d.y, 0);
        }
        add(TimelineType::Scale, b, d.scaleX != 0 ? s[3] / d.scaleX : 1, d.scaleY != 0 ? s[4] / d.scaleY : 1, 1);
        add(TimelineType::Shear, b, s[5] - d.shearX, s[6] - d.shearY, 0);
    }
    for (size_t i = 0; i < take.parts.size(); i++) {
        const int bone = take.parts[i];
        const BoneData& d = data.bones[bone];
        Timeline rot, mov;
        rot.type = TimelineType::Rotate; mov.type = TimelineType::Translate;
        rot.target = mov.target = bone;
        size_t at = 0;
        bool travels = false;
        for (int f = 0; f <= frames; f++) {
            const float t = std::min(f / fps, take.frames[last].time);
            while (at + 1 < last && take.frames[at + 1].time <= t) at++;
            const RagdollTake::Frame &a = take.frames[at], &b = take.frames[at + 1];
            const float k = clampf((t - a.time) / std::max(b.time - a.time, 1e-6f), 0, 1);
            auto value = [&](int v) { return a.pose[i * 3 + v] + (b.pose[i * 3 + v] - a.pose[i * 3 + v]) * k; };
            Key r, m;
            r.time = m.time = f / fps;
            r.v[0] = value(0) - d.rotation;
            m.v[0] = value(1) - d.x; m.v[1] = value(2) - d.y;
            travels = travels || std::fabs(m.v[0]) > 0.02f || std::fabs(m.v[1]) > 0.02f;
            rot.keys.push_back(r); mov.keys.push_back(m);
        }
        baked.timelines.push_back(rot);
        if (travels) baked.timelines.push_back(mov);
    }
    KeyReduceOptions o;
    o.loop = false;
    o.duration = frames / fps;
    reduceKeys(baked, o);
    data.animations.push_back(std::move(baked));
    animation = (int)data.animations.size() - 1;
    time = 0;
    updatePose();
    return animation;
}

} // namespace osteon
