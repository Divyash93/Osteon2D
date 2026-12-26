#include "Animation.h"

namespace osteon {

int keyBefore(const Timeline& tl, float time) {
    int i = -1;
    for (size_t k = 0; k < tl.keys.size(); k++) {
        if (tl.keys[k].time <= time) i = (int)k;
        else break;
    }
    return i;
}

float timelineValue(const Timeline& tl, int vi, float time) {
    if (tl.keys.empty()) return 0;
    int i = keyBefore(tl, time);
    if (i < 0) return tl.keys[0].v[vi];
    const Key& k0 = tl.keys[i];
    if (i + 1 >= (int)tl.keys.size()) return k0.v[vi];
    const Key& k1 = tl.keys[i + 1];
    switch (k0.curve) {
    case CurveType::Stepped: return k0.v[vi];
    case CurveType::Bezier:
        if ((int)k0.bezier.size() >= vi * 4 + 4) {
            const float* c = &k0.bezier[vi * 4];
            return bezierValue(time, k0.time, k0.v[vi], c[0], c[1], c[2], c[3], k1.time, k1.v[vi]);
        }
        [[fallthrough]];
    default: {
        float span = k1.time - k0.time;
        float t = span > 0 ? (time - k0.time) / span : 0;
        return k0.v[vi] + (k1.v[vi] - k0.v[vi]) * t;
    }
    }
}

// Curve percent between two keys, for interpolating non-scalar data (deform vertices).
static float curvePercent(const Timeline& tl, int i, float time) {
    const Key& k0 = tl.keys[i];
    const Key& k1 = tl.keys[i + 1];
    if (k0.curve == CurveType::Stepped) return 0;
    float span = k1.time - k0.time;
    if (span <= 0) return 0;
    if (k0.curve == CurveType::Bezier && k0.bezier.size() >= 4) // deform curves store y as 0..1 percent
        return bezierValue(time, k0.time, 0, k0.bezier[0], k0.bezier[1], k0.bezier[2], k0.bezier[3], k1.time, 1);
    return (time - k0.time) / span;
}

static void applyRotate(const Timeline& tl, Skeleton& sk, float time, float alpha, MixBlend blend) {
    Bone& bone = sk.bones[tl.target];
    if (!bone.active) return;
    const BoneData& bd = sk.data->bones[tl.target];
    if (time < tl.keys[0].time) {
        if (blend == MixBlend::Setup) bone.rotation = bd.rotation;
        else if (blend == MixBlend::First) bone.rotation += (bd.rotation - bone.rotation) * alpha;
        return;
    }
    float r = timelineValue(tl, 0, time);
    switch (blend) {
    case MixBlend::Setup: bone.rotation = bd.rotation + r * alpha; break;
    case MixBlend::First:
    case MixBlend::Replace: r += bd.rotation - bone.rotation; bone.rotation += r * alpha; break;
    case MixBlend::Add: bone.rotation += r * alpha; break;
    }
}

// Translate and shear are additive offsets from the setup pose.
static void applyOffset(float& value, float setup, float v, float alpha, MixBlend blend, bool before) {
    if (before) {
        if (blend == MixBlend::Setup) value = setup;
        else if (blend == MixBlend::First) value += (setup - value) * alpha;
        return;
    }
    switch (blend) {
    case MixBlend::Setup: value = setup + v * alpha; break;
    case MixBlend::First:
    case MixBlend::Replace: value += (setup + v - value) * alpha; break;
    case MixBlend::Add: value += v * alpha; break;
    }
}

// Scale is multiplicative relative to the setup pose.
static void applyScale(float& value, float setup, float v, float alpha, MixBlend blend, bool before) {
    if (before) {
        if (blend == MixBlend::Setup) value = setup;
        else if (blend == MixBlend::First) value += (setup - value) * alpha;
        return;
    }
    float x = v * setup;
    if (alpha == 1) {
        if (blend == MixBlend::Add) value += x - setup;
        else value = x;
        return;
    }
    switch (blend) {
    case MixBlend::Setup: value = setup + (x - setup) * alpha; break;
    case MixBlend::First:
    case MixBlend::Replace: value += (x - value) * alpha; break;
    case MixBlend::Add: value += (x - setup) * alpha; break;
    }
}

static void applyBoneTimeline(const Timeline& tl, Skeleton& sk, float time, float alpha, MixBlend blend) {
    Bone& b = sk.bones[tl.target];
    if (!b.active) return;
    const BoneData& d = sk.data->bones[tl.target];
    bool before = time < tl.keys[0].time;
    auto v = [&](int i) { return timelineValue(tl, i, time); };
    switch (tl.type) {
    case TimelineType::Rotate: applyRotate(tl, sk, time, alpha, blend); break;
    case TimelineType::Translate:
        applyOffset(b.x, d.x, before ? 0 : v(0), alpha, blend, before);
        applyOffset(b.y, d.y, before ? 0 : v(1), alpha, blend, before);
        break;
    case TimelineType::TranslateX: applyOffset(b.x, d.x, before ? 0 : v(0), alpha, blend, before); break;
    case TimelineType::TranslateY: applyOffset(b.y, d.y, before ? 0 : v(0), alpha, blend, before); break;
    case TimelineType::Scale:
        applyScale(b.scaleX, d.scaleX, before ? 1 : v(0), alpha, blend, before);
        applyScale(b.scaleY, d.scaleY, before ? 1 : v(1), alpha, blend, before);
        break;
    case TimelineType::ScaleX: applyScale(b.scaleX, d.scaleX, before ? 1 : v(0), alpha, blend, before); break;
    case TimelineType::ScaleY: applyScale(b.scaleY, d.scaleY, before ? 1 : v(0), alpha, blend, before); break;
    case TimelineType::Shear:
        applyOffset(b.shearX, d.shearX, before ? 0 : v(0), alpha, blend, before);
        applyOffset(b.shearY, d.shearY, before ? 0 : v(1), alpha, blend, before);
        break;
    case TimelineType::ShearX: applyOffset(b.shearX, d.shearX, before ? 0 : v(0), alpha, blend, before); break;
    case TimelineType::ShearY: applyOffset(b.shearY, d.shearY, before ? 0 : v(0), alpha, blend, before); break;
    case TimelineType::Inherit: {
        if (before) { if (blend == MixBlend::Setup || blend == MixBlend::First) b.inherit = d.inherit; break; }
        int i = keyBefore(tl, time);
        b.inherit = (Inherit)tl.keys[i].intValue;
        break;
    }
    default: break;
    }
}

static void mixColor(Color& c, const Color& setup, const Color& v, float alpha, MixBlend blend, bool rgbOnly) {
    if (alpha == 1) {
        c.r = v.r; c.g = v.g; c.b = v.b;
        if (!rgbOnly) c.a = v.a;
        return;
    }
    if (blend == MixBlend::Setup) {
        c.r = setup.r; c.g = setup.g; c.b = setup.b;
        if (!rgbOnly) c.a = setup.a;
    }
    c.r += (v.r - c.r) * alpha; c.g += (v.g - c.g) * alpha; c.b += (v.b - c.b) * alpha;
    if (!rgbOnly) c.a += (v.a - c.a) * alpha;
}

static void applySlotTimeline(const Timeline& tl, Skeleton& sk, float time, float alpha, MixBlend blend) {
    Slot& s = sk.slots[tl.target];
    if (!sk.bones[s.bone].active) return;
    const SlotData& sd = sk.data->slots[tl.target];
    bool before = time < tl.keys[0].time;
    auto v = [&](int i) { return timelineValue(tl, i, time); };
    switch (tl.type) {
    case TimelineType::Attachment: {
        if (before) {
            if (blend == MixBlend::Setup || blend == MixBlend::First) s.attachment = sd.attachment;
            break;
        }
        const std::string& name = tl.keys[keyBefore(tl, time)].str;
        if (s.attachment != name) { s.attachment = name; s.deform.clear(); s.deformFor.clear(); }
        break;
    }
    case TimelineType::RGBA:
    case TimelineType::RGB:
    case TimelineType::Alpha:
    case TimelineType::RGBA2:
    case TimelineType::RGB2: {
        if (before) {
            if (blend == MixBlend::Setup) { s.color = sd.color; s.dark = sd.dark; }
            else if (blend == MixBlend::First) {
                mixColor(s.color, sd.color, sd.color, alpha, blend, false);
                mixColor(s.dark, sd.dark, sd.dark, alpha, blend, true);
            }
            break;
        }
        if (tl.type == TimelineType::Alpha) {
            float a = v(0);
            if (alpha == 1) s.color.a = a;
            else {
                if (blend == MixBlend::Setup) s.color.a = sd.color.a;
                s.color.a += (a - s.color.a) * alpha;
            }
            break;
        }
        bool hasAlpha = tl.type == TimelineType::RGBA || tl.type == TimelineType::RGBA2;
        Color light(v(0), v(1), v(2), hasAlpha ? v(3) : s.color.a);
        mixColor(s.color, sd.color, light, alpha, blend, !hasAlpha);
        if (tl.type == TimelineType::RGBA2 || tl.type == TimelineType::RGB2) {
            int o = hasAlpha ? 4 : 3;
            mixColor(s.dark, sd.dark, Color(v(o), v(o + 1), v(o + 2), 1), alpha, blend, true);
        }
        break;
    }
    default: break;
    }
}

static void applyDeform(const Timeline& tl, Skeleton& sk, float time, float alpha, MixBlend blend) {
    Slot& s = sk.slots[tl.target];
    if (!sk.bones[s.bone].active) return;
    // A deform timeline applies to its attachment, or to linked meshes that inherit timelines.
    const Attachment* cur = sk.attachmentFor(s);
    if (!cur) return;
    bool match = cur->name == tl.attachment;
    if (!match && cur->type == AttachmentType::LinkedMesh && cur->inheritTimelines) match = cur->parentMesh == tl.attachment;
    if (!match) return;
    const Attachment* geom = cur;
    if (cur->type == AttachmentType::LinkedMesh) {
        int ps = cur->parentSkin.empty() ? 0 : sk.data->findSkin(cur->parentSkin);
        geom = sk.data->findAttachment(ps, s.index, cur->parentMesh);
        if (!geom) return;
    }
    size_t n = (size_t)geom->deformLength();
    if (s.deformFor != cur->name) { s.deform.clear(); s.deformFor = cur->name; }
    if (s.deform.size() != n) s.deform.assign(n, 0.0f);
    std::vector<float> target(n, 0.0f);
    if (time >= tl.keys[0].time) {
        int i = keyBefore(tl, time);
        auto keyVerts = [&](const Key& k, size_t j) { return j < k.deform.size() ? k.deform[j] : 0.0f; };
        if (i + 1 >= (int)tl.keys.size()) {
            for (size_t j = 0; j < n; j++) target[j] = keyVerts(tl.keys[i], j);
        } else {
            float p = curvePercent(tl, i, time);
            for (size_t j = 0; j < n; j++) {
                float a = keyVerts(tl.keys[i], j), b = keyVerts(tl.keys[i + 1], j);
                target[j] = a + (b - a) * p;
            }
        }
    } else if (blend != MixBlend::Setup && blend != MixBlend::First) {
        return;
    }
    for (size_t j = 0; j < n; j++) {
        switch (blend) {
        case MixBlend::Setup: s.deform[j] = target[j] * alpha; break;
        case MixBlend::Add: s.deform[j] += target[j] * alpha; break;
        default: s.deform[j] += (target[j] - s.deform[j]) * alpha; break;
        }
    }
}

// Sequence keys pick the frame of a frame-by-frame attachment: v[0] = delay per frame,
// intValue = start index, str = mode (hold, once, loop, pingpong and their *Reverse forms).
static void applySequence(const Timeline& tl, Skeleton& sk, float time, MixBlend blend) {
    Slot& s = sk.slots[tl.target];
    if (!sk.bones[s.bone].active) return;
    const Attachment* att = sk.attachmentFor(s);
    if (!att || att->name != tl.attachment || att->seqCount <= 0) return;
    if (time < tl.keys[0].time) {
        if (blend == MixBlend::Setup || blend == MixBlend::First) s.sequenceIndex = -1;
        return;
    }
    const Key& k = tl.keys[keyBefore(tl, time)];
    int count = att->seqCount, index = k.intValue;
    const std::string& mode = k.str;
    if (mode != "hold" && !mode.empty() && k.v[0] > 0) {
        index += (int)((time - k.time) / k.v[0] + 0.0001f);
        int n = count * 2 - 2;
        if (mode == "once") index = std::min(count - 1, index);
        else if (mode == "loop") index %= count;
        else if (mode == "pingpong") { index = n == 0 ? 0 : index % n; if (index >= count) index = n - index; }
        else if (mode == "onceReverse") index = std::max(count - 1 - index, 0);
        else if (mode == "loopReverse") index = count - 1 - (index % count);
        else if (mode == "pingpongReverse") { index = n == 0 ? 0 : (index + count - 1) % n; if (index >= count) index = n - index; }
    }
    s.sequenceIndex = std::max(0, std::min(count - 1, index));
}

static void applyDrawOrder(const Timeline& tl, Skeleton& sk, float time, MixBlend blend) {
    auto setup = [&] { for (size_t i = 0; i < sk.drawOrder.size(); i++) sk.drawOrder[i] = (int)i; };
    if (time < tl.keys[0].time) {
        if (blend == MixBlend::Setup || blend == MixBlend::First) setup();
        return;
    }
    const Key& k = tl.keys[keyBefore(tl, time)];
    if (k.drawOrder.size() != sk.drawOrder.size()) setup();
    else sk.drawOrder = k.drawOrder;
}

static void fireEvents(const Timeline& tl, const SkeletonData& data, float lastTime, float time, std::vector<FiredEvent>* out) {
    if (!out) return;
    for (const Key& k : tl.keys) {
        if (k.time > lastTime && k.time <= time) {
            FiredEvent e;
            e.event = data.findEvent(k.str);
            e.time = k.time;
            e.intValue = k.intValue;
            e.floatValue = k.v[0];
            e.volume = k.volume;
            e.balance = k.balance;
            if (e.event >= 0) {
                const EventData& ed = data.events[e.event];
                // Keys only store overrides; fall back to event defaults like Spine does.
                if (!k.flag1) e.intValue = ed.intValue;
                if (!k.flag2) e.floatValue = ed.floatValue;
                e.stringValue = k.flag3 ? k.str2 : ed.stringValue;
            }
            out->push_back(e);
        }
    }
}

std::vector<FiredEvent> eventsBetween(const SkeletonData& data, const Animation& anim, float lastTime, float time, bool loop) {
    std::vector<FiredEvent> out;
    float duration = anim.duration();
    for (const Timeline& tl : anim.timelines) {
        if (tl.type != TimelineType::Event || tl.keys.empty()) continue;
        if (time < lastTime && loop) {
            fireEvents(tl, data, lastTime, duration, &out);
            fireEvents(tl, data, -1, time, &out);
        } else if (time > lastTime) {
            fireEvents(tl, data, lastTime, time, &out);
        }
    }
    return out;
}

static void applyConstraintTimeline(const Timeline& tl, Skeleton& sk, float time, float alpha, MixBlend blend) {
    bool before = time < tl.keys[0].time;
    auto v = [&](int i) { return timelineValue(tl, i, time); };
    auto mix = [&](float& value, float setup, float target) {
        if (before) {
            if (blend == MixBlend::Setup) value = setup;
            else if (blend == MixBlend::First) value += (setup - value) * alpha;
            return;
        }
        if (blend == MixBlend::Setup) value = setup + (target - setup) * alpha;
        else value += (target - value) * alpha;
    };
    switch (tl.type) {
    case TimelineType::Ik: {
        if (tl.target >= (int)sk.ik.size()) return;
        IkConstraint& c = sk.ik[tl.target];
        const IkConstraintData& d = sk.data->ik[tl.target];
        mix(c.mix, d.mix, v(0));
        mix(c.softness, d.softness, v(1));
        if (before) {
            if (blend == MixBlend::Setup || blend == MixBlend::First) {
                c.bendDirection = d.bendDirection; c.compress = d.compress; c.stretch = d.stretch;
            }
        } else {
            const Key& k = tl.keys[keyBefore(tl, time)];
            c.bendDirection = k.flag1 ? 1 : -1;
            c.compress = k.flag2;
            c.stretch = k.flag3;
        }
        break;
    }
    case TimelineType::Transform: {
        if (tl.target >= (int)sk.transforms.size()) return;
        TransformConstraint& c = sk.transforms[tl.target];
        const TransformConstraintData& d = sk.data->transforms[tl.target];
        mix(c.mixRotate, d.mixRotate, v(0)); mix(c.mixX, d.mixX, v(1)); mix(c.mixY, d.mixY, v(2));
        mix(c.mixScaleX, d.mixScaleX, v(3)); mix(c.mixScaleY, d.mixScaleY, v(4)); mix(c.mixShearY, d.mixShearY, v(5));
        break;
    }
    case TimelineType::Path: {
        if (tl.target >= (int)sk.paths.size()) return;
        mix(sk.paths[tl.target].position, sk.data->paths[tl.target].position, v(0));
        break;
    }
    case TimelineType::PathMix: {
        if (tl.target >= (int)sk.paths.size()) return;
        PathConstraint& c = sk.paths[tl.target];
        const PathConstraintData& d = sk.data->paths[tl.target];
        mix(c.mixRotate, d.mixRotate, v(0)); mix(c.mixX, d.mixX, v(1)); mix(c.mixY, d.mixY, v(2));
        break;
    }
    case TimelineType::SliderTime: {
        if (tl.target >= (int)sk.sliders.size()) return;
        mix(sk.sliders[tl.target].time, sk.data->sliders[tl.target].time, v(0));
        break;
    }
    case TimelineType::SliderMix: {
        if (tl.target >= (int)sk.sliders.size()) return;
        mix(sk.sliders[tl.target].mix, sk.data->sliders[tl.target].mix, v(0));
        break;
    }
    default: break;
    }
}

// Physics timelines: inertia, strength, damping, mass, wind, gravity and mix per constraint (target -1 = every constraint that
// has the property marked global), and reset keys that restart the simulation.
static void applyPhysicsTimeline(const Timeline& tl, Skeleton& sk, float lastTime, float time, float alpha, MixBlend blend) {
    const SkeletonData& data = *sk.data;
    auto each = [&](auto fn) {
        if (tl.target < 0) { for (size_t i = 0; i < sk.physics.size(); i++) fn((int)i, true); }
        else if (tl.target < (int)sk.physics.size()) fn(tl.target, false);
    };
    if (tl.type == TimelineType::PhysicsReset) {
        // A key reset fires once as the playhead passes it (in the editor the playhead sits on it).
        bool hit = false;
        for (const Key& k : tl.keys) {
            if (lastTime == time ? std::fabs(k.time - time) < 1e-4f : (k.time > lastTime && k.time <= time)) hit = true;
        }
        if (hit) each([&](int i, bool) { sk.physics[i].reset = true; });
        return;
    }
    bool before = time < tl.keys[0].time;
    float target = timelineValue(tl, 0, time);
    each([&](int i, bool global) {
        PhysicsConstraint& c = sk.physics[i];
        const PhysicsConstraintData& d = data.physics[i];
        float* value = nullptr;
        float setup = 0;
        bool isGlobal = false;
        float tv = target;
        switch (tl.type) {
        case TimelineType::PhysicsInertia: value = &c.inertia; setup = d.inertia; isGlobal = d.inertiaGlobal; break;
        case TimelineType::PhysicsStrength: value = &c.strength; setup = d.strength; isGlobal = d.strengthGlobal; break;
        case TimelineType::PhysicsDamping: value = &c.damping; setup = d.damping; isGlobal = d.dampingGlobal; break;
        case TimelineType::PhysicsMass: value = &c.massInverse; setup = d.massInverse; isGlobal = d.massGlobal; tv = target > 1e-6f ? 1 / target : 1e6f; break;
        case TimelineType::PhysicsWind: value = &c.wind; setup = d.wind; isGlobal = d.windGlobal; break;
        case TimelineType::PhysicsGravity: value = &c.gravity; setup = d.gravity; isGlobal = d.gravityGlobal; break;
        case TimelineType::PhysicsMix: value = &c.mix; setup = d.mix; isGlobal = d.mixGlobal; break;
        default: return;
        }
        if (!c.active) return;
        if (global && !isGlobal) return; // the global row only drives constraints that opted in
        if (!global && isGlobal) return; // and an opted-in constraint ignores its own row
        if (before) {
            if (blend == MixBlend::Setup) *value = setup;
            else if (blend == MixBlend::First) *value += (setup - *value) * alpha;
            return;
        }
        if (blend == MixBlend::Setup) *value = setup + (tv - setup) * alpha;
        else *value += (tv - *value) * alpha;
    });
}

std::vector<int> animatedBones(const Animation& a, int boneCount) {
    std::vector<int> out;
    for (const Timeline& tl : a.timelines)
        if (isBoneTimeline(tl.type) && tl.target >= 0 && tl.target < boneCount) out.push_back(tl.target);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

void applySlider(Skeleton& sk, int index) {
    const SkeletonData& d = *sk.data;
    const SliderConstraintData& cd = d.sliders[index];
    const SliderConstraint& s = sk.sliders[index];
    int ai = d.findAnimation(cd.animation);
    if (ai < 0 || s.mix <= 0) return;
    const Animation& a = d.animations[ai];
    float frame = s.time;
    if (cd.bone >= 0) {
        const Bone& b = sk.bones[cd.bone];
        using P = SliderConstraintData::Property;
        float v = 0;
        switch (cd.property) {
        case P::Rotate: v = cd.local ? b.arotation : b.worldRotationX(); break;
        case P::X: v = cd.local ? b.ax : b.worldX; break;
        case P::Y: v = cd.local ? b.ay : b.worldY; break;
        case P::ScaleX: v = cd.local ? b.ascaleX : b.worldScaleX(); break;
        case P::ScaleY: v = cd.local ? b.ascaleY : b.worldScaleY(); break;
        case P::ShearX: v = cd.local ? b.ashearX : 0; break;
        case P::ShearY: v = cd.local ? b.ashearY : wrapDeg(b.worldRotationY() - b.worldRotationX() - 90); break;
        }
        float span = cd.rangeTo - cd.rangeFrom;
        float t = std::fabs(span) > 1e-6f ? (v - cd.rangeFrom) / span : 0;
        frame = cd.frameFrom + t * (cd.frameTo - cd.frameFrom);
    }
    float fps = d.fps > 0 ? d.fps : 30;
    float time = frame / fps, duration = a.duration();
    if (duration > 0) {
        if (cd.loop) { time = std::fmod(time, duration); if (time < 0) time += duration; }
        else time = std::min(std::max(time, 0.0f), duration);
    } else time = 0;
    applyAnimation(a, sk, time, time, false, nullptr, std::min(s.mix, 1.0f), cd.additive ? MixBlend::Add : MixBlend::Replace);
    // The animation changed these bones' local pose: bring their world transforms up to date, parents first.
    for (int b : animatedBones(a, (int)sk.bones.size())) {
        Bone& bone = sk.bones[b];
        if (!bone.active || sk.overridden(b)) continue;
        bone.ax = bone.x; bone.ay = bone.y; bone.arotation = bone.rotation;
        bone.ascaleX = bone.scaleX; bone.ascaleY = bone.scaleY; bone.ashearX = bone.shearX; bone.ashearY = bone.shearY;
        bone.update(sk);
    }
}

void applyAnimation(const Animation& anim, Skeleton& sk, float lastTime, float time, bool loop,
                    std::vector<FiredEvent>* events, float alpha, MixBlend blend, const std::vector<char>* mask) {
    if (mask && mask->empty()) mask = nullptr;
    float duration = anim.duration();
    if (loop && duration > 0) {
        time = std::fmod(time, duration);
        if (lastTime > 0) lastTime = std::fmod(lastTime, duration);
    }
    for (const Timeline& tl : anim.timelines) {
        if (tl.keys.empty()) continue;
        if (tl.type == TimelineType::Event) {
            if (lastTime > time) { // wrapped around the loop
                fireEvents(tl, *sk.data, lastTime, duration, events);
                fireEvents(tl, *sk.data, -1, time, events);
            } else {
                fireEvents(tl, *sk.data, lastTime, time, events);
            }
            continue;
        }
        if (mask) { // bones in the mask and the slots on them, nothing else
            const bool onSlot = isSlotTimeline(tl.type) || tl.type == TimelineType::Deform || tl.type == TimelineType::Sequence;
            if (!isBoneTimeline(tl.type) && !onSlot) continue;
            const int bone = !onSlot ? tl.target : tl.target >= 0 && tl.target < (int)sk.slots.size() ? sk.slots[tl.target].bone : -1;
            if (bone < 0 || bone >= (int)mask->size() || !(*mask)[bone]) continue;
        }
        if (isBoneTimeline(tl.type)) {
            if (tl.target >= 0 && tl.target < (int)sk.bones.size()) applyBoneTimeline(tl, sk, time, alpha, blend);
        } else if (isSlotTimeline(tl.type)) {
            if (tl.target >= 0 && tl.target < (int)sk.slots.size()) applySlotTimeline(tl, sk, time, alpha, blend);
        } else if (tl.type == TimelineType::Deform) {
            if (tl.target >= 0 && tl.target < (int)sk.slots.size()) applyDeform(tl, sk, time, alpha, blend);
        } else if (tl.type == TimelineType::Sequence) {
            if (tl.target >= 0 && tl.target < (int)sk.slots.size()) applySequence(tl, sk, time, blend);
        } else if (tl.type == TimelineType::DrawOrder) {
            if (alpha >= 0.5f || blend == MixBlend::Setup) applyDrawOrder(tl, sk, time, blend);
        } else if (isPhysicsTimeline(tl.type)) {
            applyPhysicsTimeline(tl, sk, lastTime, time, alpha, blend);
        } else {
            applyConstraintTimeline(tl, sk, time, alpha, blend);
        }
    }
}

// ---- AnimationState -------------------------------------------------------------------------

float AnimationState::mixDuration(int from, int to) const {
    auto it = mixes.find({from, to});
    return it != mixes.end() ? it->second : defaultMix;
}

std::shared_ptr<AnimationState::Entry> AnimationState::setAnimation(int track, int animation, bool loop) {
    if ((int)tracks.size() <= track) tracks.resize(track + 1);
    auto e = std::make_shared<Entry>();
    e->animation = animation;
    e->loop = loop;
    if (data && animation >= 0) e->animationEnd = data->animations[animation].duration();
    if (auto cur = tracks[track]) {
        e->mixDuration = mixDuration(cur->animation, animation);
        cur->next.reset();
        // A crossfade that has not advanced yet does not show: skip what it was going to.
        while (cur->from && cur->mixTime <= 0 && cur->mixDuration > 0) cur = cur->from;
        e->from = cur;
    }
    tracks[track] = e;
    return e;
}

std::shared_ptr<AnimationState::Entry> AnimationState::setEmpty(int track, float mix) {
    auto e = setAnimation(track, -1, false);
    e->mixDuration = std::max(0.0f, mix);
    if (e->mixDuration <= 0) e->from.reset();
    return e;
}

std::shared_ptr<AnimationState::Entry> AnimationState::setBlend(int track, std::vector<Entry::BlendClip> clips, float value, bool loop) {
    const int count = data ? (int)data->animations.size() : 0;
    clips.erase(std::remove_if(clips.begin(), clips.end(), [&](const Entry::BlendClip& c) { return c.animation < 0 || c.animation >= count; }), clips.end());
    std::stable_sort(clips.begin(), clips.end(), [](const Entry::BlendClip& x, const Entry::BlendClip& y) { return x.at < y.at; });
    auto e = setAnimation(track, clips.empty() ? -1 : clips[0].animation, loop);
    e->blend = std::move(clips);
    e->blendValue = value;
    e->animationEnd = entryDuration(*e);
    return e;
}

void AnimationState::blendClips(const Entry& e, int& a, int& b, float& w) const {
    a = b = 0;
    w = 0;
    const int n = (int)e.blend.size();
    while (b < n && e.blend[b].at <= e.blendValue) b++;
    if (b == 0) return;
    if (b == n) { a = b = n - 1; return; }
    a = b - 1;
    const float span = e.blend[b].at - e.blend[a].at;
    w = span > 0 ? (e.blendValue - e.blend[a].at) / span : 0;
}

float AnimationState::entryDuration(const Entry& e) const {
    auto length = [&](int i) { return data && i >= 0 && i < (int)data->animations.size() ? data->animations[i].duration() : 0.0f; };
    if (e.blend.empty()) return length(e.animation);
    int a, b;
    float w;
    blendClips(e, a, b, w);
    const float da = length(e.blend[a].animation), db = length(e.blend[b].animation);
    return da + (db - da) * w;
}

void AnimationState::setBlendValue(Entry& e, float value) const {
    if (e.blend.empty() || e.blendValue == value) return;
    const float before = entryDuration(e);
    e.blendValue = value;
    const float after = entryDuration(e);
    if (before > 0 && after > 0) {
        e.trackTime *= after / before;
        if (e.lastTime > 0) e.lastTime *= after / before;
    }
    e.animationEnd = after;
}

void AnimationState::setTrackAdditive(int track, bool additive) {
    if (track < 0) return;
    if ((int)options.size() <= track) options.resize(track + 1);
    options[track].additive = additive;
}

void AnimationState::setTrackMask(int track, std::vector<char> mask) {
    if (track < 0) return;
    if ((int)options.size() <= track) options.resize(track + 1);
    options[track].mask = std::move(mask);
}

std::shared_ptr<AnimationState::Entry> AnimationState::addAnimation(int track, int animation, bool loop, float delay) {
    if ((int)tracks.size() <= track || !tracks[track]) return setAnimation(track, animation, loop);
    auto last = tracks[track];
    while (last->next) last = last->next;
    auto e = std::make_shared<Entry>();
    e->animation = animation;
    e->loop = loop;
    if (data && animation >= 0) e->animationEnd = data->animations[animation].duration();
    if (delay <= 0) {
        float d = last->animationEnd - last->animationStart;
        delay = std::max(0.0f, d + delay - mixDuration(last->animation, animation));
    }
    e->delay = delay;
    last->next = e;
    return e;
}

void AnimationState::clearTrack(int track) {
    if (track < (int)tracks.size()) tracks[track].reset();
}

void AnimationState::update(float delta) {
    delta *= timeScale;
    for (auto& t : tracks) {
        if (!t) continue;
        // Every clip still fading out keeps its own speed; crossfades run in real time whatever the clips' speeds are.
        for (Entry* e = t.get(); e; e = e->from.get()) {
            e->lastTime = e->trackTime;
            e->trackTime += delta * e->timeScale;
            if (!e->from) break;
            e->mixTime += delta;
            if (e->mixTime >= e->mixDuration) e->from.reset();
        }
        if (t->next) {
            float dur = t->animationEnd - t->animationStart;
            if (t->trackTime >= t->next->delay || (!t->loop && t->trackTime >= dur && t->next->delay <= t->trackTime)) {
                auto n = t->next;
                n->from = t;
                n->mixDuration = mixDuration(t->animation, n->animation);
                t->next.reset();
                t = n;
            }
        }
    }
}

void AnimationState::applyEntry(Entry& t, Skeleton& sk, MixBlend blend, const std::vector<char>* mask, std::vector<FiredEvent>* events) {
    if (!data || t.animation < 0 || t.animation >= (int)data->animations.size()) return;
    auto apply = [&](int animation, float scale, std::vector<FiredEvent>* out) { // scale: this clip's seconds per second of the entry
        const Animation& a = data->animations[animation];
        const float dur = a.duration();
        const float track = t.trackTime * scale, lastTrack = t.lastTime < 0 ? -1 : t.lastTime * scale;
        const float time = t.loop ? track : std::min(track, dur);
        const float last = lastTrack < 0 ? -1 : (t.loop ? lastTrack : std::min(lastTrack, dur));
        applyAnimation(a, sk, last, time, t.loop, out, t.alpha, blend, mask);
    };
    if (t.blend.empty()) { apply(t.animation, 1, events); return; }
    int a, b;
    float w;
    blendClips(t, a, b, w);
    const float dur = entryDuration(t);
    auto scaleOf = [&](int i) { return dur > 0 ? data->animations[t.blend[i].animation].duration() / dur : 1.0f; };
    if (a == b || w <= 0) { apply(t.blend[a].animation, scaleOf(a), events); return; }
    if (t.blendPair != a) { t.blendPair = a; t.blendTurns.clear(); }
    blendStart.save(sk);
    apply(t.blend[a].animation, scaleOf(a), w < 0.5f ? events : nullptr); // the stronger clip's events
    blendLow.save(sk);
    blendStart.restore(sk);
    apply(t.blend[b].animation, scaleOf(b), w < 0.5f ? nullptr : events);
    blendLow.mixInto(sk, w, t.blendTurns);
}

void AnimationState::apply(Skeleton& sk) {
    std::vector<FiredEvent> events;
    std::vector<Entry*> chain; // the clips still fading out, oldest first, then the current one
    for (size_t ti = 0; ti < tracks.size(); ti++) {
        if (!tracks[ti]) continue;
        const auto t = tracks[ti]; // an event handler may change the tracks
        const TrackOptions* o = ti < options.size() ? &options[ti] : nullptr;
        const std::vector<char>* mask = o && !o->mask.empty() ? &o->mask : nullptr;
        const MixBlend blend = o && o->additive ? MixBlend::Add : ti == 0 ? MixBlend::First : MixBlend::Replace;
        events.clear();
        if (!t->from) {
            applyEntry(*t, sk, blend, mask, &events);
        } else {
            // A crossfade mixes whole poses, each clip applied on its own to the pose below the track. So a bone that only
            // the old clip moves glides back, and a crossfade that is cut short goes on from the pose it had reached.
            chain.clear();
            for (Entry* e = t.get(); e; e = e->from.get()) chain.push_back(e);
            base.save(sk);
            for (size_t i = chain.size(); i-- > 0;) {
                Entry& e = *chain[i];
                const bool oldest = i + 1 == chain.size();
                if (!oldest) { mixed.save(sk); base.restore(sk); }
                applyEntry(e, sk, blend, mask, i == 0 ? &events : nullptr);
                if (!oldest) mixed.mixInto(sk, e.mixDuration > 0 ? std::min(1.0f, e.mixTime / e.mixDuration) : 1.0f, e.mixTurns);
            }
        }
        if (onEvent)
            for (size_t i = 0; i < events.size(); i++) onEvent((int)ti, events[i]);
    }
}

// ---- mixing whole poses ---------------------------------------------------------------------

std::vector<char> boneMask(const SkeletonData& data, const std::vector<std::string>& names, bool children) {
    std::vector<char> m(data.bones.size(), 0);
    for (size_t i = 0; i < data.bones.size(); i++) {
        const int p = data.bones[i].parent;
        if (children && p >= 0 && p < (int)i && m[p]) m[i] = 1;
        if (std::find(names.begin(), names.end(), data.bones[i].name) != names.end()) m[i] = 1;
    }
    return m;
}

void SkeletonPose::save(const Skeleton& sk) {
    bones.resize(sk.bones.size());
    for (size_t i = 0; i < bones.size(); i++) {
        const Bone& b = sk.bones[i];
        bones[i] = {b.x, b.y, b.rotation, b.scaleX, b.scaleY, b.shearX, b.shearY, b.inherit};
    }
    slots = sk.slots;
    drawOrder = sk.drawOrder;
    ik = sk.ik;
    transforms = sk.transforms;
    paths.resize(sk.paths.size());
    for (size_t i = 0; i < paths.size(); i++) {
        const PathConstraint& p = sk.paths[i];
        paths[i] = {p.position, p.spacing, p.mixRotate, p.mixX, p.mixY};
    }
    physics = sk.physics;
    sliders = sk.sliders;
}

void SkeletonPose::restore(Skeleton& sk) const {
    for (size_t i = 0; i < bones.size(); i++) {
        Bone& b = sk.bones[i];
        const BonePose& p = bones[i];
        b.x = p.x; b.y = p.y; b.rotation = p.rotation; b.scaleX = p.scaleX; b.scaleY = p.scaleY;
        b.shearX = p.shearX; b.shearY = p.shearY; b.inherit = p.inherit;
    }
    sk.slots = slots;
    sk.drawOrder = drawOrder;
    sk.ik = ik;
    sk.transforms = transforms;
    for (size_t i = 0; i < paths.size(); i++) {
        PathConstraint& p = sk.paths[i];
        p.position = paths[i].position; p.spacing = paths[i].spacing;
        p.mixRotate = paths[i].mixRotate; p.mixX = paths[i].mixX; p.mixY = paths[i].mixY;
    }
    for (size_t i = 0; i < physics.size(); i++) {
        const bool reset = sk.physics[i].reset || physics[i].reset;
        sk.physics[i] = physics[i];
        sk.physics[i].reset = reset;
    }
    sk.sliders = sliders;
}

void SkeletonPose::mixInto(Skeleton& sk, float w, std::vector<float>& turns) const {
    auto mix = [w](float& to, float from) { to = from + (to - from) * w; };
    const bool first = turns.size() != bones.size();
    if (first) turns.assign(bones.size(), 0.0f);
    for (size_t i = 0; i < bones.size(); i++) {
        Bone& b = sk.bones[i];
        const BonePose& p = bones[i];
        mix(b.x, p.x); mix(b.y, p.y); mix(b.scaleX, p.scaleX); mix(b.scaleY, p.scaleY); mix(b.shearX, p.shearX); mix(b.shearY, p.shearY);
        // The turn nearest to the last one (at first: nearest to none, so the short way).
        float turn = b.rotation - p.rotation;
        turn -= std::round((turn - turns[i]) / 360) * 360;
        turns[i] = turn;
        b.rotation = p.rotation + turn * w;
    }
    for (size_t i = 0; i < slots.size(); i++) {
        Slot& s = sk.slots[i];
        const Slot& p = slots[i];
        mix(s.color.r, p.color.r); mix(s.color.g, p.color.g); mix(s.color.b, p.color.b); mix(s.color.a, p.color.a);
        mix(s.dark.r, p.dark.r); mix(s.dark.g, p.dark.g); mix(s.dark.b, p.dark.b);
        if (s.attachment != p.attachment) continue;
        const bool here = !s.deform.empty(), there = !p.deform.empty();
        if (!here && !there) continue;
        if (here && there && (s.deform.size() != p.deform.size() || s.deformFor != p.deformFor)) continue;
        if (!here) { s.deform.assign(p.deform.size(), 0.0f); s.deformFor = p.deformFor; } // no deform is a deform of zeros
        for (size_t k = 0; k < s.deform.size(); k++) mix(s.deform[k], there ? p.deform[k] : 0.0f);
    }
    for (size_t i = 0; i < ik.size(); i++) { mix(sk.ik[i].mix, ik[i].mix); mix(sk.ik[i].softness, ik[i].softness); }
    for (size_t i = 0; i < transforms.size(); i++) {
        TransformConstraint& c = sk.transforms[i];
        const TransformConstraint& p = transforms[i];
        mix(c.mixRotate, p.mixRotate); mix(c.mixX, p.mixX); mix(c.mixY, p.mixY);
        mix(c.mixScaleX, p.mixScaleX); mix(c.mixScaleY, p.mixScaleY); mix(c.mixShearY, p.mixShearY);
    }
    for (size_t i = 0; i < paths.size(); i++) {
        PathConstraint& c = sk.paths[i];
        mix(c.position, paths[i].position); mix(c.spacing, paths[i].spacing);
        mix(c.mixRotate, paths[i].mixRotate); mix(c.mixX, paths[i].mixX); mix(c.mixY, paths[i].mixY);
    }
    for (size_t i = 0; i < physics.size(); i++) {
        PhysicsConstraint& c = sk.physics[i];
        const PhysicsConstraint& p = physics[i];
        mix(c.inertia, p.inertia); mix(c.strength, p.strength); mix(c.damping, p.damping); mix(c.massInverse, p.massInverse);
        mix(c.wind, p.wind); mix(c.gravity, p.gravity); mix(c.mix, p.mix);
        c.reset = c.reset || p.reset;
    }
    for (size_t i = 0; i < sliders.size(); i++) { mix(sk.sliders[i].time, sliders[i].time); mix(sk.sliders[i].mix, sliders[i].mix); }
}

} // namespace osteon
