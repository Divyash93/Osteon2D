#include "Model.h"
#include <cmath>
#include <functional>
#include <set>

namespace osteon {

const char* inheritName(Inherit i) {
    switch (i) {
    case Inherit::OnlyTranslation: return "onlyTranslation";
    case Inherit::NoRotationOrReflection: return "noRotationOrReflection";
    case Inherit::NoScale: return "noScale";
    case Inherit::NoScaleOrReflection: return "noScaleOrReflection";
    default: return "normal";
    }
}
Inherit inheritFromName(const std::string& s) {
    if (s == "onlyTranslation") return Inherit::OnlyTranslation;
    if (s == "noRotationOrReflection") return Inherit::NoRotationOrReflection;
    if (s == "noScale") return Inherit::NoScale;
    if (s == "noScaleOrReflection") return Inherit::NoScaleOrReflection;
    return Inherit::Normal;
}
const char* blendName(BlendMode b) {
    switch (b) {
    case BlendMode::Additive: return "additive";
    case BlendMode::Multiply: return "multiply";
    case BlendMode::Screen: return "screen";
    default: return "normal";
    }
}
BlendMode blendFromName(const std::string& s) {
    if (s == "additive") return BlendMode::Additive;
    if (s == "multiply") return BlendMode::Multiply;
    if (s == "screen") return BlendMode::Screen;
    return BlendMode::Normal;
}
const char* attachmentTypeName(AttachmentType t) {
    switch (t) {
    case AttachmentType::Mesh: return "mesh";
    case AttachmentType::LinkedMesh: return "linkedmesh";
    case AttachmentType::BoundingBox: return "boundingbox";
    case AttachmentType::Path: return "path";
    case AttachmentType::Point: return "point";
    case AttachmentType::Clipping: return "clipping";
    default: return "region";
    }
}

void Attachment::regionCorners(float out[8]) const {
    float hw = width / 2 * scaleX, hh = height / 2 * scaleY;
    float c = cosDeg(rotation), s = sinDeg(rotation);
    const float pts[8] = {-hw, -hh, -hw, hh, hw, hh, hw, -hh};
    for (int i = 0; i < 8; i += 2) {
        out[i] = pts[i] * c - pts[i + 1] * s + x;
        out[i + 1] = pts[i] * s + pts[i + 1] * c + y;
    }
}

Attachment* Skin::get(int slot, const std::string& name) {
    auto it = attachments.find(slot);
    if (it == attachments.end()) return nullptr;
    auto a = it->second.find(name);
    return a == it->second.end() ? nullptr : &a->second;
}
const Attachment* Skin::get(int slot, const std::string& name) const {
    return const_cast<Skin*>(this)->get(slot, name);
}
void Skin::remove(int slot, const std::string& name) {
    auto it = attachments.find(slot);
    if (it != attachments.end()) it->second.erase(name);
}

// ---- timelines ----

int timelineValueCount(TimelineType t) {
    switch (t) {
    case TimelineType::Translate: case TimelineType::Scale: case TimelineType::Shear: return 2;
    case TimelineType::RGBA: return 4;
    case TimelineType::RGB: return 3;
    case TimelineType::RGBA2: return 7;
    case TimelineType::RGB2: return 6;
    case TimelineType::Ik: return 2;          // mix, softness
    case TimelineType::Transform: return 6;
    case TimelineType::PathMix: return 3;
    case TimelineType::Attachment: case TimelineType::DrawOrder: case TimelineType::Event:
    case TimelineType::Inherit: case TimelineType::Sequence: case TimelineType::PhysicsReset: return 0;
    default: return 1;
    }
}

const char* timelineName(TimelineType t) {
    switch (t) {
    case TimelineType::Rotate: return "rotate";
    case TimelineType::Translate: return "translate";
    case TimelineType::TranslateX: return "translatex";
    case TimelineType::TranslateY: return "translatey";
    case TimelineType::Scale: return "scale";
    case TimelineType::ScaleX: return "scalex";
    case TimelineType::ScaleY: return "scaley";
    case TimelineType::Shear: return "shear";
    case TimelineType::ShearX: return "shearx";
    case TimelineType::ShearY: return "sheary";
    case TimelineType::Inherit: return "inherit";
    case TimelineType::Attachment: return "attachment";
    case TimelineType::RGBA: return "rgba";
    case TimelineType::RGB: return "rgb";
    case TimelineType::Alpha: return "alpha";
    case TimelineType::RGBA2: return "rgba2";
    case TimelineType::RGB2: return "rgb2";
    case TimelineType::Deform: return "deform";
    case TimelineType::Sequence: return "sequence";
    case TimelineType::DrawOrder: return "drawOrder";
    case TimelineType::Event: return "events";
    case TimelineType::Ik: return "ik";
    case TimelineType::Transform: return "transform";
    case TimelineType::Path: return "position";
    case TimelineType::PathMix: return "mix";
    case TimelineType::PhysicsInertia: return "inertia";
    case TimelineType::PhysicsStrength: return "strength";
    case TimelineType::PhysicsDamping: return "damping";
    case TimelineType::PhysicsMass: return "mass";
    case TimelineType::PhysicsWind: return "wind";
    case TimelineType::PhysicsGravity: return "gravity";
    case TimelineType::PhysicsMix: return "physics mix";
    case TimelineType::PhysicsReset: return "reset";
    case TimelineType::SliderTime: return "time";
    case TimelineType::SliderMix: return "slider mix";
    }
    return "?";
}

bool isBoneTimeline(TimelineType t) { return t <= TimelineType::Inherit; }
bool isSlotTimeline(TimelineType t) { return t >= TimelineType::Attachment && t <= TimelineType::RGB2; }
bool isSliderTimeline(TimelineType t) { return t == TimelineType::SliderTime || t == TimelineType::SliderMix; }
bool isPhysicsTimeline(TimelineType t) { return t >= TimelineType::PhysicsInertia && t <= TimelineType::PhysicsReset; }

int Timeline::findKey(float time, float eps) const {
    for (size_t i = 0; i < keys.size(); i++)
        if (std::fabs(keys[i].time - time) <= eps) return (int)i;
    return -1;
}

Key& Timeline::setKey(float time) {
    int i = findKey(time);
    if (i >= 0) return keys[i];
    auto it = std::lower_bound(keys.begin(), keys.end(), time, [](const Key& k, float t) { return k.time < t; });
    Key k;
    k.time = time;
    return *keys.insert(it, k);
}

float Animation::duration() const {
    float d = 0;
    for (auto& t : timelines)
        for (auto& k : t.keys) d = std::max(d, k.time);
    return d;
}

Timeline* Animation::find(TimelineType type, int target, const std::string& skin, const std::string& att) {
    for (auto& t : timelines)
        if (t.type == type && t.target == target && t.skin == skin && t.attachment == att) return &t;
    return nullptr;
}

Timeline& Animation::get(TimelineType type, int target, const std::string& skin, const std::string& att) {
    if (auto* t = find(type, target, skin, att)) return *t;
    Timeline t;
    t.type = type; t.target = target; t.skin = skin; t.attachment = att;
    timelines.push_back(t);
    return timelines.back();
}

// ---- skeleton data ----

template <class T> static int findByName(const std::vector<T>& v, const std::string& n) {
    for (size_t i = 0; i < v.size(); i++)
        if (v[i].name == n) return (int)i;
    return -1;
}
int SkeletonData::findBone(const std::string& n) const { return findByName(bones, n); }
int SkeletonData::findSlot(const std::string& n) const { return findByName(slots, n); }
int SkeletonData::findSkin(const std::string& n) const { return findByName(skins, n); }
int SkeletonData::findAnimation(const std::string& n) const { return findByName(animations, n); }
int SkeletonData::findEvent(const std::string& n) const { return findByName(events, n); }

Skin& SkeletonData::defaultSkin() {
    if (skins.empty() || skins[0].name != "default") {
        Skin s;
        s.name = "default";
        skins.insert(skins.begin(), s);
    }
    return skins[0];
}

bool SkeletonData::isDescendant(int bone, int ancestor) const {
    for (int b = bone; b >= 0; b = bones[b].parent)
        if (b == ancestor) return true;
    return false;
}

std::vector<int> SkeletonData::childrenOf(int bone) const {
    std::vector<int> r;
    for (size_t i = 0; i < bones.size(); i++)
        if (bones[i].parent == bone) r.push_back((int)i);
    return r;
}

template <class T> static std::string uniqueName(const std::vector<T>& v, const std::string& base) {
    if (findByName(v, base) < 0) return base;
    for (int i = 2;; i++) {
        std::string n = base + std::to_string(i);
        if (findByName(v, n) < 0) return n;
    }
}
std::string SkeletonData::uniqueBoneName(const std::string& b) const { return uniqueName(bones, b); }
std::string SkeletonData::uniqueSlotName(const std::string& b) const { return uniqueName(slots, b); }
std::string SkeletonData::uniqueAnimationName(const std::string& b) const { return uniqueName(animations, b); }

const Attachment* SkeletonData::findAttachment(int skinIndex, int slot, const std::string& name) const {
    if (name.empty()) return nullptr;
    if (skinIndex >= 0 && skinIndex < (int)skins.size())
        if (auto* a = skins[skinIndex].get(slot, name)) return a;
    if (!skins.empty()) return skins[0].get(slot, name);
    return nullptr;
}

int SkeletonData::addBone(const BoneData& b) {
    bones.push_back(b);
    return (int)bones.size() - 1;
}

// Applies an old->new bone index map (-1 = removed) to every bone reference.
SkeletonData::ConstraintNames SkeletonData::constraintNames() const {
    ConstraintNames n;
    for (auto& c : ik) n.ik.push_back(c.name);
    for (auto& c : transforms) n.transforms.push_back(c.name);
    for (auto& c : paths) n.paths.push_back(c.name);
    for (auto& c : physics) n.physics.push_back(c.name);
    for (auto& c : sliders) n.sliders.push_back(c.name);
    return n;
}

void SkeletonData::pruneSkinConstraints() {
    std::set<std::string> live;
    for (auto& c : ik) live.insert(c.name);
    for (auto& c : transforms) live.insert(c.name);
    for (auto& c : paths) live.insert(c.name);
    for (auto& c : physics) live.insert(c.name);
    for (auto& c : sliders) live.insert(c.name);
    for (auto& s : skins)
        s.constraints.erase(std::remove_if(s.constraints.begin(), s.constraints.end(), [&](const std::string& n) { return !live.count(n); }), s.constraints.end());
}

void SkeletonData::renameSkinConstraint(const std::string& from, const std::string& to) {
    for (auto& s : skins) for (auto& n : s.constraints) if (n == from) n = to;
}

void SkeletonData::remapConstraintTimelines(const ConstraintNames& before) {
    pruneSkinConstraints();
    auto lookup = [](const std::vector<std::string>& old, const auto& now, int target) {
        if (target < 0 || target >= (int)old.size()) return -1;
        for (size_t i = 0; i < now.size(); i++) if (now[i].name == old[target]) return (int)i;
        return -1;
    };
    for (auto& an : animations)
        an.timelines.erase(std::remove_if(an.timelines.begin(), an.timelines.end(), [&](Timeline& tl) {
            int t = tl.target;
            switch (tl.type) {
            case TimelineType::Ik: t = lookup(before.ik, ik, t); break;
            case TimelineType::Transform: t = lookup(before.transforms, transforms, t); break;
            case TimelineType::Path: case TimelineType::PathMix: t = lookup(before.paths, paths, t); break;
            case TimelineType::SliderTime: case TimelineType::SliderMix: t = lookup(before.sliders, sliders, t); break;
            default:
                if (!isPhysicsTimeline(tl.type) || t < 0) return false; // global physics rows keep target -1
                t = lookup(before.physics, physics, t);
            }
            tl.target = t;
            return t < 0;
        }), an.timelines.end());
}

static void remapBones(SkeletonData& d, const std::vector<int>& map) {
    const auto cnames = d.constraintNames();
    auto m = [&](int i) { return i >= 0 && i < (int)map.size() ? map[i] : -1; };
    for (auto& b : d.bones) b.parent = m(b.parent);
    for (auto& s : d.slots) s.bone = m(s.bone);
    auto remapList = [&](std::vector<int>& v) {
        std::vector<int> out;
        for (int i : v) if (m(i) >= 0) out.push_back(m(i));
        v = out;
    };
    for (auto& c : d.ik) { remapList(c.bones); c.target = m(c.target); }
    for (auto& c : d.transforms) { remapList(c.bones); c.target = m(c.target); }
    for (auto& c : d.paths) remapList(c.bones);
    for (auto& c : d.sliders) if (c.bone >= 0) c.bone = m(c.bone); // a deleted source bone leaves the slider on its own frame
    for (auto& c : d.physics) c.bone = m(c.bone);
    for (auto& sk : d.skins) {
        remapList(sk.bones);
        for (auto& [slot, atts] : sk.attachments)
            for (auto& [n, a] : atts)
                if (a.isWeighted())
                    for (size_t i = 0; i < a.bones.size();) {
                        int cnt = a.bones[i++];
                        for (int k = 0; k < cnt; k++, i++) a.bones[i] = std::max(0, m(a.bones[i]));
                    }
    }
    for (auto& an : d.animations) {
        std::vector<Timeline> keep;
        for (auto& t : an.timelines) {
            if (isBoneTimeline(t.type)) {
                t.target = m(t.target);
                if (t.target < 0) continue;
            }
            keep.push_back(std::move(t));
        }
        an.timelines = std::move(keep);
    }
    // Drop constraints that lost their bones or target.
    d.ik.erase(std::remove_if(d.ik.begin(), d.ik.end(), [](auto& c) { return c.bones.empty() || c.target < 0; }), d.ik.end());
    d.transforms.erase(std::remove_if(d.transforms.begin(), d.transforms.end(), [](auto& c) { return c.bones.empty() || c.target < 0; }), d.transforms.end());
    d.paths.erase(std::remove_if(d.paths.begin(), d.paths.end(), [](auto& c) { return c.bones.empty(); }), d.paths.end());
    d.physics.erase(std::remove_if(d.physics.begin(), d.physics.end(), [](auto& c) { return c.bone < 0; }), d.physics.end());
    d.remapConstraintTimelines(cnames);
}

static void remapSlots(SkeletonData& d, const std::vector<int>& map) {
    const auto cnames = d.constraintNames();
    auto m = [&](int i) { return i >= 0 && i < (int)map.size() ? map[i] : -1; };
    for (auto& sk : d.skins) {
        std::map<int, SlotAttachments> out;
        for (auto& [slot, atts] : sk.attachments)
            if (m(slot) >= 0) out[m(slot)] = std::move(atts);
        sk.attachments = std::move(out);
    }
    for (auto& c : d.paths) c.target = m(c.target);
    d.paths.erase(std::remove_if(d.paths.begin(), d.paths.end(), [](auto& c) { return c.target < 0; }), d.paths.end());
    for (auto& an : d.animations) {
        std::vector<Timeline> keep;
        for (auto& t : an.timelines) {
            if (isSlotTimeline(t.type) || t.type == TimelineType::Deform || t.type == TimelineType::Sequence) {
                t.target = m(t.target);
                if (t.target < 0) continue;
            }
            if (t.type == TimelineType::DrawOrder)
                for (auto& k : t.keys) {
                    if (k.drawOrder.empty()) continue;
                    std::vector<int> o;
                    for (int s : k.drawOrder) if (m(s) >= 0) o.push_back(m(s));
                    k.drawOrder = o;
                }
            keep.push_back(std::move(t));
        }
        an.timelines = std::move(keep);
    }
    d.remapConstraintTimelines(cnames);
}

void SkeletonData::removeBone(int index) {
    if (index <= 0 || index >= (int)bones.size()) return; // root cannot be removed
    std::vector<bool> dead(bones.size(), false);
    for (size_t i = 0; i < bones.size(); i++) dead[i] = isDescendant((int)i, index);
    // Remove slots on removed bones first.
    for (int s = (int)slots.size() - 1; s >= 0; s--)
        if (dead[slots[s].bone]) removeSlot(s);
    std::vector<int> map(bones.size(), -1);
    std::vector<BoneData> kept;
    for (size_t i = 0; i < bones.size(); i++)
        if (!dead[i]) { map[i] = (int)kept.size(); kept.push_back(bones[i]); }
    bones = kept;
    // Weighted vertices bound to removed bones would now point at root; that is the
    // best-effort fallback (Spine asks the user to reweight).
    remapBones(*this, map);
}

void SkeletonData::setParent(int bone, int newParent) {
    if (bone <= 0 || newParent < 0 || isDescendant(newParent, bone)) return;
    bones[bone].parent = newParent;
    sortBones();
}

bool SkeletonData::moveBone(int bone, int target, bool after) {
    int n = (int)bones.size();
    if (bone <= 0 || bone >= n || target <= 0 || target >= n || bone == target) return false;
    if (bones[bone].parent != bones[target].parent) return false;
    // Children of every bone, in their current (index) order, with `bone` repositioned beside `target`.
    std::vector<std::vector<int>> kids(n);
    int root = -1;
    for (int i = 0; i < n; i++) {
        if (bones[i].parent < 0) root = i;
        else if (i != bone) kids[bones[i].parent].push_back(i);
    }
    auto& sib = kids[bones[target].parent];
    auto at = std::find(sib.begin(), sib.end(), target);
    sib.insert(after ? at + 1 : at, bone);
    // Depth-first from the root gives a parent-before-child order with the new sibling order.
    std::vector<int> order;
    std::function<void(int)> visit = [&](int i) { order.push_back(i); for (int k : kids[i]) visit(k); };
    if (root < 0) return false;
    visit(root);
    if ((int)order.size() != n) return false;
    std::vector<int> map(n);
    std::vector<BoneData> sorted;
    for (int i : order) { map[i] = (int)sorted.size(); sorted.push_back(bones[i]); }
    bones = sorted;
    remapBones(*this, map);
    return true;
}

void SkeletonData::sortBones() {
    std::vector<int> order;
    std::vector<bool> done(bones.size(), false);
    std::function<void(int)> visit = [&](int i) {
        if (done[i]) return;
        if (bones[i].parent >= 0) visit(bones[i].parent);
        done[i] = true;
        order.push_back(i);
    };
    for (size_t i = 0; i < bones.size(); i++) visit((int)i);
    bool same = true;
    for (size_t i = 0; i < order.size(); i++) same &= order[i] == (int)i;
    if (same) return;
    std::vector<int> map(bones.size());
    std::vector<BoneData> sorted;
    for (int i : order) { map[i] = (int)sorted.size(); sorted.push_back(bones[i]); }
    bones = sorted;
    remapBones(*this, map);
}

int SkeletonData::addSlot(const SlotData& s) {
    slots.push_back(s);
    return (int)slots.size() - 1;
}

void SkeletonData::removeSlot(int index) {
    if (index < 0 || index >= (int)slots.size()) return;
    std::vector<int> map(slots.size());
    for (size_t i = 0; i < slots.size(); i++) map[i] = (int)i < index ? (int)i : ((int)i == index ? -1 : (int)i - 1);
    slots.erase(slots.begin() + index);
    remapSlots(*this, map);
}

void SkeletonData::moveSlot(int from, int to) {
    int n = (int)slots.size();
    if (from < 0 || from >= n) return;
    to = std::max(0, std::min(n - 1, to));
    if (from == to) return;
    std::vector<int> order(n);
    for (int i = 0; i < n; i++) order[i] = i;
    order.erase(order.begin() + from);
    order.insert(order.begin() + to, from);
    std::vector<int> map(n);
    std::vector<SlotData> out;
    for (int i = 0; i < n; i++) { map[order[i]] = i; out.push_back(slots[order[i]]); }
    slots = out;
    remapSlots(*this, map);
}

bool validateSkeletonData(const SkeletonData& d, std::string& why) {
    const int nb = (int)d.bones.size(), ns = (int)d.slots.size();
    auto bone = [&](int b) { return b >= 0 && b < nb; };
    auto bad = [&](const std::string& w) { why = w; return false; };
    for (int i = 0; i < nb; i++) {
        const int p = d.bones[i].parent;
        if (i == 0 ? p != -1 : (p < 0 || p >= i)) return bad("bone '" + d.bones[i].name + "' has a bad parent");
    }
    for (const SlotData& s : d.slots)
        if (!bone(s.bone)) return bad("slot '" + s.name + "' is on a missing bone");
    for (const IkConstraintData& c : d.ik) {
        if (c.bones.empty() || c.bones.size() > 2) return bad("IK constraint '" + c.name + "' needs one or two bones");
        if (!bone(c.target)) return bad("IK constraint '" + c.name + "' has a missing target");
        for (int b : c.bones)
            if (!bone(b) || b == c.target) return bad("IK constraint '" + c.name + "' has a bad bone");
    }
    for (const TransformConstraintData& c : d.transforms) {
        if (!bone(c.target)) return bad("transform constraint '" + c.name + "' has a missing source bone");
        for (int b : c.bones)
            if (!bone(b)) return bad("transform constraint '" + c.name + "' has a missing bone");
        for (const TransformLink& l : c.links)
            if (l.from < 0 || l.from >= (int)TcProp::Count || l.to < 0 || l.to >= (int)TcProp::Count)
                return bad("transform constraint '" + c.name + "' has a bad property");
    }
    for (const PathConstraintData& c : d.paths) {
        if (c.target < 0 || c.target >= ns) return bad("path constraint '" + c.name + "' has a missing target slot");
        for (int b : c.bones)
            if (!bone(b)) return bad("path constraint '" + c.name + "' has a missing bone");
    }
    for (const PhysicsConstraintData& c : d.physics)
        if (!bone(c.bone)) return bad("physics constraint '" + c.name + "' has a missing bone");
    for (const SliderConstraintData& c : d.sliders)
        if (c.bone != -1 && !bone(c.bone)) return bad("slider '" + c.name + "' has a missing bone");
    for (const Skin& skin : d.skins) {
        for (int b : skin.bones)
            if (!bone(b)) return bad("skin '" + skin.name + "' lists a missing bone");
        for (const auto& [slot, atts] : skin.attachments) {
            if (slot < 0 || slot >= ns) return bad("skin '" + skin.name + "' has attachments for a missing slot");
            for (const auto& [name, a] : atts) {
                if (!a.isVertex() || a.type == AttachmentType::LinkedMesh) continue;
                const std::string where = "attachment '" + name + "'";
                if (a.worldVerticesLength < 0 || a.worldVerticesLength % 2) return bad(where + " has a bad vertex count");
                const int nv = a.vertexCount();
                if (a.isWeighted()) {
                    size_t i = 0, influences = 0;
                    int verts = 0;
                    while (i < a.bones.size()) {
                        const int count = a.bones[i++];
                        if (count < 0 || i + (size_t)count > a.bones.size()) return bad(where + " has bad weights");
                        for (int k = 0; k < count; k++)
                            if (!bone(a.bones[i + k])) return bad(where + " is weighted to a missing bone");
                        i += count;
                        influences += count;
                        verts++;
                    }
                    if (verts != nv || a.vertices.size() != influences * 3) return bad(where + " has bad weights");
                } else if ((int)a.vertices.size() != a.worldVerticesLength) {
                    return bad(where + " has a bad vertex count");
                }
                if (a.type == AttachmentType::Mesh) {
                    if ((int)a.uvs.size() != a.worldVerticesLength) return bad(where + " has bad texture coordinates");
                    if (a.triangles.size() % 3 || a.hullLength < 0 || a.hullLength > nv) return bad(where + " has bad triangles");
                    for (int t : a.triangles)
                        if (t < 0 || t >= nv) return bad(where + " has bad triangles");
                    for (int e : a.edges)
                        if (e < 0 || e >= nv) return bad(where + " has bad edges");
                }
                if (a.type == AttachmentType::Path && (int)a.lengths.size() > nv) return bad(where + " has bad lengths");
            }
        }
    }
    for (const Animation& an : d.animations)
        for (const Timeline& tl : an.timelines) {
            if (tl.type == TimelineType::DrawOrder) {
                for (const Key& k : tl.keys) {
                    if (k.drawOrder.empty()) continue;
                    if ((int)k.drawOrder.size() != ns) return bad("animation '" + an.name + "' has a bad draw order key");
                    std::vector<char> seen(ns, 0);
                    for (int s : k.drawOrder) {
                        if (s < 0 || s >= ns || seen[s]) return bad("animation '" + an.name + "' has a bad draw order key");
                        seen[s] = 1;
                    }
                }
            }
            for (const Key& k : tl.keys)
                if (!std::isfinite(k.time)) return bad("animation '" + an.name + "' has a key at a bad time");
        }
    return true;
}

size_t approxMemoryBytes(const SkeletonData& d) {
    size_t n = sizeof(SkeletonData);
    n += d.bones.size() * sizeof(BoneData) + d.slots.size() * sizeof(SlotData);
    for (const Skin& s : d.skins)
        for (const auto& [slot, atts] : s.attachments)
            for (const auto& [name, a] : atts)
                n += sizeof(Attachment) + name.size() + (a.vertices.size() + a.uvs.size() + a.lengths.size()) * sizeof(float) +
                     (a.bones.size() + a.triangles.size() + a.edges.size()) * sizeof(int);
    for (const Animation& an : d.animations)
        for (const Timeline& tl : an.timelines) {
            n += sizeof(Timeline) + tl.keys.size() * sizeof(Key);
            for (const Key& k : tl.keys)
                n += (k.bezier.size() + k.deform.size()) * sizeof(float) + k.drawOrder.size() * sizeof(int) + k.str.size() + k.str2.size();
        }
    return n;
}

} // namespace osteon
