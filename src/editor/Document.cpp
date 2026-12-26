#include "Document.h"
#include "Progress.h"
#include "Ease.h"
#include "Geometry.h"
#include "Gfx.h"
#include "SizeLimits.h"
#include "RigChecks.h"
#include "Psd.h"
#include "LayeredImage.h"
#include "KeyReduce.h"
#include "SkeletonBinary.h"
#include "Update.h"
#include "Util.h"
#include "json.hpp"
#include "RootMotionDoc.h"
#include <chrono>
#include <cmath>
#include <map>
#include <cstring>
#include <set>
#include <filesystem>

namespace osteon {

static constexpr size_t kMaxUndo = 200;

static std::u8string utf8Text(const std::string& s) { return std::u8string(s.begin(), s.end()); }

// ---- history ----

static constexpr size_t kMinUndo = 10;

size_t Document::undoMemoryBytes() const {
    size_t n = 0;
    for (const Snapshot& s : undoStack) n += s.bytes;
    for (const Snapshot& s : redoStack) n += s.bytes;
    return n;
}

void Document::trimUndo() {
    while (undoStack.size() > kMaxUndo) undoStack.pop_front();
    size_t total = undoMemoryBytes();
    while (total > undoBudgetBytes && undoStack.size() > kMinUndo) {
        total -= undoStack.front().bytes;
        undoStack.pop_front();
    }
}

void Document::checkpoint(const std::string& label) {
    commitEdit(); // an edit still open keeps its pre-edit state as its own step
    undoStack.push_back(snapshot(label));
    undoStack.back().bytes = approxMemoryBytes(data);
    redoStack.clear();
    trimUndo();
    dirty = true;
}

void Document::beginEdit(const std::string& label) {
    finishEdit();
    if (!openEdit) openEdit = snapshot(label);
}

void Document::beginMachineEdit(const std::string& label, const StateMachine& before) {
    finishEdit();
    if (openEdit) return;
    openEdit = snapshot(label);
    openEdit->machine = before;
}

void Document::beginExtrasEdit(const std::string& label, const Extras& before) {
    finishEdit();
    if (openEdit) return;
    openEdit = snapshot(label);
    openEdit->extras = before;
}

static bool sameExtras(const Document::Extras& a, const Document::Extras& b) {
    return a.references == b.references && a.audioTracks == b.audioTracks && a.previewLayers == b.previewLayers &&
           a.ragdoll == b.ragdoll && rootMotionToJson(a.rootMotion) == rootMotionToJson(b.rootMotion);
}

static std::string fingerprint(const SkeletonData& d) {
    JsonWriteOptions o; o.pretty = false;
    return writeSkeletonJson(d, o);
}

void Document::commitEdit() {
    editEnding = false;
    if (!openEdit) return;
    // A gesture that changed nothing (a click on a slider) must not become an undo step.
    // The binary form is about 20x faster to write; it does not hold every editor field, so only when it is the same
    // is the full JSON compared.
    if (sameExtras(openEdit->extras, extras()) && writeStateMachine(openEdit->machine, false) == writeStateMachine(stateMachine, false) && writeSkeletonBinary(openEdit->data) == writeSkeletonBinary(data) && fingerprint(openEdit->data) == fingerprint(data)) {
        openEdit.reset();
        return;
    }
    openEdit->bytes = approxMemoryBytes(openEdit->data);
    undoStack.push_back(std::move(*openEdit));
    openEdit.reset();
    redoStack.clear();
    trimUndo();
    dirty = true;
}

void Document::cancelEdit() { editEnding = false; openEdit.reset(); }

void Document::restore(Snapshot&& s) {
    const Animation* open = currentAnimation();
    const std::string name = open ? open->name : std::string();
    const size_t count = data.animations.size();
    data = std::move(s.data);
    poses = std::move(s.poses);
    stateMachine = std::move(s.machine);
    selection = std::move(s.selection);
    references = std::move(s.extras.references);
    audioTracks = std::move(s.extras.audioTracks);
    previewLayers = std::move(s.extras.previewLayers);
    rootMotion = std::move(s.extras.rootMotion);
    ragdoll = std::move(s.extras.ragdoll);
    if (open) {
        if (const int same = data.findAnimation(name); same >= 0) animation = same;
        else if (count != data.animations.size()) animation = s.animation; // it was made by this step: back to the one before it
    }
    clearPending();
    dirty = true;
    validateSelection();
}

void Document::undo() {
    commitEdit();
    if (undoStack.empty()) return;
    Snapshot s = std::move(undoStack.back());
    undoStack.pop_back();
    redoStack.push_back(snapshot(s.label));
    redoStack.back().bytes = s.bytes;
    restore(std::move(s));
}

void Document::redo() {
    if (redoStack.empty()) return;
    Snapshot s = std::move(redoStack.back());
    redoStack.pop_back();
    undoStack.push_back(snapshot(s.label));
    undoStack.back().bytes = s.bytes;
    restore(std::move(s));
}

// ---- pose ----

Animation* Document::currentAnimation() {
    return animation >= 0 && animation < (int)data.animations.size() ? &data.animations[animation] : nullptr;
}

float Document::animationDuration() {
    Animation* a = currentAnimation();
    return a ? a->duration() : 0;
}

float Document::playDuration() {
    const float own = animationDuration();
    if (own > 0 || !currentAnimation()) return own;
    float longest = 0;
    for (const PreviewLayer& l : previewLayers)
        if (const int ai = data.findAnimation(l.animation); l.on && l.alpha > 0 && ai >= 0) longest = std::max(longest, data.animations[ai].duration());
    return longest;
}

void Document::setTime(float t) {
    if (t != time) clearPending();
    time = std::max(0.0f, t);
}

void Document::setMode(Mode m) {
    if (m == mode) return;
    commitEdit();
    mode = m;
    playing = false;
    clearPending();
    if (m == Mode::Animate && animation < 0 && !data.animations.empty()) animation = 0;
    if (m == Mode::Setup && (tool == Tool::Pose)) tool = Tool::Rotate;
}

void Document::updatePose(float physicsDelta) {
    if (skin < 0 || skin >= (int)data.skins.size()) skin = 0;
    if (sk.needsRebuild(data)) {
        sk.skin = skin;
        sk.build(data);
        if (ragdollRun) ragdollRun->configure(data, ragdoll); // it must not hold bones that are gone
    } else if (sk.skin != skin) {
        sk.skin = skin;
        sk.updateCacheOrder();
    } else {
        // Constraint order/targets and inherit flags can change without changing counts.
        sk.updateCacheOrder();
    }
    Animation* anim = mode == Mode::Animate ? currentAnimation() : nullptr;
    const bool limp = ragdollRun && ragdollRun->active();
    // Stopped with Simulate off (or Deterministic on): the physics is re-run from frame 0 up to the current frame.
    if (anim && !playing && !limp && !sk.physics.empty() && (deterministic || !simulate) && (time != simTime || animation != simAnim || simInvalid)) {
        const float step = 1.0f / 60;
        int steps = std::min(600, (int)std::floor(time / step));
        sk.time = 0;
        sk.setToSetupPose();
        applyAnimation(*anim, sk, 0, 0, false, nullptr, 1, MixBlend::Setup);
        sk.updateWorldTransform(Physics::Reset);
        for (int i = 1; i <= steps; i++) {
            sk.setToSetupPose();
            applyAnimation(*anim, sk, (i - 1) * step, i * step, false, nullptr, 1, MixBlend::Setup);
            sk.update(step);
            sk.updateWorldTransform(Physics::Update);
        }
        simTime = time; simAnim = animation; simInvalid = false;
    }
    if (anim) applyLayered(sk, time);
    else sk.setToSetupPose();
    for (auto& [bi, p] : pending) {
        if (bi >= (int)sk.bones.size()) continue;
        Bone& b = sk.bones[bi];
        if (p.channels & (int)Channel::Rotate) b.rotation = p.rotation;
        if (p.channels & (int)Channel::Translate) { b.x = p.x; b.y = p.y; }
        if (p.channels & (int)Channel::Scale) { b.scaleX = p.sx; b.scaleY = p.sy; }
        if (p.channels & (int)Channel::Shear) { b.shearX = p.shx; b.shearY = p.shy; }
    }
    for (auto& [key, pd] : pendingDeform) { // show unkeyed vertex moves until keyed or the time changes
        if (key.first >= (int)sk.slots.size()) continue;
        sk.slots[key.first].deform = pd.offsets;
        sk.slots[key.first].deformFor = key.second;
    }
    if (ragdollRun) {
        ragdollRun->update(sk, ragdollDelta);
        if (limp) physicsDelta = ragdollDelta;
        ragdollDelta = 0;
    }
    sk.update(physicsDelta);
    Physics phys = Physics::None;
    if (mode == Mode::Animate) phys = playing ? Physics::Update : Physics::Pose;
    if (limp) phys = Physics::Update; // hair and capes swing with the body
    sk.updateWorldTransform(phys);
}

// ---- selection ----

bool Document::isSelected(const Sel& s) const {
    return std::find(selection.begin(), selection.end(), s) != selection.end();
}

bool Document::moveBone(int bone, int target, bool after) {
    int n = (int)data.bones.size();
    if (bone <= 0 || bone >= n || target <= 0 || target >= n || bone == target || data.bones[bone].parent != data.bones[target].parent) return false;
    std::string name = data.bones[bone].name;
    checkpoint("Move bone");
    if (!data.moveBone(bone, target, after)) return false;
    selection = {{SelType::Bone, data.findBone(name), ""}};
    sk = Skeleton(); // bone indices changed: rebuild the runtime skeleton
    clearPending();
    updatePose();
    dirty = true;
    return true;
}

bool Document::moveSlotNextTo(int slot, int target, bool after) {
    int n = (int)data.slots.size();
    if (slot < 0 || slot >= n || target < 0 || target >= n || slot == target) return false;
    if (data.slots[slot].bone != data.slots[target].bone) reparentSlot(slot, data.slots[target].bone); // keeps its place on screen
    int to = after ? (slot < target ? target : target + 1) : (slot < target ? target - 1 : target);
    if (to == slot) return true; // already there (only the bone may have changed)
    checkpoint("Draw order");
    data.moveSlot(slot, to);
    selection = {{SelType::Slot, std::max(0, std::min(n - 1, to)), ""}};
    sk = Skeleton();
    clearPending();
    updatePose();
    dirty = true;
    return true;
}

void Document::selectAll() {
    selection.clear();
    for (size_t i = 0; i < data.bones.size(); i++)
        if (data.bones[i].visible) selection.push_back({SelType::Bone, (int)i, ""});
    for (size_t i = 0; i < data.slots.size(); i++)
        if (data.slots[i].visible) selection.push_back({SelType::Slot, (int)i, ""});
}

void Document::selectRange(const Sel& from, const Sel& to, const std::vector<Sel>& order, bool keepExisting) {
    auto a = std::find(order.begin(), order.end(), from), b = std::find(order.begin(), order.end(), to);
    if (a == order.end() || b == order.end()) { select(to, keepExisting); return; }
    if (!keepExisting) selection.clear();
    for (auto it = std::min(a, b); it <= std::max(a, b); ++it)
        if (!isSelected(*it)) selection.push_back(*it);
}

void Document::select(const Sel& s, bool additive) {
    if (!additive) selection.clear();
    auto it = std::find(selection.begin(), selection.end(), s);
    if (it != selection.end()) {
        if (additive) selection.erase(it);
        return;
    }
    if (s.type != SelType::None) selection.push_back(s);
}

std::vector<int> Document::selectedBones() const {
    std::vector<int> r;
    for (auto& s : selection)
        if (s.type == SelType::Bone) r.push_back(s.index);
    return r;
}

std::vector<int> Document::selectedSlots() const {
    std::vector<int> r;
    for (auto& s : selection)
        if (s.type == SelType::Slot || s.type == SelType::Attachment) r.push_back(s.index);
    return r;
}

int Document::selectionSlot() const {
    Sel p = primary();
    return p.type == SelType::Slot || p.type == SelType::Attachment ? p.index : -1;
}

std::vector<char> Document::constrainedBones() const {
    std::vector<char> on(data.bones.size(), 0);
    auto mark = [&](int b) { if (b >= 0 && b < (int)on.size()) on[b] = 1; };
    for (const auto& c : data.ik) for (int b : c.bones) mark(b);
    for (const auto& c : data.transforms) for (int b : c.bones) mark(b);
    for (const auto& c : data.paths) for (int b : c.bones) mark(b);
    for (const auto& c : data.physics) mark(c.bone);
    return on;
}

std::vector<std::pair<int, int>> Document::selectedParentLinks() const {
    std::vector<std::pair<int, int>> out;
    for (int b : selectedBones()) {
        if (b < 0 || b >= (int)data.bones.size()) continue;
        int p = data.bones[b].parent;
        if (p >= 0 && p < (int)data.bones.size() && std::find(out.begin(), out.end(), std::make_pair(b, p)) == out.end()) out.push_back({b, p});
    }
    return out;
}

void Document::validateSelection() {
    std::vector<Sel> keep;
    for (auto& s : selection) {
        bool ok = true;
        switch (s.type) {
        case SelType::Bone: ok = s.index >= 0 && s.index < (int)data.bones.size(); break;
        case SelType::Slot: ok = s.index >= 0 && s.index < (int)data.slots.size(); break;
        case SelType::Attachment:
            ok = s.index >= 0 && s.index < (int)data.slots.size() && (data.findAttachment(skin, s.index, s.name) || isPlaceholder(s.index, s.name));
            break;
        case SelType::Ik: ok = s.index < (int)data.ik.size(); break;
        case SelType::Transform: ok = s.index < (int)data.transforms.size(); break;
        case SelType::Path: ok = s.index < (int)data.paths.size(); break;
        case SelType::Physics: ok = s.index < (int)data.physics.size(); break;
        case SelType::Slider: ok = s.index < (int)data.sliders.size(); break;
        case SelType::Skin: ok = s.index < (int)data.skins.size(); break;
        case SelType::Animation: ok = s.index < (int)data.animations.size(); break;
        case SelType::Event: ok = s.index < (int)data.events.size(); break;
        default: break;
        }
        if (ok) keep.push_back(s);
    }
    selection = keep;
    if (animation >= (int)data.animations.size()) animation = data.animations.empty() ? -1 : 0;
}

// ---- bone edits ----

Document::LocalPose Document::bonePose(int bi) const {
    if (mode == Mode::Setup || bi >= (int)sk.bones.size()) {
        const BoneData& b = data.bones[bi];
        return {b.rotation, b.x, b.y, b.scaleX, b.scaleY, b.shearX, b.shearY};
    }
    const Bone& b = sk.bones[bi];
    return {b.rotation, b.x, b.y, b.scaleX, b.scaleY, b.shearX, b.shearY};
}

void Document::compensate(int bi, const Skeleton& before) {
    Skeleton after(data);
    after.updateWorldTransform(Physics::None);
    if (boneCompensation) {
        // Direct children keep their world pose; their descendants then follow them unchanged.
        for (size_t c = 0; c < data.bones.size(); c++) {
            if (data.bones[c].parent != bi) continue;
            Bone& cb = after.bones[c];
            (WorldMatrix&)cb = before.bones[c];
            cb.updateAppliedTransform(after);
            BoneData& bd = data.bones[c];
            bd.x = cb.ax; bd.y = cb.ay; bd.rotation = cb.arotation;
            bd.scaleX = cb.ascaleX; bd.scaleY = cb.ascaleY; bd.shearX = cb.ashearX; bd.shearY = cb.ashearY;
        }
    }
    if (imageCompensation) {
        const Bone& ob = before.bones[bi];
        const Bone& nb = after.bones[bi];
        float dRot = ob.worldRotationX() - nb.worldRotationX();
        float rsx = nb.worldScaleX() > 1e-6f ? ob.worldScaleX() / nb.worldScaleX() : 1;
        float rsy = nb.worldScaleY() > 1e-6f ? ob.worldScaleY() / nb.worldScaleY() : 1;
        for (size_t si = 0; si < data.slots.size(); si++) {
            if (data.slots[si].bone != bi) continue;
            for (auto& sk2 : data.skins) {
                auto it = sk2.attachments.find((int)si);
                if (it == sk2.attachments.end()) continue;
                for (auto& [n, a] : it->second) {
                    if (a.type == AttachmentType::Region || a.type == AttachmentType::Point) {
                        Vec2 l = nb.worldToLocal(ob.localToWorld({a.x, a.y}));
                        a.x = l.x; a.y = l.y;
                        a.rotation += dRot;
                        if (a.type == AttachmentType::Region) { a.scaleX *= rsx; a.scaleY *= rsy; }
                    } else if (a.isVertex() && !a.isWeighted()) {
                        for (size_t i = 0; i + 1 < a.vertices.size(); i += 2) {
                            Vec2 l = nb.worldToLocal(ob.localToWorld({a.vertices[i], a.vertices[i + 1]}));
                            a.vertices[i] = l.x; a.vertices[i + 1] = l.y;
                        }
                        if (a.type == AttachmentType::Mesh) { Vec2 l = nb.worldToLocal(ob.localToWorld({a.x, a.y})); a.x = l.x; a.y = l.y; a.rotation += dRot; }
                    }
                }
            }
        }
    }
}

void Document::setBonePose(int bi, const LocalPose& p, int ch) {
    if (bi < 0 || bi >= (int)data.bones.size()) return;
    if (mode == Mode::Setup) {
        BoneData& b = data.bones[bi];
        const bool comp = boneCompensation || imageCompensation;
        Skeleton before;
        if (comp) { before.build(data); before.updateWorldTransform(Physics::None); }
        if (ch & (int)Channel::Rotate) b.rotation = p.rotation;
        if (ch & (int)Channel::Translate) { b.x = p.x; b.y = p.y; }
        if (ch & (int)Channel::Scale) { b.scaleX = p.sx; b.scaleY = p.sy; }
        if (ch & (int)Channel::Shear) { b.shearX = p.shx; b.shearY = p.shy; }
        dirty = true;
        if (comp) compensate(bi, before);
        return;
    }
    Pending& pd = pending[bi];
    if (!pd.channels) {
        LocalPose cur = bonePose(bi);
        pd.rotation = cur.rotation; pd.x = cur.x; pd.y = cur.y; pd.sx = cur.sx; pd.sy = cur.sy; pd.shx = cur.shx; pd.shy = cur.shy;
    }
    pd.channels |= ch;
    if (ch & (int)Channel::Rotate) pd.rotation = p.rotation;
    if (ch & (int)Channel::Translate) { pd.x = p.x; pd.y = p.y; }
    if (ch & (int)Channel::Scale) { pd.sx = p.sx; pd.sy = p.sy; }
    if (ch & (int)Channel::Shear) { pd.shx = p.shx; pd.shy = p.shy; }
    if (autoKey) keyBone(bi, ch);
}

void Document::poseDrag(int bi, const LocalPose& start, Vec2 startOrigin, Vec2 grab, Vec2 mouse) {
    if (bi < 0 || bi >= (int)sk.bones.size()) return;
    LocalPose p = start;
    if (data.bones[bi].parent < 0) { // nothing to turn about: the root moves
        Vec2 l = sk.bones[bi].worldToParent(sk, startOrigin + (mouse - grab));
        p.x = l.x; p.y = l.y;
        setBonePose(bi, p, (int)Channel::Translate);
        return;
    }
    // Turn about the bone's own joint by the angle the mouse has swept around it.
    float a0 = atan2Deg(grab.y - startOrigin.y, grab.x - startOrigin.x);
    float a1 = atan2Deg(mouse.y - startOrigin.y, mouse.x - startOrigin.x);
    float d = wrapDeg(a1 - a0);
    const WorldMatrix& pm = sk.parentMatrix(bi);
    bool reflect = pm.a * pm.d - pm.b * pm.c < 0; // a mirrored parent flips the sense of rotation
    p.rotation = start.rotation + (reflect ? -d : d);
    setBonePose(bi, p, (int)Channel::Rotate);
}

static float frameTime(float t, float fps) { return fps > 0 ? std::round(t * fps) / fps : t; }

void Document::putKey(TimelineType type, int target, const std::function<void(Key&)>& write, const std::string& skinName, const std::string& attachment) {
    if (Animation* an = currentAnimation()) writeKey(an->get(type, target, skinName, attachment), frameTime(time, data.fps), newKeyCurve, write);
}

void Document::keyBone(int bi, int ch) {
    if (bi < 0 || bi >= (int)data.bones.size()) return;
    if (!currentAnimation()) {
        if (data.animations.empty()) createAnimation("animation");
        animation = 0;
    }
    Animation& an = *currentAnimation();
    const BoneData& s = data.bones[bi];
    LocalPose p = bonePose(bi);
    auto it = pending.find(bi);
    if (it != pending.end()) {
        const Pending& pd = it->second;
        if (pd.channels & (int)Channel::Rotate) p.rotation = pd.rotation;
        if (pd.channels & (int)Channel::Translate) { p.x = pd.x; p.y = pd.y; }
        if (pd.channels & (int)Channel::Scale) { p.sx = pd.sx; p.sy = pd.sy; }
        if (pd.channels & (int)Channel::Shear) { p.shx = pd.shx; p.shy = pd.shy; }
    }
    if (adjust && !adjustKeys.empty()) {
        // Adjust: the edit's change (new value minus what the animation gives now) is added to every selected key of that property.
        auto shiftKeys = [&](TimelineType type, int vc, const float* now, bool ratio) {
            Timeline* cur = nullptr;
            for (auto& tl : an.timelines) if (tl.type == type && tl.target == bi) cur = &tl;
            float old[2] = {ratio ? 1.0f : 0.0f, ratio ? 1.0f : 0.0f}; // what the animation gives now, read before any key moves
            if (cur) for (int v = 0; v < vc; v++) old[v] = timelineValue(*cur, v, time);
            for (auto& [ti, ki] : adjustKeys) {
                if (ti < 0 || ti >= (int)an.timelines.size()) continue;
                Timeline& tl = an.timelines[ti];
                if (tl.type != type || tl.target != bi || ki < 0 || ki >= (int)tl.keys.size()) continue;
                for (int v = 0; v < vc; v++) {
                    if (ratio) tl.keys[ki].v[v] *= old[v] != 0 ? now[v] / old[v] : 1.0f;
                    else tl.keys[ki].v[v] += now[v] - old[v];
                }
            }
        };
        if (ch & (int)Channel::Rotate) { float n[1] = {p.rotation - s.rotation}; shiftKeys(TimelineType::Rotate, 1, n, false); }
        if (ch & (int)Channel::Translate) { float n[2] = {p.x - s.x, p.y - s.y}; shiftKeys(TimelineType::Translate, 2, n, false); }
        if (ch & (int)Channel::Scale) { float n[2] = {s.scaleX != 0 ? p.sx / s.scaleX : 0, s.scaleY != 0 ? p.sy / s.scaleY : 0}; shiftKeys(TimelineType::Scale, 2, n, true); }
        if (ch & (int)Channel::Shear) { float n[2] = {p.shx - s.shearX, p.shy - s.shearY}; shiftKeys(TimelineType::Shear, 2, n, false); }
        if (it != pending.end()) { it->second.channels &= ~ch; if (!it->second.channels) pending.erase(it); }
        dirty = true;
        return;
    }
    if (ch & (int)Channel::Rotate) putKey(TimelineType::Rotate, bi, [&](Key& k) { k.v[0] = p.rotation - s.rotation; });
    if (ch & (int)Channel::Translate) putKey(TimelineType::Translate, bi, [&](Key& k) { k.v[0] = p.x - s.x; k.v[1] = p.y - s.y; });
    if (ch & (int)Channel::Scale)
        putKey(TimelineType::Scale, bi, [&](Key& k) {
            k.v[0] = s.scaleX != 0 ? p.sx / s.scaleX : 0;
            k.v[1] = s.scaleY != 0 ? p.sy / s.scaleY : 0;
        });
    if (ch & (int)Channel::Shear) putKey(TimelineType::Shear, bi, [&](Key& k) { k.v[0] = p.shx - s.shearX; k.v[1] = p.shy - s.shearY; });
    if (it != pending.end()) {
        it->second.channels &= ~ch;
        if (!it->second.channels) pending.erase(it);
    }
    dirty = true;
}

void Document::keyBoneIfAuto(int bi, int ch) { if (mode == Mode::Animate && autoKey) keyBone(bi, ch); }

int Document::keyState(int target, bool slot) const {
    if (slot)
        for (auto& [key, pd] : pendingDeform) if (key.first == target) return 3;
    if (animation < 0 || animation >= (int)data.animations.size()) return 0;
    float t = frameTime(time, data.fps);
    int state = 0;
    for (auto& tl : data.animations[animation].timelines) {
        if (tl.target != target) continue;
        bool isSlot = tl.type == TimelineType::Attachment || tl.type == TimelineType::RGBA || tl.type == TimelineType::RGB ||
                      tl.type == TimelineType::Alpha || tl.type == TimelineType::RGBA2 || tl.type == TimelineType::RGB2 ||
                      tl.type == TimelineType::Deform; // a mesh deform marks its slot too, as in Spine
        bool isBone = tl.type == TimelineType::Rotate || tl.type == TimelineType::Translate || tl.type == TimelineType::TranslateX ||
                      tl.type == TimelineType::TranslateY || tl.type == TimelineType::Scale || tl.type == TimelineType::ScaleX ||
                      tl.type == TimelineType::ScaleY || tl.type == TimelineType::Shear || tl.type == TimelineType::ShearX ||
                      tl.type == TimelineType::ShearY;
        if (slot ? !isSlot : !isBone) continue;
        if (tl.findKey(t) >= 0) return 2;
        if (!tl.keys.empty()) state = 1;
    }
    return state;
}

std::string Document::skinNameFor(int slot, const std::string& attachment) const {
    int s = skin >= 0 && skin < (int)data.skins.size() && data.skins[skin].get(slot, attachment) ? skin : 0;
    return data.skins.empty() ? std::string("default") : data.skins[s].name;
}

void Document::setDeform(int slot, const std::string& attachment, const std::vector<float>& offsets) {
    if (!currentAnimation()) return;
    std::string skinName = skinNameFor(slot, attachment);
    if (autoKey) {
        putKey(TimelineType::Deform, slot, [&](Key& k) { k.deform = offsets; }, skinName, attachment);
        pendingDeform.erase({slot, attachment});
    } else pendingDeform[{slot, attachment}] = {skinName, offsets};
    dirty = true;
}

void Document::keyDeform(int slot, const std::string& attachment) {
    auto it = pendingDeform.find({slot, attachment});
    if (it == pendingDeform.end() || !currentAnimation()) return;
    putKey(TimelineType::Deform, slot, [&](Key& k) { k.deform = it->second.offsets; }, it->second.skin, attachment);
    pendingDeform.erase(it);
    dirty = true;
}

int Document::deformKeyState(int slot, const std::string& attachment) const {
    if (pendingDeform.count({slot, attachment})) return 3;
    if (animation < 0 || animation >= (int)data.animations.size()) return 0;
    float t = frameTime(time, data.fps);
    int state = 0;
    for (auto& tl : data.animations[animation].timelines) {
        if (tl.type != TimelineType::Deform || tl.target != slot || tl.attachment != attachment) continue;
        if (tl.findKey(t) >= 0) return 2;
        if (!tl.keys.empty()) state = 1;
    }
    return state;
}

bool Document::hasKey(int bi, TimelineType t) const {
    if (animation < 0 || animation >= (int)data.animations.size()) return false;
    for (auto& tl : data.animations[animation].timelines)
        if (tl.type == t && tl.target == bi) return tl.findKey(frameTime(time, data.fps)) >= 0;
    return false;
}

void Document::keySlotColor(int si) {
    if (!currentAnimation()) return;
    const Color& c = sk.slots[si].color;
    putKey(TimelineType::RGBA, si, [&](Key& k) { k.v[0] = c.r; k.v[1] = c.g; k.v[2] = c.b; k.v[3] = c.a; });
    dirty = true;
}

void Document::keySlotAttachment(int si) {
    if (!currentAnimation()) return;
    currentAnimation()->get(TimelineType::Attachment, si).setKey(frameTime(time, data.fps)).str = sk.slots[si].attachment;
    dirty = true;
}

void Document::setSlotAttachment(int si, const std::string& name) {
    if (mode == Mode::Setup) {
        data.slots[si].attachment = name;
    } else {
        if (!currentAnimation()) return;
        currentAnimation()->get(TimelineType::Attachment, si).setKey(frameTime(time, data.fps)).str = name;
    }
    dirty = true;
}

// "arm2" before "arm10": digits compare as numbers, letters without case.
static bool naturalLess(const std::string& a, const std::string& b) {
    size_t i = 0, j = 0;
    auto digit = [](char c) { return c >= '0' && c <= '9'; };
    while (i < a.size() && j < b.size()) {
        if (digit(a[i]) && digit(b[j])) {
            while (i < a.size() && a[i] == '0') i++;
            while (j < b.size() && b[j] == '0') j++;
            size_t ie = i, je = j;
            while (ie < a.size() && digit(a[ie])) ie++;
            while (je < b.size() && digit(b[je])) je++;
            if (ie - i != je - j) return ie - i < je - j;
            if (int c = a.compare(i, ie - i, b, j, je - j)) return c < 0;
            i = ie; j = je;
            continue;
        }
        const int ca = std::tolower((unsigned char)a[i]), cb = std::tolower((unsigned char)b[j]);
        if (ca != cb) return ca < cb;
        i++; j++;
    }
    if ((i < a.size()) != (j < b.size())) return j < b.size();
    return a < b; // the same but for case or leading zeros
}

int Document::swapImages(const std::vector<int>& slots, int dir, std::string& message) {
    message = "Select an image first";
    if (mode == Mode::Animate && !currentAnimation()) { message = "Create an animation first"; return 0; }
    scanImages(); // images added to the folder since the last look count too
    int changed = 0;
    for (int si : slots) {
        if (si < 0 || si >= (int)data.slots.size() || si >= (int)sk.slots.size()) continue;
        const Attachment* shown = sk.attachmentFor(sk.slots[si]);
        if (!shown || (shown->type != AttachmentType::Region && shown->type != AttachmentType::Mesh && shown->type != AttachmentType::LinkedMesh)) continue;
        if (shown->seqCount > 0) { if (!changed) message = "This attachment is a frame sequence: key its sequence instead"; continue; }
        const Attachment cur = *shown;
        const std::string path = cur.imagePath();
        auto folderOf = [](const std::string& p) { const size_t s = p.rfind('/'); return s == std::string::npos ? std::string() : p.substr(0, s + 1); };
        const std::string folder = folderOf(path);
        std::vector<std::string> list;
        for (auto& n : imageNames) if (folderOf(n) == folder) list.push_back(n);
        std::sort(list.begin(), list.end(), naturalLess);
        list.erase(std::unique(list.begin(), list.end()), list.end()); // arm.png next to arm.jpg
        const int n = (int)list.size();
        int at = (int)(std::find(list.begin(), list.end(), path) - list.begin());
        if (n == 0 || (n == 1 && at == 0)) { if (!changed) message = "No other images in this image's folder"; continue; }
        at = at == n ? (dir > 0 ? 0 : n - 1) : (at + (dir > 0 ? 1 : n - 1)) % n;
        const std::string next = list[at];

        // An attachment of this slot that already shows the image, in the active skin or the default one.
        std::string name;
        const std::string skinName = skinNameFor(si, cur.name);
        Skin* home = &data.skins[std::max(0, data.findSkin(skinName))];
        for (Skin* s : {home, &data.defaultSkin()}) {
            auto it = s->attachments.find(si);
            if (it == s->attachments.end() || !name.empty()) continue;
            for (auto& [an, a] : it->second)
                if (a.imagePath() == next && a.seqCount == 0 && (a.type == AttachmentType::Region || a.type == AttachmentType::Mesh || a.type == AttachmentType::LinkedMesh)) { name = an; break; }
        }
        if (!changed) checkpoint(dir > 0 ? "Next image" : "Previous image");
        if (name.empty()) { // a copy of the shown attachment with the next image, in the same place
            Attachment a = cur;
            name = next;
            for (int i = 2; home->get(si, name) || data.defaultSkin().get(si, name); i++) name = next + "_" + std::to_string(i);
            a.name = name;
            a.path = name == next ? "" : next;
            int w = 0, h = 0, ow = 0, oh = 0;
            if (loadImageFileSize(imageFileFor(next), w, h)) {
                // An image shown at half its pixel size keeps that scale with the next one.
                const bool known = loadImageFileSize(imageFileFor(path), ow, oh) && ow > 0 && oh > 0;
                a.width = known ? cur.width * w / ow : (float)w;
                a.height = known ? cur.height * h / oh : (float)h;
            }
            home->set(si, a);
        }
        setSlotAttachment(si, name);
        for (auto& s : selection) if (s.type == SelType::Attachment && s.index == si) s.name = name;
        message = next + "  (" + std::to_string(at + 1) + " / " + std::to_string(n) + ")";
        changed++;
    }
    if (changed) updatePose();
    return changed;
}

void Document::setSlotColor(int si, const Color& c) {
    if (mode == Mode::Setup) data.slots[si].color = c;
    else putKey(TimelineType::RGBA, si, [&](Key& k) { k.v[0] = c.r; k.v[1] = c.g; k.v[2] = c.b; k.v[3] = c.a; });
    dirty = true;
}

void Document::deleteKeysAt(float t, const std::vector<int>& bones) {
    Animation* an = currentAnimation();
    if (!an) return;
    t = frameTime(t, data.fps);
    for (auto& tl : an->timelines) {
        if (!bones.empty() && !(isBoneTimeline(tl.type) && std::find(bones.begin(), bones.end(), tl.target) != bones.end())) continue;
        int k = tl.findKey(t);
        if (k >= 0) tl.keys.erase(tl.keys.begin() + k);
    }
    an->timelines.erase(std::remove_if(an->timelines.begin(), an->timelines.end(), [](const Timeline& tl) { return tl.keys.empty(); }),
                        an->timelines.end());
}

// ---- structure ----

// Local transform for a child of `parent` given world origin/direction/length (normal inherit).
static void localFromWorld(const Skeleton& sk, int parent, Vec2 start, Vec2 end, BoneData& b) {
    const WorldMatrix& p = parent >= 0 ? (const WorldMatrix&)sk.bones[parent] : sk.rootMatrix;
    float det = p.a * p.d - p.b * p.c;
    float id = std::fabs(det) < 1e-9f ? 0 : 1 / det;
    float dx = start.x - p.worldX, dy = start.y - p.worldY;
    b.x = (dx * p.d - dy * p.b) * id;
    b.y = (dy * p.a - dx * p.c) * id;
    Vec2 dir = end - start;
    float len = dir.len();
    if (len < 1e-3f) { b.length = 0; return; }
    float lx = (dir.x * p.d - dir.y * p.b) * id, ly = (dir.y * p.a - dir.x * p.c) * id;
    b.rotation = atan2Deg(ly, lx);
    float c = cosDeg(b.rotation), s = sinDeg(b.rotation);
    float wx = p.a * c + p.b * s, wy = p.c * c + p.d * s;
    float unit = std::sqrt(wx * wx + wy * wy);
    b.length = unit > 1e-6f ? len / unit : len;
}

void Document::dropDeformKeys(int slot, const std::string& attachment) {
    for (auto& an : data.animations)
        an.timelines.erase(std::remove_if(an.timelines.begin(), an.timelines.end(), [&](const Timeline& t) {
            return t.type == TimelineType::Deform && t.target == slot && t.attachment == attachment; }), an.timelines.end());
}

void Document::dropMeshBindings(int slot, Attachment& mesh) {
    if (mesh.isWeighted()) unbindWeights(mesh, sk, data.slots[slot].bone);
    dropDeformKeys(slot, mesh.name);
}

bool Document::subdivideMesh(int slot, const std::string& name) {
    int owner = -1;
    for (int s : {skin, 0})
        if (owner < 0 && s >= 0 && s < (int)data.skins.size() && data.skins[s].get(slot, name)) owner = s;
    if (owner < 0) return false;
    {
        const Attachment& a = *data.skins[owner].get(slot, name);
        if (a.type != AttachmentType::Mesh || a.triangles.empty() || a.hullLength < 3 || a.vertexCount() > 2500) return false;
    }
    checkpoint("Subdivide mesh");
    Attachment& a = *data.skins[owner].get(slot, name);
    const size_t oldLength = (size_t)a.deformLength();
    const std::vector<DeformSource> sources = osteon::subdivideMesh(a);
    // The deform keys of this mesh, and of the linked meshes that share its geometry.
    const std::string ownerName = data.skins[owner].name;
    auto shares = [&](const std::string& skinName, const std::string& att) {
        if (att == name && skinName == ownerName) return true;
        for (const Skin& s : data.skins)
            if (const Attachment* l = s.name == skinName ? s.get(slot, att) : nullptr)
                return l->type == AttachmentType::LinkedMesh && l->parentMesh == name && (l->parentSkin.empty() ? owner == 0 : l->parentSkin == ownerName);
        return false;
    };
    for (Animation& an : data.animations)
        for (Timeline& t : an.timelines)
            if (t.type == TimelineType::Deform && t.target == slot && shares(t.skin, t.attachment))
                for (Key& k : t.keys) if (k.deform.size() == oldLength) k.deform = remapDeform(k.deform, sources);
    for (auto& [at, p] : pendingDeform)
        if (at.first == slot && shares(p.skin, at.second) && p.offsets.size() == oldLength) p.offsets = remapDeform(p.offsets, sources);
    updatePose();
    return true;
}

bool Document::deleteMeshVertices(int slot, const std::string& name, std::vector<int> idx) {
    Attachment* a = nullptr;
    for (int s : {skin, 0})
        if (!a && s >= 0 && s < (int)data.skins.size()) a = data.skins[s].get(slot, name);
    if (!a || a->type != AttachmentType::Mesh || a->isWeighted() || idx.empty()) return false;
    std::sort(idx.begin(), idx.end());
    idx.erase(std::unique(idx.begin(), idx.end()), idx.end());
    int hullGone = 0;
    for (int i : idx) { if (i < 0 || i >= a->vertexCount()) return false; if (i < a->hullLength) hullGone++; }
    if (a->vertexCount() - (int)idx.size() < 3 || a->hullLength - hullGone < 3) return false;
    checkpoint("Delete vertices");
    for (int s : {skin, 0})
        if (s >= 0 && s < (int)data.skins.size()) if (Attachment* p = data.skins[s].get(slot, name)) { a = p; break; }
    for (auto it = idx.rbegin(); it != idx.rend(); ++it) {
        a->vertices.erase(a->vertices.begin() + *it * 2, a->vertices.begin() + *it * 2 + 2);
        a->uvs.erase(a->uvs.begin() + *it * 2, a->uvs.begin() + *it * 2 + 2);
    }
    a->worldVerticesLength = (int)a->vertices.size();
    a->hullLength -= hullGone;
    if (hullGone > 0) {
        // Removing a hull vertex joins its neighbours, which can leave other vertices outside the outline. Those would be
        // dropped from the mesh, so they join the hull instead (ordered around the middle) when that gives a clean outline.
        const int H = a->hullLength, n = a->vertexCount();
        std::vector<float> poly(a->vertices.begin(), a->vertices.begin() + H * 2);
        std::vector<int> outside;
        for (int j = H; j < n; j++)
            if (!pointInPolygon(poly, a->vertices[j * 2], a->vertices[j * 2 + 1])) outside.push_back(j);
        if (!outside.empty()) {
            std::vector<int> ring;
            for (int j = 0; j < H; j++) ring.push_back(j);
            ring.insert(ring.end(), outside.begin(), outside.end());
            float cx = 0, cy = 0;
            for (int j : ring) { cx += a->vertices[j * 2]; cy += a->vertices[j * 2 + 1]; }
            cx /= ring.size(); cy /= ring.size();
            std::sort(ring.begin(), ring.end(), [&](int x, int y) {
                return std::atan2(a->vertices[x * 2 + 1] - cy, a->vertices[x * 2] - cx) < std::atan2(a->vertices[y * 2 + 1] - cy, a->vertices[y * 2] - cx);
            });
            auto orient = [&](int i, int j, int k) {
                return (a->vertices[j * 2] - a->vertices[i * 2]) * (a->vertices[k * 2 + 1] - a->vertices[i * 2 + 1]) -
                       (a->vertices[j * 2 + 1] - a->vertices[i * 2 + 1]) * (a->vertices[k * 2] - a->vertices[i * 2]);
            };
            bool simple = true;
            const int m = (int)ring.size();
            for (int e = 0; e < m && simple; e++)
                for (int f = e + 2; f < m && simple; f++) {
                    if (e == 0 && f == m - 1) continue; // adjacent through the wrap
                    int a0 = ring[e], a1 = ring[(e + 1) % m], b0 = ring[f], b1 = ring[(f + 1) % m];
                    if (orient(a0, a1, b0) * orient(a0, a1, b1) < 0 && orient(b0, b1, a0) * orient(b0, b1, a1) < 0) simple = false;
                }
            if (simple) {
                std::vector<char> used(n, 0);
                std::vector<float> nv, nuv;
                for (int j : ring) { used[j] = 1; nv.push_back(a->vertices[j * 2]); nv.push_back(a->vertices[j * 2 + 1]); nuv.push_back(a->uvs[j * 2]); nuv.push_back(a->uvs[j * 2 + 1]); }
                for (int j = 0; j < n; j++)
                    if (!used[j]) { nv.push_back(a->vertices[j * 2]); nv.push_back(a->vertices[j * 2 + 1]); nuv.push_back(a->uvs[j * 2]); nuv.push_back(a->uvs[j * 2 + 1]); }
                a->vertices = nv;
                a->uvs = nuv;
                a->hullLength = m;
            }
        }
    }
    a->triangles = triangulateMesh(a->vertices, a->hullLength);
    a->edges.clear();
    for (int h = 0; h < a->hullLength; h++) { a->edges.push_back(h); a->edges.push_back((h + 1) % a->hullLength); }
    dropDeformKeys(slot, name);
    return true;
}

static float frameTime(float t, float fps);

void Document::keyPhysics(TimelineType type, int target, float value) {
    if (!currentAnimation()) return;
    putKey(type, target, [&](Key& k) { k.v[0] = value; });
    dirty = true;
    simInvalid = true;
}

void Document::keyPhysicsReset(int target) {
    if (!currentAnimation()) return;
    currentAnimation()->get(TimelineType::PhysicsReset, target).setKey(frameTime(time, data.fps));
    dirty = true;
    simInvalid = true;
}

bool Document::hasPhysicsKey(TimelineType type, int target) const {
    if (animation < 0 || animation >= (int)data.animations.size()) return false;
    for (auto& tl : data.animations[animation].timelines)
        if (tl.type == type && tl.target == target && tl.findKey(frameTime(time, data.fps)) >= 0) return true;
    return false;
}

void Document::resetPhysics(int target) {
    osteon::resetPhysics(sk, target);
    if (mode == Mode::Animate && autoKey && currentAnimation()) { checkpoint("Key physics reset"); keyPhysicsReset(target); }
    simInvalid = true;
}

int Document::createBone(int parent, Vec2 ws, Vec2 we, const std::string& name) {
    checkpoint("New bone");
    BoneData b;
    b.name = data.uniqueBoneName(name);
    b.parent = parent;
    localFromWorld(sk, parent, ws, we, b);
    int idx = data.addBone(b);
    data.sortBones();
    idx = data.findBone(b.name);
    selection = {{SelType::Bone, idx, ""}};
    updatePose();
    return idx;
}

int Document::createBoneForSlots(int parent, Vec2 ws, Vec2 we, const std::vector<int>& slots) {
    std::vector<int> valid;
    for (int si : slots)
        if (si >= 0 && si < (int)data.slots.size() && std::find(valid.begin(), valid.end(), si) == valid.end()) valid.push_back(si);
    if (valid.empty()) return createBone(parent, ws, we);
    const int bi = createBone(parent, ws, we, data.slots[valid[0]].name); // its undo step covers the slots too
    for (int si : valid) moveSlotToBone(si, bi);
    updatePose();
    return bi;
}

int Document::splitBone(int bi, int parts, bool nested, bool fibonacci) {
    if (bi < 0 || bi >= (int)data.bones.size() || !(data.bones[bi].length > 0)) return -1;
    parts = std::max(2, std::min(parts, 32));
    checkpoint("Split bone");
    const float total = data.bones[bi].length;
    const std::string oname = data.bones[bi].name;
    // Piece lengths: equal, or following the Fibonacci sequence from long to short (3, 2, 1, 1 for four pieces).
    std::vector<float> weight(parts, 1.0f);
    if (fibonacci) {
        std::vector<float> fib = {1, 1};
        while ((int)fib.size() < parts) fib.push_back(fib[fib.size() - 1] + fib[fib.size() - 2]);
        for (int i = 0; i < parts; i++) weight[i] = fib[parts - 1 - i];
    }
    float sum = 0;
    for (float w : weight) sum += w;
    std::vector<float> len(parts), start(parts);
    float at = 0;
    for (int i = 0; i < parts; i++) { len[i] = total * weight[i] / sum; start[i] = at; at += len[i]; }

    // Setup-pose placement of the original, to put pieces of a non-nested split where they belong.
    Skeleton setupSk(data);
    setupSk.updateWorldTransform(Physics::None);
    const Bone& ob = setupSk.bones[bi];
    const BoneData orig = data.bones[bi];
    const int origParent = orig.parent;

    std::vector<std::string> names;
    int prev = bi;
    int lastIdx = bi;
    for (int i = 1; i < parts; i++) {
        BoneData nb = orig;
        nb.name = data.uniqueBoneName(oname + std::to_string(i + 1));
        nb.length = len[i];
        nb.skinRequired = false;
        if (nested) {
            nb.parent = prev;
            nb.x = len[i - 1]; nb.y = 0; nb.rotation = 0; nb.scaleX = nb.scaleY = 1; nb.shearX = nb.shearY = 0;
            nb.inherit = Inherit::Normal;
        } else { // shares the original's parent: same local pose, moved along the original bone
            nb.parent = origParent;
            Vec2 w = ob.localToWorld({start[i], 0});
            Vec2 l = ob.worldToParent(setupSk, w);
            nb.x = l.x; nb.y = l.y;
        }
        lastIdx = data.addBone(nb);
        prev = lastIdx;
        names.push_back(nb.name);
    }
    // The old children move to the last piece, keeping their world pose (it shares the original's axes, shifted along x).
    const float lastStart = start[parts - 1];
    for (int c = 0; c < lastIdx; c++)
        if (c != bi && data.bones[c].parent == bi && std::find(names.begin(), names.end(), data.bones[c].name) == names.end()) {
            data.bones[c].parent = lastIdx;
            data.bones[c].x -= lastStart;
        }
    data.bones[bi].length = len[0];
    data.sortBones();
    selection = {{SelType::Bone, data.findBone(names.back()), ""}};
    updatePose();
    return data.findBone(names.back());
}

int Document::createSlot(int bone, const std::string& name) {
    SlotData s;
    s.name = data.uniqueSlotName(name);
    s.bone = bone;
    return data.addSlot(s);
}

void Document::addRegionAttachment(int si, const std::string& image, Vec2 world, const std::string& attachmentName, bool intoActiveSkin) {
    Attachment a;
    a.type = AttachmentType::Region;
    a.name = attachmentName.empty() ? image : attachmentName;
    a.path = image;
    std::string file = imageFileFor(image);
    int w = 0, h = 0;
    if (!file.empty() && loadImageFileSize(file, w, h)) { a.width = (float)w; a.height = (float)h; }
    else { a.width = a.height = 64; }
    if (data.slots[si].bone >= (int)sk.bones.size()) updatePose(); // a bone made just now
    const Bone& b = sk.bones[data.slots[si].bone];
    Vec2 l = b.worldToLocal(world);
    a.x = l.x; a.y = l.y;
    // Keep the image upright and at 100% on screen regardless of the bone's world transform.
    a.rotation = -b.worldRotationX();
    float sx = b.worldScaleX(), sy = b.worldScaleY();
    if (sx > 1e-6f) a.scaleX = 1 / sx;
    if (sy > 1e-6f) a.scaleY = 1 / sy;
    (intoActiveSkin && skin >= 0 && skin < (int)data.skins.size() ? data.skins[skin] : data.defaultSkin()).set(si, a);
    data.slots[si].attachment = a.name;
}

void Document::setSubtreeVisible(int bone, bool visible) {
    if (bone < 0 || bone >= (int)data.bones.size()) return;
    checkpoint("Visibility");
    for (size_t i = 0; i < data.bones.size(); i++)
        if (data.isDescendant((int)i, bone)) data.bones[i].visible = visible;
    for (auto& s : data.slots)
        if (data.isDescendant(s.bone, bone)) s.visible = visible;
}

void Document::setSkinBone(int skinIndex, int bone, bool in) {
    if (skinIndex <= 0 || skinIndex >= (int)data.skins.size() || bone < 0 || bone >= (int)data.bones.size()) return;
    auto& v = data.skins[skinIndex].bones;
    bool has = std::find(v.begin(), v.end(), bone) != v.end();
    if (has == in) return;
    checkpoint(in ? "Add bone to skin" : "Remove bone from skin");
    if (in) v.push_back(bone);
    else v.erase(std::remove(v.begin(), v.end(), bone), v.end());
}

void Document::setSkinConstraint(int skinIndex, const std::string& name, bool in) {
    if (skinIndex <= 0 || skinIndex >= (int)data.skins.size() || name.empty()) return;
    auto& v = data.skins[skinIndex].constraints;
    bool has = std::find(v.begin(), v.end(), name) != v.end();
    if (has == in) return;
    checkpoint(in ? "Add constraint to skin" : "Remove constraint from skin");
    if (in) v.push_back(name);
    else v.erase(std::remove(v.begin(), v.end(), name), v.end());
}

bool Document::isPlaceholder(int si, const std::string& name) const {
    if (si < 0 || si >= (int)data.slots.size()) return false;
    auto& p = data.slots[si].placeholders;
    return std::find(p.begin(), p.end(), name) != p.end();
}

std::string Document::createPlaceholder(int si, const std::string& base) {
    if (si < 0 || si >= (int)data.slots.size()) return {};
    checkpoint("New skin placeholder");
    auto taken = [&](const std::string& n) {
        if (isPlaceholder(si, n)) return true;
        for (auto& sk2 : data.skins) if (sk2.get(si, n)) return true;
        return false;
    };
    std::string name = base;
    for (int i = 2; taken(name); i++) name = base + std::to_string(i);
    data.slots[si].placeholders.push_back(name);
    if (data.slots[si].attachment.empty()) data.slots[si].attachment = name;
    selection = {{SelType::Attachment, si, name}};
    return name;
}

void Document::deleteSelection() {
    if (selection.empty()) return;
    checkpoint("Delete");
    // Delete in an order that keeps indices valid: highest index first per type.
    std::vector<Sel> sel = selection;
    std::sort(sel.begin(), sel.end(), [](const Sel& a, const Sel& b) { return a.type != b.type ? a.type > b.type : a.index > b.index; });
    for (auto& s : sel) {
        const auto cnamesBefore = data.constraintNames();
        switch (s.type) {
        case SelType::Bone: if (s.index > 0 && s.index < (int)data.bones.size()) data.removeBone(s.index); break;
        case SelType::Slot: data.removeSlot(s.index); break;
        case SelType::Attachment:
            if (s.index < (int)data.slots.size()) {
                bool inSkin = skin < (int)data.skins.size() && data.skins[skin].get(s.index, s.name);
                if (inSkin) data.skins[skin].remove(s.index, s.name);
                else if (data.defaultSkin().get(s.index, s.name)) data.defaultSkin().remove(s.index, s.name);
                else { // an empty placeholder: remove the placeholder itself
                    auto& ph = data.slots[s.index].placeholders;
                    ph.erase(std::remove(ph.begin(), ph.end(), s.name), ph.end());
                }
                if (data.slots[s.index].attachment == s.name) data.slots[s.index].attachment.clear();
            }
            break;
        case SelType::Ik: if (s.index < (int)data.ik.size()) data.ik.erase(data.ik.begin() + s.index); break;
        case SelType::Transform: if (s.index < (int)data.transforms.size()) data.transforms.erase(data.transforms.begin() + s.index); break;
        case SelType::Path: if (s.index < (int)data.paths.size()) data.paths.erase(data.paths.begin() + s.index); break;
        case SelType::Physics: if (s.index < (int)data.physics.size()) data.physics.erase(data.physics.begin() + s.index); break;
        case SelType::Slider: if (s.index < (int)data.sliders.size()) data.sliders.erase(data.sliders.begin() + s.index); break;
        case SelType::Skin: if (s.index > 0 && s.index < (int)data.skins.size()) data.skins.erase(data.skins.begin() + s.index); break;
        case SelType::Animation:
            if (s.index < (int)data.animations.size()) {
                for (auto& sl : data.sliders) if (sl.animation == data.animations[s.index].name) sl.animation.clear();
                data.animations.erase(data.animations.begin() + s.index);
            }
            break;
        case SelType::Event: if (s.index < (int)data.events.size()) data.events.erase(data.events.begin() + s.index); break;
        default: break;
        }
        data.remapConstraintTimelines(cnamesBefore);
    }
    selection.clear();
    validateSelection();
}

void Document::duplicateSelection() {
    Sel p = primary();
    switch (p.type) {
    case SelType::Animation: {
        checkpoint("Duplicate animation");
        Animation a = data.animations[p.index];
        a.name = data.uniqueAnimationName(a.name);
        data.animations.push_back(a);
        selection = {{SelType::Animation, (int)data.animations.size() - 1, ""}};
        break;
    }
    case SelType::Skin: {
        checkpoint("Duplicate skin");
        Skin s = data.skins[p.index];
        std::string base = s.name;
        s.name = base + " copy";
        for (int i = 2; data.findSkin(s.name) >= 0; i++) s.name = base + " copy" + std::to_string(i);
        data.skins.push_back(s);
        selection = {{SelType::Skin, (int)data.skins.size() - 1, ""}};
        break;
    }
    case SelType::Slot: {
        checkpoint("Duplicate slot");
        SlotData s = data.slots[p.index];
        s.name = data.uniqueSlotName(s.name);
        int ni = data.addSlot(s);
        data.moveSlot(ni, p.index + 1);
        ni = p.index + 1;
        for (auto& sk2 : data.skins) {
            auto it = sk2.attachments.find(p.index);
            if (it != sk2.attachments.end()) sk2.attachments[ni] = SlotAttachments(it->second);
        }
        selection = {{SelType::Slot, ni, ""}};
        break;
    }
    case SelType::Bone: {
        if (p.index <= 0) break;
        checkpoint("Duplicate bone");
        BoneData b = data.bones[p.index];
        b.name = data.uniqueBoneName(b.name);
        data.addBone(b);
        data.sortBones();
        selection = {{SelType::Bone, data.findBone(b.name), ""}};
        break;
    }
    case SelType::Attachment: {
        checkpoint("Duplicate attachment");
        const Attachment* a = data.findAttachment(skin, p.index, p.name);
        if (!a) break;
        Attachment c = *a;
        std::string base = c.name;
        for (int i = 2; data.findAttachment(skin, p.index, c.name); i++) c.name = base + std::to_string(i);
        Skin& target = skin < (int)data.skins.size() && data.skins[skin].get(p.index, p.name) ? data.skins[skin] : data.defaultSkin();
        target.set(p.index, c);
        selection = {{SelType::Attachment, p.index, c.name}};
        break;
    }
    default: break;
    }
}

bool Document::renameSelection(const std::string& n) {
    Sel p = primary();
    if (n.empty()) return false;
    auto taken = [&](auto& v, int self) {
        for (size_t i = 0; i < v.size(); i++) if ((int)i != self && v[i].name == n) return true;
        return false;
    };
    switch (p.type) {
    case SelType::Bone: if (taken(data.bones, p.index)) return false; {
        checkpoint("Rename");
        const std::string old = data.bones[p.index].name;
        data.bones[p.index].name = n;
        for (auto& l : previewLayers) std::replace(l.bones.begin(), l.bones.end(), old, n);
        for (auto& sp : poses) for (auto& b : sp.bones) if (b.bone == old) b.bone = n;
        for (auto& b : ragdoll.bodies) if (b.bone == old) b.bone = n;
        return true;
    }
    case SelType::Slot: if (taken(data.slots, p.index)) return false; checkpoint("Rename"); data.slots[p.index].name = n; return true;
    case SelType::Ik: if (taken(data.ik, p.index)) return false; checkpoint("Rename"); data.renameSkinConstraint(data.ik[p.index].name, n); data.ik[p.index].name = n; return true;
    case SelType::Transform: if (taken(data.transforms, p.index)) return false; checkpoint("Rename"); data.renameSkinConstraint(data.transforms[p.index].name, n); data.transforms[p.index].name = n; return true;
    case SelType::Path: if (taken(data.paths, p.index)) return false; checkpoint("Rename"); data.renameSkinConstraint(data.paths[p.index].name, n); data.paths[p.index].name = n; return true;
    case SelType::Physics: if (taken(data.physics, p.index)) return false; checkpoint("Rename"); data.renameSkinConstraint(data.physics[p.index].name, n); data.physics[p.index].name = n; return true;
    case SelType::Slider: if (taken(data.sliders, p.index)) return false; checkpoint("Rename"); data.renameSkinConstraint(data.sliders[p.index].name, n); data.sliders[p.index].name = n; return true;
    case SelType::Skin:
        if (p.index == 0 || taken(data.skins, p.index)) return false;
        checkpoint("Rename");
        for (auto& an : data.animations) for (auto& tl : an.timelines) if (tl.skin == data.skins[p.index].name) tl.skin = n;
        data.skins[p.index].name = n;
        return true;
    case SelType::Animation: {
        if (taken(data.animations, p.index)) return false;
        checkpoint("Rename");
        const std::string old = data.animations[p.index].name;
        for (auto& sl : data.sliders) if (sl.animation == old) sl.animation = n;
        for (auto& l : previewLayers) if (l.animation == old) l.animation = n;
        if (auto it = audioTracks.find(old); it != audioTracks.end()) { AudioTrack t = it->second; audioTracks.erase(it); audioTracks[n] = t; }
        stateMachine.renameAnimation(old, n);
        if (auto it = rootMotion.find(old); it != rootMotion.end()) { RootMotionSetting s = it->second; rootMotion.erase(it); rootMotion[n] = s; }
        data.animations[p.index].name = n;
        return true;
    }
    case SelType::Event: {
        if (taken(data.events, p.index)) return false;
        checkpoint("Rename");
        std::string old = data.events[p.index].name;
        for (auto& an : data.animations) for (auto& tl : an.timelines) if (tl.type == TimelineType::Event) for (auto& k : tl.keys) if (k.str == old) k.str = n;
        data.events[p.index].name = n;
        return true;
    }
    case SelType::Attachment: {
        for (auto& s : data.skins) if (s.get(p.index, n)) return false;
        if (isPlaceholder(p.index, n)) return false;
        bool filled = false;
        for (auto& s : data.skins) filled |= s.get(p.index, p.name) != nullptr;
        if (!filled && isPlaceholder(p.index, p.name)) { // renaming an empty placeholder
            checkpoint("Rename");
            for (auto& ph : data.slots[p.index].placeholders) if (ph == p.name) ph = n;
            if (data.slots[p.index].attachment == p.name) data.slots[p.index].attachment = n;
            return true;
        }
        checkpoint("Rename");
        for (auto& s : data.skins)
            if (Attachment* a = s.get(p.index, p.name)) {
                Attachment c = *a;
                if (c.path.empty()) c.path = c.name; // keep the image reference
                c.name = n;
                s.remove(p.index, p.name);
                s.set(p.index, c);
            }
        if (data.slots[p.index].attachment == p.name) data.slots[p.index].attachment = n;
        for (auto& an : data.animations)
            for (auto& tl : an.timelines) {
                if (tl.type == TimelineType::Attachment && tl.target == p.index) for (auto& k : tl.keys) if (k.str == p.name) k.str = n;
                if (tl.type == TimelineType::Deform && tl.target == p.index && tl.attachment == p.name) tl.attachment = n;
            }
        selection.back().name = n;
        return true;
    }
    default: return false;
    }
}

void Document::reparentBones(const std::vector<int>& bones, int newParent) {
    if (bones.empty() || newParent < 0) return;
    checkpoint("Set parent");
    std::vector<std::string> names;
    std::vector<WorldMatrix> worlds;
    Skeleton before(data); // setup pose, so an animated pose is never baked into the setup data
    before.updateWorldTransform(Physics::None);
    for (int b : bones) {
        if (b <= 0 || data.isDescendant(newParent, b)) continue;
        names.push_back(data.bones[b].name);
        worlds.push_back(before.bones[b]);
    }
    std::string parentName = data.bones[newParent].name;
    for (auto& n : names) data.setParent(data.findBone(n), data.findBone(parentName));
    // Recompute local transforms so world placement is unchanged (setup pose).
    Skeleton tmp(data);
    tmp.updateWorldTransform(Physics::None);
    for (size_t i = 0; i < names.size(); i++) {
        int bi = data.findBone(names[i]);
        Bone& b = tmp.bones[bi];
        (WorldMatrix&)b = worlds[i];
        b.updateAppliedTransform(tmp);
        BoneData& bd = data.bones[bi];
        bd.x = b.ax; bd.y = b.ay; bd.rotation = b.arotation;
        bd.scaleX = b.ascaleX; bd.scaleY = b.ascaleY; bd.shearX = b.ashearX; bd.shearY = b.ashearY;
        tmp.setBonesToSetupPose();
        tmp.updateWorldTransform(Physics::None);
    }
    selection.clear();
    for (auto& n : names) selection.push_back({SelType::Bone, data.findBone(n), ""});
}

void Document::reparentSlot(int si, int newBone) {
    if (si < 0 || newBone < 0 || data.slots[si].bone == newBone) return;
    checkpoint("Set slot bone");
    moveSlotToBone(si, newBone);
}

void Document::moveSlotToBone(int si, int newBone) {
    if (si < 0 || newBone < 0 || data.slots[si].bone == newBone) return;
    Skeleton setupSk(data);
    setupSk.updateWorldTransform(Physics::None);
    const Bone& ob = setupSk.bones[data.slots[si].bone];
    const Bone& nb = setupSk.bones[newBone];
    auto remap = [&](float& x, float& y) {
        Vec2 w = ob.localToWorld({x, y});
        Vec2 l = nb.worldToLocal(w);
        x = l.x; y = l.y;
    };
    float dRot = ob.worldRotationX() - nb.worldRotationX();
    for (auto& s : data.skins) {
        auto it = s.attachments.find(si);
        if (it == s.attachments.end()) continue;
        for (auto& [n, a] : it->second) {
            if (a.type == AttachmentType::Region || a.type == AttachmentType::Point) {
                remap(a.x, a.y);
                a.rotation += dRot;
                if (a.type == AttachmentType::Region) { // keep the image's world size under a scaled bone
                    if (nb.worldScaleX() > 1e-6f) a.scaleX *= ob.worldScaleX() / nb.worldScaleX();
                    if (nb.worldScaleY() > 1e-6f) a.scaleY *= ob.worldScaleY() / nb.worldScaleY();
                }
            } else if (a.isVertex() && !a.isWeighted()) {
                for (size_t i = 0; i + 1 < a.vertices.size(); i += 2) remap(a.vertices[i], a.vertices[i + 1]);
                if (a.type == AttachmentType::Mesh) { remap(a.x, a.y); a.rotation += dRot; }
            }
        }
    }
    data.slots[si].bone = newBone;
}

int Document::createAnimation(const std::string& name) {
    checkpoint("New animation");
    Animation a;
    a.name = data.uniqueAnimationName(name);
    data.animations.push_back(a);
    animation = (int)data.animations.size() - 1;
    return animation;
}

int Document::mirror(int what, const MirrorOptions& o, bool selectedOnly) {
    if (!currentAnimation()) return -1;
    commitEdit();
    const MirrorMap map = mirrorMap(data);
    std::vector<bool> bones(data.bones.size(), !selectedOnly);
    if (selectedOnly)
        for (int b : selectedBones())
            if (b >= 0 && b < (int)bones.size()) { bones[b] = true; bones[map.bones[b]] = true; }
    auto timelineWanted = [&](const Timeline& tl) -> bool {
        if (!selectedOnly) return true;
        if (isBoneTimeline(tl.type)) return tl.target >= 0 && tl.target < (int)bones.size() && bones[tl.target];
        if (isSlotTimeline(tl.type)) return tl.target >= 0 && tl.target < (int)data.slots.size() && bones[data.slots[tl.target].bone];
        if (tl.type == TimelineType::Ik && tl.target >= 0 && tl.target < (int)data.ik.size()) return bones[data.ik[tl.target].target];
        return false;
    };
    if (what == 0) {
        checkpoint("Mirror pose");
        const int n = mirrorPose(data, *currentAnimation(), time, o, [&](int b) { return bones[b]; });
        updatePose();
        return n;
    }
    if (what == 1) {
        checkpoint("Mirror animation");
        Animation copy = *currentAnimation();
        copy.name = data.uniqueAnimationName(copy.name + " mirrored");
        const Animation& src = copy;
        std::vector<bool> want;
        for (auto& tl : src.timelines) want.push_back(timelineWanted(tl));
        const int n = mirrorAnimation(data, copy, o, [&](int i) { return want[i]; });
        data.animations.push_back(std::move(copy));
        animation = (int)data.animations.size() - 1;
        updatePose();
        return n;
    }
    checkpoint("Mirror animation");
    Animation& an = *currentAnimation();
    std::vector<bool> want;
    for (auto& tl : an.timelines) want.push_back(timelineWanted(tl));
    const int n = mirrorAnimation(data, an, o, [&](int i) { return want[i]; });
    updatePose();
    return n;
}

std::vector<std::string> Document::imageSequence(const std::string& oneFrame) {
    // name + number + extension; the other files of the folder with the same name and extension.
    const std::string dir = parentDir(oneFrame), file = fileName(oneFrame);
    const size_t dot = file.rfind('.');
    const std::string ext = dot == std::string::npos ? "" : file.substr(dot);
    const std::string stem = file.substr(0, file.size() - ext.size());
    size_t d = stem.size();
    while (d > 0 && std::isdigit((unsigned char)stem[d - 1])) d--;
    if (d == stem.size()) return {oneFrame};
    const std::string prefix = stem.substr(0, d);
    std::vector<std::pair<long long, std::string>> found;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(std::filesystem::path(std::u8string(dir.begin(), dir.end())), ec)) {
        if (!e.is_regular_file(ec)) continue;
        const std::u8string u = e.path().filename().u8string();
        const std::string n(u.begin(), u.end());
        if (n.size() <= prefix.size() + ext.size() || n.compare(0, prefix.size(), prefix) != 0 || n.compare(n.size() - ext.size(), ext.size(), ext) != 0) continue;
        const std::string digits = n.substr(prefix.size(), n.size() - prefix.size() - ext.size());
        if (digits.empty() || digits.size() > 12 || !std::all_of(digits.begin(), digits.end(), [](char c) { return std::isdigit((unsigned char)c) != 0; })) continue;
        found.push_back({std::stoll(digits), joinPath(dir, n)});
    }
    std::sort(found.begin(), found.end());
    std::vector<std::string> out;
    for (auto& f : found) out.push_back(f.second);
    if (out.empty()) out.push_back(oneFrame);
    return out;
}

/** Bone `b` as it stands now, as a difference from the setup pose. */
static Document::SavedPose::BonePart posePart(const Document& doc, int b) {
    const BoneData& bd = doc.data.bones[b];
    const Document::LocalPose p = doc.bonePose(b);
    return {bd.name, p.rotation - bd.rotation, p.x - bd.x, p.y - bd.y, bd.scaleX != 0 ? p.sx / bd.scaleX : 1, bd.scaleY != 0 ? p.sy / bd.scaleY : 1,
            p.shx - bd.shearX, p.shy - bd.shearY};
}

void Document::applyLayered(Skeleton& s, float t) {
    s.setToSetupPose();
    Animation* anim = currentAnimation();
    bool layered = false;
    for (const PreviewLayer& l : previewLayers) {
        if (!l.on || l.alpha <= 0) continue;
        const int ai = data.findAnimation(l.animation);
        if (ai < 0 || &data.animations[ai] == anim) continue;
        const Animation& la = data.animations[ai];
        const float d = la.duration();
        const float lt = d > 0 ? std::fmod(t, d) : 0; // layers loop
        std::vector<char> mask;
        if (!l.bones.empty()) mask = boneMask(data, l.bones);
        applyAnimation(la, s, lt, lt, false, nullptr, l.alpha, l.additive ? MixBlend::Add : (layered ? MixBlend::Replace : MixBlend::Setup),
                       l.bones.empty() ? nullptr : &mask);
        layered = true;
    }
    // The edited animation goes on top; with layers under it, bones it does not key keep the layers' pose.
    if (anim) applyAnimation(*anim, s, t, t, false, nullptr, 1, layered ? MixBlend::Replace : MixBlend::Setup);
}

bool Document::keyPending() {
    if (!currentAnimation() || (pending.empty() && pendingDeform.empty())) return false;
    checkpoint("Key");
    const auto bones = pending; // keying takes them out of the lists
    for (const auto& [b, p] : bones) keyBone(b, p.channels);
    const auto deforms = pendingDeform;
    for (const auto& [at, p] : deforms) keyDeform(at.first, at.second);
    return true;
}

int Document::savePose(const std::string& name, bool selectedOnly) {
    if (mode != Mode::Animate || !currentAnimation() || name.empty() || sk.bones.size() != data.bones.size()) return -1;
    std::vector<int> bones;
    if (selectedOnly) bones = selectedBones();
    else for (int b = 0; b < (int)data.bones.size(); b++) bones.push_back(b);
    if (bones.empty()) return -1;
    checkpoint("Save pose");
    SavedPose p;
    auto taken = [&](const std::string& n) { return std::any_of(poses.begin(), poses.end(), [&](const SavedPose& o) { return o.name == n; }); };
    p.name = name;
    for (int i = 2; taken(p.name); i++) p.name = name + " " + std::to_string(i);
    for (int b : bones) p.bones.push_back(posePart(*this, b));
    poses.push_back(std::move(p));
    return (int)poses.size() - 1;
}

bool Document::updateSavedPose(int index) {
    if (index < 0 || index >= (int)poses.size() || mode != Mode::Animate || !currentAnimation() || sk.bones.size() != data.bones.size()) return false;
    checkpoint("Update pose");
    for (auto& part : poses[index].bones)
        if (const int b = data.findBone(part.bone); b >= 0) part = posePart(*this, b);
    return true;
}

bool Document::renamePose(int index, const std::string& name) {
    if (index < 0 || index >= (int)poses.size() || name.empty() || poses[index].name == name) return false;
    for (const SavedPose& p : poses) if (p.name == name) return false;
    checkpoint("Rename pose");
    poses[index].name = name;
    return true;
}

void Document::deletePose(int index) {
    if (index < 0 || index >= (int)poses.size()) return;
    checkpoint("Delete pose");
    poses.erase(poses.begin() + index);
}

int Document::applySavedPose(int index, float amount, bool selectedOnly) {
    if (index < 0 || index >= (int)poses.size() || mode != Mode::Animate || !currentAnimation() || sk.bones.size() != data.bones.size()) return 0;
    const std::vector<int> selected = selectedBones();
    std::vector<std::pair<int, const SavedPose::BonePart*>> parts;
    for (const auto& part : poses[index].bones) {
        const int b = data.findBone(part.bone);
        if (b >= 0 && (!selectedOnly || std::find(selected.begin(), selected.end(), b) != selected.end())) parts.push_back({b, &part});
    }
    if (parts.empty()) return 0;
    const float w = std::clamp(amount, 0.0f, 1.0f);
    checkpoint("Apply pose");
    for (const auto& [b, part] : parts) {
        const BoneData& bd = data.bones[b];
        const LocalPose cur = bonePose(b);
        LocalPose p = cur;
        p.rotation += std::remainder(bd.rotation + part->rotation - cur.rotation, 360.0f) * w; // the short way round
        p.x += (bd.x + part->x - cur.x) * w;
        p.y += (bd.y + part->y - cur.y) * w;
        p.sx += (bd.scaleX * part->sx - cur.sx) * w;
        p.sy += (bd.scaleY * part->sy - cur.sy) * w;
        p.shx += (bd.shearX + part->shx - cur.shx) * w;
        p.shy += (bd.shearY + part->shy - cur.shy) * w;
        // A channel is keyed when the pose changes it or the animation moves it already; the rest needs no keys.
        auto differs = [](float x, float y) { return std::fabs(x - y) > 1e-3f; };
        Animation& an = *currentAnimation();
        auto has = [&](std::initializer_list<TimelineType> types) { for (TimelineType t : types) if (an.find(t, b)) return true; return false; };
        int ch = 0;
        if (differs(p.rotation, cur.rotation) || has({TimelineType::Rotate})) ch |= (int)Channel::Rotate;
        if (differs(p.x, cur.x) || differs(p.y, cur.y) || has({TimelineType::Translate, TimelineType::TranslateX, TimelineType::TranslateY})) ch |= (int)Channel::Translate;
        if (differs(p.sx, cur.sx) || differs(p.sy, cur.sy) || has({TimelineType::Scale, TimelineType::ScaleX, TimelineType::ScaleY})) ch |= (int)Channel::Scale;
        if (differs(p.shx, cur.shx) || differs(p.shy, cur.shy) || has({TimelineType::Shear, TimelineType::ShearX, TimelineType::ShearY})) ch |= (int)Channel::Shear;
        if (ch) setBonePose(b, p, ch);
    }
    updatePose();
    return (int)parts.size();
}

int Document::bakeLayers(const std::string& name) {
    Animation* anim = currentAnimation();
    if (!anim) return -1;
    commitEdit();
    float duration = anim->duration();
    for (const PreviewLayer& l : previewLayers) {
        const int ai = data.findAnimation(l.animation);
        if (l.on && ai >= 0) duration = std::max(duration, duration > 0 ? 0.0f : data.animations[ai].duration());
    }
    if (duration <= 0) return -1;
    checkpoint("Bake layers");
    anim = currentAnimation();
    Animation baked;
    baked.name = data.uniqueAnimationName(name);
    // The rows that are not bone transforms come from the edited animation as they are.
    for (const Timeline& tl : anim->timelines)
        if (!isBoneTimeline(tl.type) || tl.type == TimelineType::Inherit) baked.timelines.push_back(tl);
    Skeleton s;
    s.skin = skin;
    s.build(data);
    const float fps = std::max(1.0f, data.fps);
    const int frames = (int)std::ceil(duration * fps - 1e-4f);
    const int nb = (int)data.bones.size();
    std::vector<Timeline> rot(nb), mov(nb), scl(nb), shr(nb);
    for (int b = 0; b < nb; b++) {
        rot[b].type = TimelineType::Rotate; mov[b].type = TimelineType::Translate;
        scl[b].type = TimelineType::Scale; shr[b].type = TimelineType::Shear;
        rot[b].target = mov[b].target = scl[b].target = shr[b].target = b;
    }
    for (int f = 0; f <= frames; f++) {
        const float t = std::min(duration, f / fps);
        applyLayered(s, t);
        for (int b = 0; b < nb; b++) {
            const Bone& bone = s.bones[b];
            const BoneData& bd = data.bones[b];
            auto key = [&](Timeline& tl, float a, float c) { Key k; k.time = t; k.v[0] = a; k.v[1] = c; tl.keys.push_back(k); };
            key(rot[b], bone.rotation - bd.rotation, 0);
            key(mov[b], bone.x - bd.x, bone.y - bd.y);
            key(scl[b], bd.scaleX != 0 ? bone.scaleX / bd.scaleX : 1, bd.scaleY != 0 ? bone.scaleY / bd.scaleY : 1);
            key(shr[b], bone.shearX - bd.shearX, bone.shearY - bd.shearY);
        }
    }
    // Keep only the rows that leave the setup pose.
    auto matters = [](const Timeline& tl, float rest) {
        const int n = timelineValueCount(tl.type);
        for (auto& k : tl.keys)
            for (int v = 0; v < n; v++) if (std::fabs(k.v[v] - rest) > 1e-4f) return true;
        return false;
    };
    for (int b = 0; b < nb; b++) {
        if (matters(rot[b], 0)) baked.timelines.push_back(rot[b]);
        if (matters(mov[b], 0)) baked.timelines.push_back(mov[b]);
        if (matters(scl[b], 1)) baked.timelines.push_back(scl[b]);
        if (matters(shr[b], 0)) baked.timelines.push_back(shr[b]);
    }
    KeyReduceOptions o;
    o.loop = loop;
    o.duration = duration;
    reduceKeys(baked, o);
    data.animations.push_back(std::move(baked));
    for (PreviewLayer& l : previewLayers) l.on = false; // the new animation holds what they did: on, it would be doubled
    animation = (int)data.animations.size() - 1;
    updatePose();
    return animation;
}

int Document::createSkin(const std::string& name) {
    checkpoint("New skin");
    data.defaultSkin();
    Skin s;
    s.name = name;
    for (int i = 2; data.findSkin(s.name) >= 0; i++) s.name = name + std::to_string(i);
    data.skins.push_back(s);
    return (int)data.skins.size() - 1;
}

int Document::createEvent(const std::string& name) {
    checkpoint("New event");
    EventData e;
    e.name = name;
    for (int i = 2; data.findEvent(e.name) >= 0; i++) e.name = name + std::to_string(i);
    data.events.push_back(e);
    return (int)data.events.size() - 1;
}

template <class T> static std::string uniqueIn(const std::vector<T>& v, const std::string& base) {
    auto has = [&](const std::string& n) { for (auto& x : v) if (x.name == n) return true; return false; };
    if (!has(base)) return base;
    for (int i = 2;; i++) if (!has(base + std::to_string(i))) return base + std::to_string(i);
}

static int nextOrder(const SkeletonData& d) {
    int o = -1;
    for (auto& c : d.ik) o = std::max(o, c.order);
    for (auto& c : d.transforms) o = std::max(o, c.order);
    for (auto& c : d.paths) o = std::max(o, c.order);
    for (auto& c : d.physics) o = std::max(o, c.order);
    for (auto& c : d.sliders) o = std::max(o, c.order);
    return o + 1;
}

int Document::createIk(const std::string& name, const std::vector<int>& bonesIn, int target, const Vec2* newTargetAt) {
    // Spine: one bone, or a parent and its immediate child (parent first). The target may not be one of the
    // constrained bones or below them, or the constraint would chase its own tip.
    std::vector<int> bones = bonesIn;
    if (bones.empty() || bones.size() > 2 || (target < 0 && !newTargetAt)) return -1;
    if (bones.size() == 2) {
        if (data.bones[bones[1]].parent != bones[0]) {
            if (data.bones[bones[0]].parent != bones[1]) return -1;
            std::swap(bones[0], bones[1]);
        }
    }
    if (target >= 0) {
        for (int t = target; t >= 0; t = data.bones[t].parent)
            if (std::find(bones.begin(), bones.end(), t) != bones.end()) return -1;
    }
    std::vector<std::string> names;
    for (int b : bones) names.push_back(data.bones[b].name);
    std::string targetName;
    if (target < 0) { // a new target bone under the root, one undo step with the constraint
        Vec2 at = *newTargetAt;
        createBone(0, at, {at.x + 30, at.y}, names.back() + " target");
        for (size_t i = 0; i < bones.size(); i++) bones[i] = data.findBone(names[i]);
        target = selection.empty() ? -1 : selection[0].index;
        if (target < 0) return -1;
    } else {
        checkpoint("New IK constraint");
    }
    IkConstraintData c;
    c.name = uniqueIn(data.ik, name);
    c.order = nextOrder(data);
    c.bones = bones;
    c.target = target;
    // Keep the current bend direction so creating the constraint does not flip the limb.
    if (c.bones.size() == 2) {
        const Bone& p = sk.bones[c.bones[0]];
        const Bone& ch = sk.bones[c.bones[1]];
        Vec2 tip = ch.localToWorld({data.bones[c.bones[1]].length, 0});
        float cross = (ch.worldX - p.worldX) * (tip.y - p.worldY) - (ch.worldY - p.worldY) * (tip.x - p.worldX);
        c.bendDirection = cross >= 0 ? 1 : -1;
    }
    data.ik.push_back(c);
    selection = {{SelType::Ik, (int)data.ik.size() - 1, ""}};
    return (int)data.ik.size() - 1;
}

bool Document::artExtent(Vec2& base, float& height) {
    Skeleton s(data);
    s.skin = skin;
    s.updateCacheOrder();
    s.setToSetupPose();
    s.updateWorldTransform(Physics::None);
    float x0, y0, x1, y1;
    if (!s.bounds(x0, y0, x1, y1) || !(y1 - y0 > 1)) return false;
    base = {(x0 + x1) / 2, y0};
    height = y1 - y0;
    return true;
}

int Document::addRigTemplate(int which, Vec2 base, float height, bool legIk, bool armIk) {
    const auto& list = rigTemplates();
    if (which < 0 || which >= (int)list.size() || !(height > 0)) return 0;
    commitEdit();
    checkpoint("Rig template");
    const RigTemplate& t = list[which];
    const std::vector<RigTemplateBone> placed = placeRigTemplate(t, base, height);
    const int under = data.bones.empty() ? -1 : 0;
    std::vector<int> idx(placed.size(), -1);
    std::vector<std::string> names(placed.size());
    auto setupSkeleton = [&]() {
        auto s = std::make_unique<Skeleton>(data);
        s->updateWorldTransform(Physics::None);
        return s;
    };
    for (size_t i = 0; i < placed.size(); i++) {
        const RigTemplateBone& tb = placed[i];
        auto s = setupSkeleton();
        BoneData nb;
        nb.name = data.uniqueBoneName(tb.name);
        nb.parent = tb.parent < 0 ? under : idx[tb.parent];
        localFromWorld(*s, nb.parent, tb.start, tb.end, nb);
        // The two sides in two colours, so they are easy to tell apart.
        const std::string side = mirrorName(tb.name);
        if (!side.empty()) nb.color = tb.name.back() == 'l' ? Color(0.38f, 0.62f, 1.0f, 1) : Color(1.0f, 0.48f, 0.42f, 1);
        idx[i] = data.addBone(nb);
        names[i] = nb.name;
    }
    // IK: a target bone under the root at the end of each chain.
    for (const RigTemplateIk& k : t.ik) {
        if ((k.arm && !armIk) || (!k.arm && !legIk)) continue;
        auto s = setupSkeleton();
        const int upper = idx[k.upper], lower = idx[k.lower];
        const Bone& lb = s->bones[lower];
        const Vec2 tip = lb.localToWorld({data.bones[lower].length, 0});
        BoneData tb;
        tb.name = data.uniqueBoneName(k.name + "_target");
        tb.parent = under;
        localFromWorld(*s, under, tip, {tip.x + height * 0.05f, tip.y}, tb);
        tb.color = Color(1.0f, 0.85f, 0.3f, 1);
        const int target = data.addBone(tb);
        names.push_back(tb.name);
        IkConstraintData c;
        c.name = uniqueIn(data.ik, k.name);
        c.order = nextOrder(data);
        c.bones = {upper, lower};
        c.target = target;
        const Bone& p = s->bones[upper];
        const float cross = (lb.worldX - p.worldX) * (tip.y - p.worldY) - (lb.worldY - p.worldY) * (tip.x - p.worldX);
        c.bendDirection = cross >= 0 ? 1 : -1;
        data.ik.push_back(c);
    }
    data.sortBones();
    selection.clear();
    for (const std::string& n : names)
        if (int b = data.findBone(n); b >= 0) selection.push_back({SelType::Bone, b, ""});
    dirty = true;
    updatePose();
    return (int)placed.size();
}

Document::MirrorBonesResult Document::mirrorBones(const std::vector<int>& picked, const MirrorBonesOptions& o) {
    MirrorBonesResult r;
    commitEdit();
    // The bones and all their children (never the root).
    std::vector<bool> in(data.bones.size(), false);
    for (int b : picked) if (b > 0 && b < (int)data.bones.size()) in[b] = true;
    for (size_t b = 1; b < data.bones.size(); b++) // parents come first, so one pass reaches every descendant
        if (data.bones[b].parent >= 0 && in[data.bones[b].parent]) in[b] = true;
    std::vector<int> set;
    for (size_t b = 1; b < data.bones.size(); b++) if (in[b]) set.push_back((int)b);
    if (set.empty()) return r;
    checkpoint("Mirror bones");
    auto setupSkeleton = [&]() {
        auto s = std::make_unique<Skeleton>(data);
        s->updateWorldTransform(Physics::None);
        return s;
    };
    const auto before = setupSkeleton();
    // The mirror line: through the parent of the first mirrored bone whose parent is not mirrored.
    float axis = 0;
    if (o.axis == 0)
        for (int b : set)
            if (int p = data.bones[b].parent; p >= 0 && !in[p]) { axis = before->bones[p].worldX; break; }
    auto reflect = [&](Vec2 v) { return Vec2{2 * axis - v.x, v.y}; };
    std::map<int, int> partner; // original bone -> its mirror
    for (int b : set) {
        const BoneData orig = data.bones[b];
        std::string name = mirrorName(orig.name);
        if (name.empty()) name = orig.name + "_mirror";
        int target = data.findBone(name);
        if (target >= 0 && (in[target] || !o.updateExisting)) target = -1; // never overwrite what is being mirrored
        const int parent = orig.parent >= 0 && partner.count(orig.parent) ? partner[orig.parent] : orig.parent;
        const Bone& ob = before->bones[b];
        const Vec2 ws = reflect({ob.worldX, ob.worldY});
        const Vec2 we = reflect(ob.localToWorld({orig.length > 0 ? orig.length : 1, 0}));
        auto s = setupSkeleton();
        BoneData nb = target >= 0 ? data.bones[target] : orig;
        if (target < 0) { nb.name = data.uniqueBoneName(name); nb.parent = parent; }
        const float keepLength = orig.length;
        localFromWorld(*s, nb.parent, ws, we, nb);
        nb.length = keepLength;
        nb.shearX = -orig.shearX;
        nb.shearY = -orig.shearY;
        nb.scaleX = orig.scaleX;
        nb.scaleY = orig.scaleY;
        if (target >= 0) {
            data.bones[target] = nb;
            partner[b] = target;
            r.updated++;
        } else {
            partner[b] = data.addBone(nb);
            r.created++;
        }
    }
    if (o.slots) {
        const auto after = setupSkeleton();
        // A point of bone `b` in the setup pose, mirrored, in the space of b's partner (or of b when it has none).
        auto mirrorPoint = [&](int b, float x, float y, int& nb) {
            nb = partner.count(b) ? partner[b] : b;
            const Vec2 w = reflect(before->bones[b].localToWorld({x, y}));
            return after->bones[nb].worldToLocal(w);
        };
        int slotCount = (int)data.slots.size();
        for (int si = 0; si < slotCount; si++) {
            if (!partner.count(data.slots[si].bone)) continue;
            const std::string name = mirrorName(data.slots[si].name);
            if (!name.empty() && data.findSlot(name) >= 0) continue; // the other side has its own slot already
            SlotData ns = data.slots[si];
            ns.name = data.uniqueSlotName(name.empty() ? ns.name + "_mirror" : name);
            ns.bone = partner[ns.bone];
            const int nsi = data.addSlot(ns);
            for (Skin& sk : data.skins) {
                auto it = sk.attachments.find(si);
                if (it == sk.attachments.end()) continue;
                SlotAttachments copies;
                for (const auto& [an, a] : it->second) {
                    Attachment m = a;
                    int nb = 0;
                    if (a.type == AttachmentType::Region || a.type == AttachmentType::Point) {
                        const Vec2 c = mirrorPoint(data.slots[si].bone, a.x, a.y, nb);
                        m.x = c.x; m.y = c.y;
                        m.rotation = -a.rotation;
                        if (a.type == AttachmentType::Region) m.scaleY = -a.scaleY;
                    } else if (a.isVertex() && a.type != AttachmentType::LinkedMesh) {
                        if (a.type == AttachmentType::Mesh) { // its placement mirrors like a region's
                            const Vec2 c = mirrorPoint(data.slots[si].bone, a.x, a.y, nb);
                            m.x = c.x; m.y = c.y;
                            m.rotation = -a.rotation; m.scaleY = -a.scaleY; m.shearX = -a.shearX; m.shearY = -a.shearY;
                        }
                        if (!a.isWeighted()) {
                            for (size_t v = 0; v + 1 < m.vertices.size(); v += 2) {
                                const Vec2 p = mirrorPoint(data.slots[si].bone, a.vertices[v], a.vertices[v + 1], nb);
                                m.vertices[v] = p.x; m.vertices[v + 1] = p.y;
                            }
                        } else {
                            size_t bi = 0, vi = 0;
                            while (bi < m.bones.size()) {
                                const int n = m.bones[bi++];
                                for (int q = 0; q < n && bi < m.bones.size() && vi + 2 < m.vertices.size(); q++, bi++, vi += 3) {
                                    const Vec2 p = mirrorPoint(a.bones[bi], a.vertices[vi], a.vertices[vi + 1], nb);
                                    m.bones[bi] = nb;
                                    m.vertices[vi] = p.x; m.vertices[vi + 1] = p.y;
                                }
                            }
                        }
                    }
                    copies[an] = m;
                }
                sk.attachments[nsi] = copies;
            }
            data.moveSlot(nsi, si + 1); // just above the original in the draw order
            // The originals after it moved up one: skip the new slot and look one further.
            si++;
            slotCount++;
            r.slots++;
        }
    }
    data.sortBones();
    selection.clear();
    for (auto& [o2, p] : partner) selection.push_back({SelType::Bone, p, ""});
    dirty = true;
    updatePose();
    return r;
}

int Document::createTransform(const std::string& name, const std::vector<int>& bones, int target) {
    if (bones.empty() || target < 0) return -1;
    checkpoint("New transform constraint");
    TransformConstraintData c;
    c.name = uniqueIn(data.transforms, name);
    c.order = nextOrder(data);
    c.bones = bones;
    c.target = target;
    // As in Spine 4.3: a new constraint has no property links yet; the user connects the properties to drive.
    c.mapped = true;
    data.transforms.push_back(c);
    selection = {{SelType::Transform, (int)data.transforms.size() - 1, ""}};
    return (int)data.transforms.size() - 1;
}

int Document::createPath(const std::string& name, const std::vector<int>& bones, int slot) {
    if (bones.empty() || slot < 0) return -1;
    checkpoint("New path constraint");
    PathConstraintData c;
    c.name = uniqueIn(data.paths, name);
    c.order = nextOrder(data);
    c.bones = bones;
    c.target = slot;
    data.paths.push_back(c);
    selection = {{SelType::Path, (int)data.paths.size() - 1, ""}};
    return (int)data.paths.size() - 1;
}

int Document::createPhysics(const std::string& name, int bone) {
    if (bone < 0) return -1;
    checkpoint("New physics constraint");
    PhysicsConstraintData c;
    c.name = uniqueIn(data.physics, name);
    c.order = nextOrder(data);
    c.bone = bone;
    c.rotate = 1;
    data.physics.push_back(c);
    selection = {{SelType::Physics, (int)data.physics.size() - 1, ""}};
    return (int)data.physics.size() - 1;
}

int Document::createSlider(const std::string& name, int animation) {
    checkpoint("New slider");
    SliderConstraintData c;
    c.name = uniqueIn(data.sliders, name);
    c.order = nextOrder(data);
    if (animation >= 0 && animation < (int)data.animations.size()) {
        c.animation = data.animations[animation].name;
        c.frameTo = std::max(1.0f, std::round(data.animations[animation].duration() * data.fps));
    }
    data.sliders.push_back(c);
    selection = {{SelType::Slider, (int)data.sliders.size() - 1, ""}};
    return (int)data.sliders.size() - 1;
}

static void regionToMesh(Attachment& a) {
    float c[8];
    a.regionCorners(c);
    a.type = AttachmentType::Mesh;
    if (a.path.empty()) a.path = a.name;
    a.vertices.assign(c, c + 8);
    a.bones.clear();
    a.worldVerticesLength = 8;
    a.uvs = {0, 1, 0, 0, 1, 0, 1, 1};
    a.triangles = {0, 1, 2, 2, 3, 0};
    a.hullLength = 4;
    a.edges = {0, 1, 1, 2, 2, 3, 3, 0};
    a.width *= std::fabs(a.scaleX); a.height *= std::fabs(a.scaleY);
}

namespace {
// x' = a x + b y + tx, y' = c x + d y + ty, in doubles so repeated edits do not wear the mesh.
struct Affine {
    double a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
    double det() const { return a * d - b * c; }
    Affine operator*(const Affine& o) const {
        return {a * o.a + b * o.c, a * o.b + b * o.d, c * o.a + d * o.c, c * o.b + d * o.d, a * o.tx + b * o.ty + tx, c * o.tx + d * o.ty + ty};
    }
    Affine inverse() const {
        const double k = 1 / det();
        return {d * k, -b * k, -c * k, a * k, (b * ty - d * tx) * k, (c * tx - a * ty) * k};
    }
};
Affine affineOf(const Document::ImagePlace& p) {
    const double r = 3.14159265358979323846 / 180, x = ((double)p.rotation + p.shearX) * r, y = ((double)p.rotation + 90 + p.shearY) * r;
    return {std::cos(x) * p.scaleX, std::cos(y) * p.scaleY, std::sin(x) * p.scaleX, std::sin(y) * p.scaleY, p.x, p.y};
}
Affine affineOf(const WorldMatrix& m) { return {m.a, m.b, m.c, m.d, m.worldX, m.worldY}; }
// Flat images cannot be opened up again, so a scale stops just before 0 and a shear just before the two axes meet.
Document::ImagePlace notFlat(Document::ImagePlace p) {
    for (float* s : {&p.scaleX, &p.scaleY}) if (std::fabs(*s) < 0.001f) *s = *s < 0 ? -0.001f : 0.001f;
    if (std::fabs(std::cos(((double)p.shearY - p.shearX) * 3.14159265358979323846 / 180)) < 0.002) p.shearY += 0.2f;
    return p;
}
}

Document::ImagePlace Document::imagePlace(const Attachment& a) { return {a.x, a.y, a.rotation, a.scaleX, a.scaleY, a.shearX, a.shearY}; }

bool Document::placeImage(int si, Attachment& a, const Attachment& from, const ImagePlace& wanted) {
    if (si < 0 || si >= (int)data.slots.size()) return false;
    if (from.type != AttachmentType::Region && from.type != AttachmentType::Mesh) return false;
    Attachment out = from;
    ImagePlace to = wanted;
    if (out.type == AttachmentType::Region && (to.shearX != 0 || to.shearY != 0)) {
        const ImagePlace shown = notFlat(imagePlace(out)); // an image scaled to nothing opens up a little first
        out.scaleX = shown.scaleX; out.scaleY = shown.scaleY;
        regionToMesh(out);
    }
    if (out.type == AttachmentType::Mesh) {
        to = notFlat(to);
        const Affine old = affineOf(imagePlace(out));
        if (std::fabs(old.det()) < 1e-12) return false;
        const Affine move = affineOf(to) * old.inverse();
        auto put = [](const Affine& m, float& x, float& y) { const double px = x, py = y; x = (float)(m.a * px + m.b * py + m.tx); y = (float)(m.c * px + m.d * py + m.ty); };
        if (!out.isWeighted()) {
            for (size_t i = 0; i + 1 < out.vertices.size(); i += 2) put(move, out.vertices[i], out.vertices[i + 1]);
        } else {
            const Affine slot = affineOf(sk.bones[data.slots[si].bone]);
            if (std::fabs(slot.det()) < 1e-12) return false;
            const Affine world = slot * move * slot.inverse();
            size_t v = 0;
            for (size_t i = 0; i < out.bones.size();) {
                const int n = out.bones[i++];
                for (int k = 0; k < n && i < out.bones.size() && v + 2 < out.vertices.size(); k++, i++, v += 3) {
                    const int bi = out.bones[i];
                    if (bi < 0 || bi >= (int)sk.bones.size()) continue;
                    const Affine bone = affineOf(sk.bones[bi]);
                    if (std::fabs(bone.det()) > 1e-12) put(bone.inverse() * world * bone, out.vertices[v], out.vertices[v + 1]);
                }
            }
        }
        out.width *= std::fabs(to.scaleX / out.scaleX); out.height *= std::fabs(to.scaleY / out.scaleY);
    }
    out.x = to.x; out.y = to.y; out.rotation = to.rotation;
    out.scaleX = to.scaleX; out.scaleY = to.scaleY; out.shearX = to.shearX; out.shearY = to.shearY;
    a = std::move(out);
    dirty = true;
    return true;
}

bool Document::typeImagePlace(int si, Attachment& a, const ImagePlace& to) {
    Attachment from = a;
    if (openEdit) {
        for (int s : {skin, 0})
            if (s >= 0 && s < (int)data.skins.size() && s < (int)openEdit->data.skins.size() && data.skins[s].get(si, a.name) == &a)
                if (const Attachment* began = openEdit->data.skins[s].get(si, a.name)) {
                    from = *began;
                    data.animations = openEdit->data.animations; // its deform keys turn from where they were, too
                    break;
                }
    }
    if (!placeImage(si, a, from, to)) return false;
    placeDeformKeys(si, from, a);
    return true;
}

void Document::placeDeformKeys(int si, const Attachment& from, const Attachment& now) {
    if (from.type != AttachmentType::Mesh || now.type != AttachmentType::Mesh || si < 0 || si >= (int)data.slots.size()) return;
    const Affine old = affineOf(imagePlace(from));
    if (std::fabs(old.det()) < 1e-12) return;
    const Affine move = affineOf(imagePlace(now)) * old.inverse();
    if (std::fabs(move.a - 1) + std::fabs(move.b) + std::fabs(move.c) + std::fabs(move.d - 1) < 1e-9) return; // only moved: offsets stay
    std::vector<Affine> each; // per x, y pair of a deform key
    if (!now.isWeighted()) each.assign(now.vertices.size() / 2, move);
    else {
        const Affine slot = affineOf(sk.bones[data.slots[si].bone]);
        if (std::fabs(slot.det()) < 1e-12) return;
        const Affine world = slot * move * slot.inverse();
        for (size_t i = 0; i < now.bones.size();) {
            const int n = now.bones[i++];
            for (int k = 0; k < n && i < now.bones.size(); k++, i++) {
                const int bi = now.bones[i];
                const Affine bone = bi >= 0 && bi < (int)sk.bones.size() ? affineOf(sk.bones[bi]) : Affine();
                each.push_back(std::fabs(bone.det()) > 1e-12 ? bone.inverse() * world * bone : Affine());
            }
        }
    }
    auto shares = [&](const std::string& att) { // the mesh itself, and the linked meshes that use its shape
        if (att == now.name) return true;
        for (const Skin& s : data.skins)
            if (const Attachment* l = s.get(si, att)) if (l->type == AttachmentType::LinkedMesh && l->parentMesh == now.name) return true;
        return false;
    };
    for (Animation& an : data.animations)
        for (Timeline& tl : an.timelines) {
            if (tl.type != TimelineType::Deform || tl.target != si || !shares(tl.attachment)) continue;
            for (Key& k : tl.keys)
                for (size_t i = 0; k.deform.size() == each.size() * 2 && i < each.size(); i++) {
                    const double x = k.deform[i * 2], y = k.deform[i * 2 + 1];
                    k.deform[i * 2] = (float)(each[i].a * x + each[i].b * y);
                    k.deform[i * 2 + 1] = (float)(each[i].c * x + each[i].d * y);
                }
        }
}

void Document::convertToMesh(int si, const std::string& name) {
    Attachment* a = nullptr;
    for (auto& s : data.skins) if ((a = s.get(si, name))) break;
    if (!a || a->type != AttachmentType::Region) return;
    checkpoint("Convert to mesh");
    regionToMesh(*a);
}

void Document::convertToRegion(int si, const std::string& name) {
    Attachment* a = nullptr;
    for (auto& s : data.skins) if ((a = s.get(si, name))) break;
    if (!a || a->type != AttachmentType::Mesh) return;
    checkpoint("Convert to region");
    for (auto& s : data.skins) if ((a = s.get(si, name))) break;
    if (!a) return; // the checkpoint copied the data; find the attachment again in the live data
    if (a->isWeighted()) unbindWeights(*a, sk, data.slots[si].bone);
    // The image's corners in bone space (BL, TL, TR, BR), from where the UVs put it; the attachment's own placement if the fit fails.
    float c[8];
    double cx[3], cy[3];
    if (a->vertexCount() >= 3 && fitAffine(a->uvs, a->vertices, a->vertexCount(), cx, cy)) {
        static const float uv[8] = {0, 1, 0, 0, 1, 0, 1, 1};
        for (int k = 0; k < 4; k++) {
            c[k * 2] = (float)(cx[0] * uv[k * 2] + cx[1] * uv[k * 2 + 1] + cx[2]);
            c[k * 2 + 1] = (float)(cy[0] * uv[k * 2] + cy[1] * uv[k * 2 + 1] + cy[2]);
        }
    } else {
        Attachment t = *a;
        t.scaleX = t.scaleY = 1;
        t.regionCorners(c);
    }
    float mx = (c[0] + c[2] + c[4] + c[6]) / 4, my = (c[1] + c[3] + c[5] + c[7]) / 4;
    a->width = std::hypot(c[4] - c[2], c[5] - c[3]);
    a->height = std::hypot(c[2] - c[0], c[3] - c[1]);
    a->rotation = std::atan2(c[5] - c[3], c[4] - c[2]) * 57.2957795f;
    a->x = mx; a->y = my;
    a->scaleX = a->scaleY = 1;
    a->shearX = a->shearY = 0;
    a->type = AttachmentType::Region;
    a->vertices.clear(); a->uvs.clear(); a->triangles.clear(); a->edges.clear(); a->bones.clear();
    a->hullLength = 0; a->worldVerticesLength = 0; a->wireframe = false;
    dropDeformKeys(si, name);
}

void Document::createLinkedMesh(int si, const std::string& meshName) {
    int srcSkin = -1;
    for (size_t k = 0; k < data.skins.size(); k++)
        if (const Attachment* a = data.skins[k].get(si, meshName); a && a->type == AttachmentType::Mesh) { srcSkin = (int)k; break; }
    if (srcSkin < 0) return;
    checkpoint("New linked mesh");
    const Attachment src = *data.skins[srcSkin].get(si, meshName);
    Attachment l;
    l.type = AttachmentType::LinkedMesh;
    l.name = meshName + " linked";
    for (int i = 2; data.findAttachment(skin, si, l.name); i++) l.name = meshName + " linked" + std::to_string(i);
    l.path = src.imagePath();
    l.parentMesh = meshName;
    l.parentSkin = srcSkin == 0 ? "" : data.skins[srcSkin].name;
    l.width = src.width; l.height = src.height;
    l.color = src.color;
    Skin& target = skin < (int)data.skins.size() ? data.skins[skin] : data.defaultSkin();
    target.set(si, l);
    selection = {{SelType::Attachment, si, l.name}};
}

void Document::addAttachment(int si, AttachmentType type, const std::string& base) {
    if (si < 0) return;
    checkpoint("New attachment");
    Attachment a;
    a.type = type;
    a.name = base;
    for (int i = 2; data.findAttachment(skin, si, a.name); i++) a.name = base + std::to_string(i);
    float r = 50;
    switch (type) {
    case AttachmentType::BoundingBox:
        a.color = Color(0.38f, 0.94f, 0, 1);
        a.vertices = {-r, -r, -r, r, r, r, r, -r};
        a.worldVerticesLength = 8;
        break;
    case AttachmentType::Clipping:
        a.color = Color(0.8f, 0.2f, 0.2f, 1);
        a.vertices = {-r, -r, -r, r, r, r, r, -r};
        a.worldVerticesLength = 8;
        break;
    case AttachmentType::Path:
        a.color = Color(1, 0.5f, 0, 1);
        // Two curves: [handleIn, point, handleOut] per point, open path.
        a.vertices = {-150, -40, -100, 0, -50, 40, 50, 40, 100, 0, 150, -40};
        a.worldVerticesLength = 12;
        a.lengths = {200};
        break;
    case AttachmentType::Point:
        a.color = Color(0.94f, 0.94f, 0, 1);
        break;
    default: break;
    }
    Skin& target = skin < (int)data.skins.size() ? data.skins[skin] : data.defaultSkin();
    target.set(si, a);
    data.slots[si].attachment = a.name;
    selection = {{SelType::Attachment, si, a.name}};
}

// ---- images & files ----

std::string Document::imageFileFor(const std::string& name) const {
    if (imagesDir.empty()) return {};
    long long now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (imageFileCacheDir != imagesDir || now - imageFileCacheStamp > 1000) {
        imageFileCache.clear();
        imageFileCacheDir = imagesDir;
        imageFileCacheStamp = now;
    }
    auto it = imageFileCache.find(name);
    if (it != imageFileCache.end()) return it->second;
    std::string found;
    for (const char* ext : {".png", ".jpg", ".jpeg", ".bmp"}) {
        std::string p = joinPath(imagesDir, name + ext);
        if (fileExists(p)) { found = p; break; }
    }
    imageFileCache[name] = found;
    return found;
}

std::string Document::imagePathFor(const Attachment& a, int sequenceIndex) const {
    std::string p = a.imagePath();
    if (a.seqCount > 0) { // sequence frames: path + zero-padded (start + index)
        int index = sequenceIndex >= 0 ? sequenceIndex : a.seqSetup;
        char buf[32];
        std::snprintf(buf, sizeof buf, "%0*d", std::max(1, a.seqDigits), a.seqStart + std::max(0, index));
        p += buf;
    }
    return imageFileFor(p);
}

void Document::scanImages() {
    imageNames.clear();
    imagesPartial = false;
    if (imagesDir.empty()) return;
    for (auto& f : listFiles(imagesDir, {".png", ".jpg", ".jpeg", ".bmp"}, 20000, 500, &imagesPartial)) imageNames.push_back(stripExtension(f));
}

void Document::newProject() {
    data = SkeletonData();
    data.fps = (float)defaultFps;
    BoneData root;
    root.name = "root";
    data.bones.push_back(root);
    data.defaultSkin();
    sk = Skeleton();
    projectPath.clear();
    imagesDir.clear();
    imageNames.clear();
    layeredSources.clear();
    references.clear();
    audioTracks.clear();
    stateMachine = StateMachine();
    gameExport.clear();
    rootMotion.clear();
    ragdoll = RagdollData();
    previewLayers.clear();
    poses.clear();
    undoStack.clear(); redoStack.clear(); openEdit.reset();
    selection.clear(); clearPending();
    mode = Mode::Setup; animation = -1; time = 0; skin = 0; playing = false;
    dirty = false;
    updatePose();
}

int Document::projectFormatOf(const std::string& projectText) {
    try {
        const std::string block = readEditorBlock(projectText);
        if (block.empty()) return 0;
        auto j = nlohmann::json::parse(block);
        if (j.contains("format") && j["format"].is_number_integer()) return std::max(0, j["format"].get<int>());
    } catch (...) {}
    return 0;
}

// Brings an older project's "osteon" block up to kProjectFormat, one format at a time. Format 0 (before versioning)
// and format 1 store the same fields, so there is nothing to change yet: a future format adds its step here, e.g.
//   if (from < 2) { rename or convert the fields that changed in format 2 }
static void upgradeProjectBlock(nlohmann::json& block, int from) {
    (void)from;
    block["format"] = Document::kProjectFormat;
}

bool Document::openFile(const std::string& path, std::string& error) {
    std::error_code ec;
    const auto bytes = std::filesystem::file_size(std::filesystem::path(widen(path)), ec);
    if (!ec && (int64_t)bytes > limits::kMaxProjectBytes) { error = path + " is larger than 1 GB; this is not a skeleton file Osteon can open"; return false; }
    std::string text;
    if (!readTextFile(path, text)) { error = "Cannot read " + path; return false; }
    const int format = projectFormatOf(text);
    if (format > kProjectFormat) {
        std::string app;
        try { auto j = nlohmann::json::parse(readEditorBlock(text)); if (j.contains("app") && j["app"].is_string()) app = j["app"]; } catch (...) {}
        error = "This project was saved by a newer Osteon" + (app.empty() ? std::string() : " (" + app + ")") +
                ". Update Osteon to open it; this version (" + kOsteonVersion + ") could read it wrongly.";
        return false;
    }
    SkeletonData d;
    JsonResult r = readSkeletonJson(text, d);
    if (!r.ok) { error = r.error; return false; }
    newProject();
    data = std::move(d);
    warnings = r.warnings;
    projectPath = normalizePath(path);
    std::string dir = parentDir(projectPath);
    imagesDir = data.imagesPath.empty() ? joinPath(dir, "images") : joinPath(dir, data.imagesPath);
    if (!dirExists(imagesDir)) imagesDir = dir; // Photoshop exports often sit next to their images
    {
        std::string block = readEditorBlock(text);
        if (!block.empty() && format < kProjectFormat) {
            try {
                auto j = nlohmann::json::parse(block);
                upgradeProjectBlock(j, format);
                block = j.dump();
            } catch (...) {}
        }
        applyEditorState(block);
    }
    if (extension(path) != ".ost" && extension(path) != ".osteon") projectPath.clear(); // imported data: Save asks for a project file
    scanImages();
    if (!data.animations.empty()) animation = 0;
    dirty = false;
    sk = Skeleton();
    updatePose();
    addRecent(path);
    return true;
}

std::string Document::editorState(const std::string& projectDir) const {
    nlohmann::json j;
    j["format"] = kProjectFormat;
    j["app"] = kOsteonVersion;
    j["imagesDir"] = imagesDir;
    j["skin"] = skin;
    j["animation"] = animation;
    j["autoKey"] = autoKey;
    j["loop"] = loop;
    // Linked layered files, with paths also relative to the project so a moved project folder still finds them.
    auto rel = [&](const std::string& p) {
        if (projectDir.empty() || p.rfind(projectDir + "/", 0) != 0) return std::string();
        return p.substr(projectDir.size() + 1);
    };
    for (const LayeredSource& s : layeredSources) {
        nlohmann::json js;
        js["path"] = s.path;
        js["outDir"] = s.outDir;
        if (!rel(s.path).empty()) js["relPath"] = rel(s.path);
        if (!rel(s.outDir).empty()) js["relOutDir"] = rel(s.outDir);
        js["prefix"] = s.prefix;
        js["width"] = s.width;
        js["height"] = s.height;
        js["stamp"] = s.stamp;
        for (auto& L : s.layers)
            js["layers"].push_back({{"name", L.name}, {"image", L.image}, {"bounds", {L.left, L.top, L.right, L.bottom}}, {"hash", std::to_string(L.hash)}});
        j["layeredSources"].push_back(js);
    }
    for (const ReferenceLayer& r : references) {
        nlohmann::json jr = {{"kind", (int)r.kind}, {"path", r.path}, {"x", r.x}, {"y", r.y}, {"scale", r.scale}, {"rotation", r.rotation},
                             {"opacity", r.opacity}, {"visible", r.visible}, {"front", r.front}, {"startFrame", r.startFrame}, {"rate", r.rate}};
        if (r.stretch != 1) jr["stretch"] = r.stretch;
        if (!rel(r.path).empty()) jr["relPath"] = rel(r.path);
        j["references"].push_back(jr);
    }
    for (const auto& [anim, t] : audioTracks) {
        nlohmann::json ja = {{"animation", anim}, {"path", t.path}, {"offset", t.offset}, {"volume", t.volume}, {"mute", t.mute}};
        if (!rel(t.path).empty()) ja["relPath"] = rel(t.path);
        j["audioTracks"].push_back(ja);
    }
    if (!gameExport.empty()) {
        auto ge = nlohmann::json::parse(gameExport, nullptr, false);
        if (ge.is_object()) j["gameExport"] = ge;
    }
    for (const PreviewLayer& l : previewLayers)
        j["previewLayers"].push_back({{"animation", l.animation}, {"alpha", l.alpha}, {"additive", l.additive}, {"on", l.on}, {"bones", l.bones}});
    for (const SavedPose& p : poses) {
        nlohmann::json jp = {{"name", p.name}, {"bones", nlohmann::json::array()}};
        for (const auto& b : p.bones) jp["bones"].push_back({{"bone", b.bone}, {"pose", {b.rotation, b.x, b.y, b.sx, b.sy, b.shx, b.shy}}});
        j["poses"].push_back(jp);
    }
    if (!rootMotion.empty()) j["rootMotion"] = rootMotionToJson(rootMotion);
    if (!ragdoll.empty()) j["ragdoll"] = nlohmann::json::parse(writeRagdoll(ragdoll, false));
    if (!stateMachine.empty()) j["stateMachine"] = nlohmann::json::parse(writeStateMachine(stateMachine, false));
    return j.dump();
}

void Document::applyEditorState(const std::string& text) {
    if (text.empty()) return;
    try {
        auto j = nlohmann::json::parse(text);
        if (j.contains("imagesDir") && j["imagesDir"].is_string() && dirExists(j["imagesDir"].get<std::string>())) imagesDir = j["imagesDir"];
        // The numbers are checked: a damaged or hand-edited project must not point past the lists.
        if (j.contains("skin") && j["skin"].is_number_integer()) {
            const int v = j["skin"];
            if (v >= 0 && v < (int)data.skins.size()) skin = v;
        }
        if (j.contains("animation") && j["animation"].is_number_integer()) {
            const int v = j["animation"];
            if (v >= -1 && v < (int)data.animations.size()) animation = v;
        }
        if (j.contains("autoKey") && j["autoKey"].is_boolean()) autoKey = j["autoKey"];
        if (j.contains("loop") && j["loop"].is_boolean()) loop = j["loop"];
        layeredSources.clear();
        if (j.contains("layeredSources") && j["layeredSources"].is_array()) {
            const std::string dir = projectPath.empty() ? "" : parentDir(projectPath);
            for (auto& js : j["layeredSources"]) {
                if (!js.is_object()) continue;
                LayeredSource s;
                auto str = [&](const char* k) { return js.contains(k) && js[k].is_string() ? js[k].get<std::string>() : std::string(); };
                s.path = str("path");
                s.outDir = str("outDir");
                // Prefer the copy next to the project when the project folder was moved.
                if (!dir.empty() && !str("relPath").empty() && !fileExists(s.path)) s.path = joinPath(dir, str("relPath"));
                if (!dir.empty() && !str("relOutDir").empty() && !dirExists(s.outDir)) s.outDir = joinPath(dir, str("relOutDir"));
                s.prefix = str("prefix");
                if (js.contains("width") && js["width"].is_number_integer()) s.width = js["width"];
                if (js.contains("height") && js["height"].is_number_integer()) s.height = js["height"];
                if (js.contains("stamp") && js["stamp"].is_number_integer()) s.stamp = js["stamp"];
                if (js.contains("layers") && js["layers"].is_array())
                    for (auto& jl : js["layers"]) {
                        if (!jl.is_object()) continue;
                        LayeredSource::Layer L;
                        if (jl.contains("name") && jl["name"].is_string()) L.name = jl["name"];
                        if (jl.contains("image") && jl["image"].is_string()) L.image = jl["image"];
                        if (jl.contains("bounds") && jl["bounds"].is_array() && jl["bounds"].size() == 4 && jl["bounds"][0].is_number_integer()) {
                            L.left = jl["bounds"][0]; L.top = jl["bounds"][1]; L.right = jl["bounds"][2]; L.bottom = jl["bounds"][3];
                        }
                        if (jl.contains("hash") && jl["hash"].is_string()) { try { L.hash = std::stoull(jl["hash"].get<std::string>()); } catch (...) {} }
                        if (!L.image.empty()) s.layers.push_back(L);
                    }
                if (!s.path.empty() && !s.outDir.empty()) layeredSources.push_back(std::move(s));
            }
        }
        const std::string projDir = projectPath.empty() ? "" : parentDir(projectPath);
        auto num = [](const nlohmann::json& o, const char* k, float def) { return o.contains(k) && o[k].is_number() ? o[k].get<float>() : def; };
        auto flag = [](const nlohmann::json& o, const char* k, bool def) { return o.contains(k) && o[k].is_boolean() ? o[k].get<bool>() : def; };
        auto text = [](const nlohmann::json& o, const char* k) { return o.contains(k) && o[k].is_string() ? o[k].get<std::string>() : std::string(); };
        auto findFile = [&](const nlohmann::json& o) { // the stored path, or the same file next to a moved project
            std::string p = text(o, "path");
            if (!projDir.empty() && !text(o, "relPath").empty() && !fileExists(p)) p = joinPath(projDir, text(o, "relPath"));
            return p;
        };
        references.clear();
        if (j.contains("references") && j["references"].is_array())
            for (auto& jr : j["references"]) {
                if (!jr.is_object()) continue;
                ReferenceLayer r;
                r.kind = (ReferenceLayer::Kind)std::clamp((int)num(jr, "kind", 0), 0, 2);
                r.path = findFile(jr);
                r.x = num(jr, "x", 0); r.y = num(jr, "y", 0);
                r.scale = num(jr, "scale", 1); r.rotation = num(jr, "rotation", 0);
                r.stretch = num(jr, "stretch", 1);
                if (!std::isfinite(r.stretch) || r.stretch <= 0) r.stretch = 1;
                r.opacity = std::clamp(num(jr, "opacity", 0.5f), 0.0f, 1.0f);
                r.visible = flag(jr, "visible", true); r.front = flag(jr, "front", false);
                r.startFrame = num(jr, "startFrame", 0); r.rate = std::max(0.0f, num(jr, "rate", 0));
                if (!r.path.empty() && std::isfinite(r.x) && std::isfinite(r.y) && std::isfinite(r.scale)) references.push_back(r);
            }
        audioTracks.clear();
        if (j.contains("audioTracks") && j["audioTracks"].is_array())
            for (auto& ja : j["audioTracks"]) {
                if (!ja.is_object() || text(ja, "animation").empty()) continue;
                AudioTrack t;
                t.path = findFile(ja);
                t.offset = num(ja, "offset", 0);
                t.volume = std::clamp(num(ja, "volume", 1), 0.0f, 1.0f);
                t.mute = flag(ja, "mute", false);
                if (!t.path.empty() && std::isfinite(t.offset)) audioTracks[text(ja, "animation")] = t;
            }
        gameExport.clear();
        if (j.contains("gameExport") && j["gameExport"].is_object()) gameExport = j["gameExport"].dump();
        previewLayers.clear();
        if (j.contains("previewLayers") && j["previewLayers"].is_array())
            for (auto& jl : j["previewLayers"]) {
                if (!jl.is_object() || text(jl, "animation").empty()) continue;
                PreviewLayer l;
                l.animation = text(jl, "animation");
                l.alpha = std::clamp(num(jl, "alpha", 1), 0.0f, 1.0f);
                l.additive = flag(jl, "additive", false);
                l.on = flag(jl, "on", true);
                if (jl.contains("bones") && jl["bones"].is_array())
                    for (auto& b : jl["bones"]) if (b.is_string()) l.bones.push_back(b);
                previewLayers.push_back(l);
            }
        poses.clear();
        if (j.contains("poses") && j["poses"].is_array())
            for (auto& jp : j["poses"]) {
                if (!jp.is_object() || text(jp, "name").empty() || !jp.contains("bones") || !jp["bones"].is_array()) continue;
                SavedPose p;
                p.name = text(jp, "name");
                for (auto& jb : jp["bones"]) {
                    if (!jb.is_object() || text(jb, "bone").empty() || !jb.contains("pose") || !jb["pose"].is_array() || jb["pose"].size() != 7) continue;
                    float v[7];
                    bool ok = true;
                    for (int i = 0; i < 7; i++) {
                        v[i] = jb["pose"][i].is_number() ? jb["pose"][i].get<float>() : NAN;
                        ok &= std::isfinite(v[i]);
                    }
                    if (ok) p.bones.push_back({text(jb, "bone"), v[0], v[1], v[2], v[3], v[4], v[5], v[6]});
                }
                poses.push_back(std::move(p));
            }
        rootMotion = j.contains("rootMotion") ? rootMotionFromJson(j["rootMotion"]) : std::map<std::string, RootMotionSetting>();
        ragdoll = RagdollData();
        if (j.contains("ragdoll")) {
            std::string err;
            readRagdoll(j["ragdoll"].dump(), ragdoll, err); // damaged data: no ragdoll
        }
        stateMachine = StateMachine();
        if (j.contains("stateMachine") && j["stateMachine"].is_object()) {
            std::string err;
            readStateMachine(j["stateMachine"].dump(), stateMachine, err, true); // mends projects saved by 0.3.0; damaged data: no state machine
        }
    } catch (...) {}
}

bool Document::saveProject(const std::string& path, std::string& error) {
    commitEdit();
    std::string dir = parentDir(path);
    // Store the images folder relative to the project when possible.
    std::string rel = imagesDir;
    if (!imagesDir.empty() && imagesDir.rfind(dir + "/", 0) == 0) rel = "./" + imagesDir.substr(dir.size() + 1) + "/";
    SkeletonData copy = data;
    copy.imagesPath = rel;
    JsonWriteOptions opt;
    opt.editorBlock = editorState(dir);
    if (!writeTextFile(path, writeSkeletonJson(copy, opt))) { error = "Cannot write " + path; return false; }
    data.imagesPath = rel;
    projectPath = normalizePath(path);
    dirty = false;
    addRecent(path);
    return true;
}

bool Document::writeBackup(const std::string& path, std::string& error) {
    SkeletonData copy = data;
    copy.imagesPath = imagesDir; // absolute, so the copy can live anywhere
    JsonWriteOptions opt;
    opt.editorBlock = editorState();
    if (!writeTextFile(path, writeSkeletonJson(copy, opt))) { error = "Cannot write " + path; return false; }
    return true;
}

bool Document::restoreBackup(const std::string& backup, const std::string& original, std::string& error) {
    std::string text, wanted;
    if (readTextFile(backup, text)) {
        try { auto j = nlohmann::json::parse(readEditorBlock(text)); if (j.contains("imagesDir") && j["imagesDir"].is_string()) wanted = j["imagesDir"]; } catch (...) {}
    }
    if (!openFile(backup, error)) return false;
    if (wanted.empty() || !dirExists(wanted)) { imagesDir.clear(); scanImages(); } // openFile guessed the backup's own folder
    projectPath = original;
    recentFiles.erase(std::remove(recentFiles.begin(), recentFiles.end(), backup), recentFiles.end());
    recentFiles.erase(std::remove(recentFiles.begin(), recentFiles.end(), normalizePath(backup)), recentFiles.end());
    dirty = true; // it is not saved to the original yet
    return true;
}

bool Document::exportJson(const std::string& path, bool pretty, bool nonessential, std::string& error, const std::string& version, float scale, bool cleanUp) {
    JsonWriteOptions opt;
    opt.version = version;
    opt.pretty = pretty;
    opt.nonessential = nonessential;
    SkeletonData copy = data;
    if (scale > 0) scaleSkeletonData(copy, scale);
    if (cleanUp) cleanUpAnimations(copy);
    std::string dir = parentDir(path);
    if (!imagesDir.empty() && imagesDir.rfind(dir + "/", 0) == 0) copy.imagesPath = "./" + imagesDir.substr(dir.size() + 1) + "/";
    else copy.imagesPath = imagesDir.empty() ? "" : imagesDir + "/";
    if (!writeTextFile(path, writeSkeletonJson(copy, opt))) { error = "Cannot write " + path; return false; }
    return true;
}

bool Document::exportBinary(const std::string& path, bool nonessential, std::string& error, float scale, bool cleanUp, std::vector<std::string>* warnings) {
    BinaryWriteOptions opt;
    opt.nonessential = nonessential;
    SkeletonData copy = data;
    if (scale > 0) scaleSkeletonData(copy, scale);
    if (cleanUp) cleanUpAnimations(copy);
    std::string dir = parentDir(path);
    if (!imagesDir.empty() && imagesDir.rfind(dir + "/", 0) == 0) copy.imagesPath = "./" + imagesDir.substr(dir.size() + 1) + "/";
    else copy.imagesPath = imagesDir.empty() ? "" : imagesDir + "/";
    std::vector<uint8_t> bytes = writeSkeletonBinary(copy, opt, warnings);
    if (!writeTextFile(path, std::string((const char*)bytes.data(), bytes.size()))) { error = "Cannot write " + path; return false; } // byte-exact despite the name
    return true;
}

bool Document::exportWebPage(const std::string& path, const WebPageOptions& options, const std::vector<std::string>& runtimeModules,
                             std::string& error, std::vector<std::string>* warnings) const {
    // Every image an attachment can show, sequence frames included.
    std::set<std::string> used;
    for (const Skin& skin : data.skins)
        for (const auto& [si, atts] : skin.attachments)
            for (const auto& [an, a] : atts) {
                if (a.type != AttachmentType::Region && a.type != AttachmentType::Mesh && a.type != AttachmentType::LinkedMesh) continue;
                if (a.seqCount <= 0) { used.insert(a.imagePath()); continue; }
                for (int i = 0; i < a.seqCount; i++) {
                    char buf[32];
                    std::snprintf(buf, sizeof buf, "%0*d", std::max(1, a.seqDigits), a.seqStart + i);
                    used.insert(a.imagePath() + buf);
                }
            }
    std::vector<std::string> names;
    std::vector<std::vector<uint8_t>> pixels;
    std::vector<std::pair<int, int>> sizes;
    for (const std::string& n : used) {
        int w = 0, h = 0;
        std::vector<uint8_t> px;
        std::string file = imageFileFor(n);
        if (file.empty() || !loadImageFile(file, w, h, px)) {
            if (warnings) warnings->push_back(file.empty() || lastImageError().empty() ? "image not found: " + n : n + ": " + lastImageError());
            continue;
        }
        names.push_back(n);
        pixels.push_back(std::move(px));
        sizes.push_back({w, h});
    }
    if (names.empty()) { error = "No images found for this skeleton; set the images folder first"; return false; }
    PackedAtlas atlas = packImages(names, pixels, sizes, "skeleton", 4096, 2, false, false);
    if (warnings) {
        for (const std::string& n : atlas.tooBig) warnings->push_back("image larger than 4096 pixels left out: " + n);
        for (const std::string& m : missingInGameRuntimes(data)) warnings->push_back(m);
    }
    std::vector<std::pair<std::string, std::vector<uint8_t>>> pages;
    for (size_t p = 0; p < atlas.pages.size(); p++) {
        std::vector<uint8_t> png;
        if (!encodeImageBytes(ImageFormat::Png, atlas.pageSizes[p].first, atlas.pageSizes[p].second, atlas.pages[p].data(), 100, png)) {
            error = "Cannot encode the atlas page";
            return false;
        }
        pages.push_back({atlas.pageFiles[p], std::move(png)});
    }
    JsonWriteOptions opt;
    opt.pretty = false;
    opt.nonessential = false;
    WebPageOptions o = options;
    if (!o.animation.empty() && data.findAnimation(o.animation) < 0) o.animation.clear();
    if (!o.skin.empty() && data.findSkin(o.skin) < 0) o.skin.clear();
    const std::string page = buildWebPage(modulesToScript(runtimeModules), writeSkeletonJson(data, opt), atlas.atlasText, pages, o);
    if (!writeTextFile(path, page)) { error = "Cannot write " + path; return false; }
    return true;
}

// ---- Lottie ----

namespace {

// The affine map taking three image points q to three composition points c (false if the image triangle is flat).
bool affineFrom(const float q[6], const float c[6], float m[6]) {
    const double ax = q[2] - q[0], ay = q[3] - q[1], bx = q[4] - q[0], by = q[5] - q[1];
    const double det = ax * by - bx * ay;
    if (std::fabs(det) < 1e-9) return false;
    const double cax = c[2] - c[0], cay = c[3] - c[1], cbx = c[4] - c[0], cby = c[5] - c[1];
    // A = [ca cb] * inverse([qa qb])
    m[0] = (float)((cax * by - cbx * ay) / det);
    m[1] = (float)((cay * by - cby * ay) / det);
    m[2] = (float)((cbx * ax - cax * bx) / det);
    m[3] = (float)((cby * ax - cay * bx) / det);
    m[4] = (float)(c[0] - (m[0] * q[0] + m[2] * q[1]));
    m[5] = (float)(c[1] - (m[1] * q[0] + m[3] * q[1]));
    return true;
}

// A triangle grown outward by d on every edge, so the triangles of a mesh overlap a little instead of leaving hairline gaps.
std::vector<float> grownTriangle(const float q[6], float d) {
    const float la = std::hypot(q[4] - q[2], q[5] - q[3]), lb = std::hypot(q[4] - q[0], q[5] - q[1]), lc = std::hypot(q[2] - q[0], q[3] - q[1]);
    const float per = la + lb + lc, area = std::fabs((q[2] - q[0]) * (q[5] - q[1]) - (q[4] - q[0]) * (q[3] - q[1])) / 2;
    if (per <= 0 || area <= 0) return {q[0], q[1], q[2], q[3], q[4], q[5]};
    const float ix = (la * q[0] + lb * q[2] + lc * q[4]) / per, iy = (la * q[1] + lb * q[3] + lc * q[5]) / per; // the incentre
    const float k = (2 * area / per + d) / (2 * area / per);
    std::vector<float> out(6);
    for (int i = 0; i < 3; i++) { out[i * 2] = ix + (q[i * 2] - ix) * k; out[i * 2 + 1] = iy + (q[i * 2 + 1] - iy) * k; }
    return out;
}

// One image drawn in one frame, before meshes are turned into pieces.
struct LottieDrawn {
    int slot, image, blend;
    float alpha;
    uint32_t tint; // 0xRRGGBB, white = none
    std::string key;
    bool mesh;
    std::vector<float> comp, uvPx; // vertices in composition and image pixels
    std::vector<int> triangles;
    int hull;
};

} // namespace

bool Document::exportLottie(const std::string& path, const LottieOptions& o, std::string& error, std::vector<std::string>* warnings) const {
    Skeleton s(data);
    s.skin = skin;
    s.updateCacheOrder();
    const Animation* anim = o.anim >= 0 && o.anim < (int)data.animations.size() ? &data.animations[o.anim] : nullptr;
    const float fps = data.fps > 0 ? data.fps : 30;
    const int total = o.currentPose || !anim ? 1 : std::max(1, (int)std::floor(anim->duration() * fps + 0.5f) + 1);
    const int from = o.currentPose ? 0 : std::max(0, std::min(o.frameFrom, total - 1));
    const int to = o.currentPose ? 0 : (o.frameTo < 0 ? total - 1 : std::max(from, std::min(o.frameTo, total - 1)));
    auto timeOf = [&](int i) { return o.currentPose ? o.poseTime : i / fps; };
    auto pose = [&](float time) {
        s.setToSetupPose();
        if (anim) applyAnimation(*anim, s, time, time, false, nullptr, 1, MixBlend::Setup);
        s.time = time;
        s.updateWorldTransform(anim ? Physics::Update : Physics::None);
    };
    // The same box and scale as the image exports, so a Lottie frame lines up with the PNG of that frame.
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = from; i <= to; i++) {
        pose(timeOf(i));
        float a0, b0, a1, b1;
        if (s.bounds(a0, b0, a1, b1)) { x0 = std::min(x0, a0); y0 = std::min(y0, b0); x1 = std::max(x1, a1); y1 = std::max(y1, b1); }
    }
    if (x0 > x1) { error = "Nothing to export: no images are drawn"; return false; }
    if (!o.tightCrop && data.width > 0 && data.height > 0) {
        x0 = std::min(x0, data.x); y0 = std::min(y0, data.y);
        x1 = std::max(x1, data.x + data.width); y1 = std::max(y1, data.y + data.height);
    }
    float scale = o.scale;
    const float bw = std::max(1e-3f, x1 - x0), bh = std::max(1e-3f, y1 - y0);
    if (o.sizeMode == 1) scale = std::max(1, o.sizePx - o.pad * 2) / bw;
    else if (o.sizeMode == 2) scale = std::max(1, o.sizePx - o.pad * 2) / bh;
    const int w = std::max(1, (int)std::ceil(bw * scale) + o.pad * 2), h = std::max(1, (int)std::ceil(bh * scale) + o.pad * 2);
    auto toComp = [&](float x, float y, float* out) { out[0] = (x - x0) * scale + o.pad; out[1] = (y1 - y) * scale + o.pad; };

    s.physics.assign(s.physics.size(), PhysicsConstraint());
    for (int i = o.warmup; i >= 1; i--) pose(timeOf(from) - i / fps);

    std::vector<LottieImage> images;
    std::vector<std::vector<uint8_t>> imagePixels; // RGBA of each image, for tinted copies
    std::map<std::string, int> imageIndex; // by file
    std::set<std::string> said;
    auto warn = [&](const std::string& text) { if (warnings && said.insert(text).second) warnings->push_back(text); };
    auto imageFor = [&](const std::string& file, const std::string& name) {
        auto it = imageIndex.find(file);
        if (it != imageIndex.end()) return it->second;
        LottieImage im;
        std::vector<uint8_t> px;
        int index = -1;
        if (!file.empty() && loadImageFile(file, im.w, im.h, px) && encodeImageBytes(ImageFormat::Png, im.w, im.h, px.data(), 100, im.png)) {
            im.name = name;
            index = (int)images.size();
            images.push_back(std::move(im));
            imagePixels.push_back(std::move(px));
        } else {
            warn("image not found: " + name);
        }
        imageIndex[file] = index;
        return index;
    };

    std::vector<std::vector<LottieDrawn>> drawn;
    std::vector<std::vector<int>> orders;
    std::vector<float> world;
    for (int i = from; i <= to; i++) {
        pose(timeOf(i));
        orders.push_back(s.drawOrder);
        drawn.emplace_back();
        reportProgress(drawn.size(), (size_t)(to - from + 1));
        for (int si : s.drawOrder) {
            const Slot& slot = s.slots[si];
            if (!s.bones[slot.bone].active) continue;
            const Attachment* att = s.attachmentFor(slot);
            if (!att) continue;
            if (att->type == AttachmentType::Clipping) { warn("clipping is not kept: Lottie has no clipping of this kind"); continue; }
            if (att->type != AttachmentType::Region && att->type != AttachmentType::Mesh && att->type != AttachmentType::LinkedMesh) continue;
            const Attachment* geom = att;
            if (att->type == AttachmentType::LinkedMesh) {
                int ps = att->parentSkin.empty() ? 0 : data.findSkin(att->parentSkin);
                geom = data.findAttachment(ps, si, att->parentMesh);
                if (!geom) continue;
            }
            std::string name = att->imagePath();
            if (att->seqCount > 0) {
                char buf[32];
                std::snprintf(buf, sizeof buf, "%0*d", std::max(1, att->seqDigits), att->seqStart + std::max(0, slot.sequenceIndex >= 0 ? slot.sequenceIndex : att->seqSetup));
                name += buf;
            }
            const int image = imageFor(imagePathFor(*att, slot.sequenceIndex), name);
            if (image < 0 || !s.worldVertices(slot, *att, world)) continue;
            const SlotData& sd = data.slots[si];
            const Color light = s.color * slot.color * att->color;
            if (slot.hasDark) warn("dark colours (two colour tint) are not kept: Lottie cannot tint images");
            auto channel = [](float v) { return (uint32_t)std::lround(std::clamp(v, 0.0f, 1.0f) * 255); };
            if (sd.blend == BlendMode::Additive) warn("additive slots use Screen: Lottie players do not draw additive blending");
            LottieDrawn d;
            d.slot = si;
            d.image = image;
            d.blend = (int)sd.blend;
            d.alpha = light.a;
            d.tint = channel(light.r) << 16 | channel(light.g) << 8 | channel(light.b);
            d.key = sd.name + "/" + name;
            d.mesh = att->type != AttachmentType::Region;
            const float iw = (float)images[image].w, ih = (float)images[image].h;
            const size_t count = d.mesh ? std::min(world.size(), geom->uvs.size()) / 2 : 4;
            if (world.size() < count * 2) continue;
            d.comp.resize(count * 2);
            d.uvPx.resize(count * 2);
            static const float regionUv[8] = {0, 1, 0, 0, 1, 0, 1, 1}; // BL, TL, TR, BR, as the editor draws regions
            for (size_t v = 0; v < count; v++) {
                toComp(world[v * 2], world[v * 2 + 1], &d.comp[v * 2]);
                const float u = d.mesh ? geom->uvs[v * 2] : regionUv[v * 2], vv = d.mesh ? geom->uvs[v * 2 + 1] : regionUv[v * 2 + 1];
                d.uvPx[v * 2] = u * iw;
                d.uvPx[v * 2 + 1] = vv * ih;
            }
            if (d.mesh) { d.triangles = geom->triangles; d.hull = geom->hullLength; }
            drawn.back().push_back(std::move(d));
        }
    }

    // A mesh that never bends (every vertex follows one affine map in every frame) stays one layer cut to its outline;
    // one that bends becomes a layer per triangle.
    auto bestTriangle = [](const LottieDrawn& d) {
        int best = -1;
        float bestArea = 0;
        for (size_t t = 0; t + 2 < d.triangles.size(); t += 3) {
            const float* a = &d.uvPx[d.triangles[t] * 2];
            const float* b = &d.uvPx[d.triangles[t + 1] * 2];
            const float* c = &d.uvPx[d.triangles[t + 2] * 2];
            float area = std::fabs((b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]));
            if (area > bestArea) { bestArea = area; best = (int)t; }
        }
        return best;
    };
    auto triangleOf = [](const LottieDrawn& d, size_t t, float q[6], float c[6]) {
        for (int k = 0; k < 3; k++) {
            const int v = d.triangles[t + k];
            q[k * 2] = d.uvPx[v * 2]; q[k * 2 + 1] = d.uvPx[v * 2 + 1];
            c[k * 2] = d.comp[v * 2]; c[k * 2 + 1] = d.comp[v * 2 + 1];
        }
    };
    std::map<std::string, bool> rigid;
    for (const auto& frame : drawn)
        for (const LottieDrawn& d : frame) {
            if (!d.mesh) continue;
            bool& ok = rigid.emplace(d.key, true).first->second;
            if (!ok) continue;
            const int t = bestTriangle(d);
            float q[6], c[6], m[6];
            if (t < 0) { ok = false; continue; }
            triangleOf(d, t, q, c);
            if (!affineFrom(q, c, m)) { ok = false; continue; }
            for (size_t v = 0; v * 2 + 1 < d.comp.size() && ok; v++) {
                const float x = m[0] * d.uvPx[v * 2] + m[2] * d.uvPx[v * 2 + 1] + m[4], y = m[1] * d.uvPx[v * 2] + m[3] * d.uvPx[v * 2 + 1] + m[5];
                ok = std::fabs(x - d.comp[v * 2]) < 0.05f && std::fabs(y - d.comp[v * 2 + 1]) < 0.05f;
            }
        }

    // Lottie cannot tint images, so a tint is baked into a copy of the image. That works for tints that stay put
    // (a darker back arm); an image with more than a few different tints keeps its own colours.
    std::map<std::pair<int, uint32_t>, int> tinted; // (image, tint) -> tinted copy
    {
        std::map<int, std::set<uint32_t>> tintsOf;
        for (const auto& frame : drawn)
            for (const LottieDrawn& d : frame)
                if (d.tint != 0xFFFFFF) tintsOf[d.image].insert(d.tint);
        int changing = 0;
        for (const auto& [image, tints] : tintsOf) {
            if (tints.size() > 4) { changing++; continue; }
            for (uint32_t t : tints) {
                LottieImage im;
                im.w = images[image].w;
                im.h = images[image].h;
                char hex[8];
                std::snprintf(hex, sizeof hex, "%06X", t);
                im.name = images[image].name + " #" + hex;
                std::vector<uint8_t> px = imagePixels[image];
                const float mul[3] = {(t >> 16 & 255) / 255.0f, (t >> 8 & 255) / 255.0f, (t & 255) / 255.0f};
                for (size_t p = 0; p + 3 < px.size(); p += 4)
                    for (int c = 0; c < 3; c++) px[p + c] = (uint8_t)std::lround(px[p + c] * mul[c]);
                if (!encodeImageBytes(ImageFormat::Png, im.w, im.h, px.data(), 100, im.png)) continue;
                tinted[{image, t}] = (int)images.size();
                images.push_back(std::move(im));
            }
        }
        if (changing && warnings)
            warnings->push_back("colour tints that keep changing are not kept on " + std::to_string(changing) + " image(s): Lottie cannot tint images, only fade them");
    }

    std::vector<LottieFrame> frames(drawn.size());
    int bentMeshes = 0;
    std::set<std::string> bentKeys;
    for (size_t f = 0; f < drawn.size(); f++) {
        frames[f].drawOrder = orders[f];
        for (const LottieDrawn& d : drawn[f]) {
            LottiePiece p;
            p.slot = d.slot;
            p.image = d.image;
            p.blend = d.blend;
            p.alpha = d.alpha;
            std::string tintKey;
            if (auto t = tinted.find({d.image, d.tint}); t != tinted.end()) {
                char hex[8];
                std::snprintf(hex, sizeof hex, "%06X", d.tint);
                p.image = t->second;
                tintKey = std::string(" #") + hex;
            }
            if (!d.mesh || rigid[d.key]) {
                float q[6], c[6];
                if (d.mesh) {
                    const int t = bestTriangle(d);
                    triangleOf(d, t, q, c);
                    if (d.hull >= 3) p.mask.assign(d.uvPx.begin(), d.uvPx.begin() + std::min((size_t)d.hull * 2, d.uvPx.size()));
                } else {
                    for (int k = 0; k < 6; k++) { q[k] = d.uvPx[k]; c[k] = d.comp[k]; }
                }
                if (!affineFrom(q, c, p.m)) continue;
                p.key = d.key + tintKey;
                frames[f].pieces.push_back(std::move(p));
                continue;
            }
            if (bentKeys.insert(d.key).second) bentMeshes++;
            for (size_t t = 0; t + 2 < d.triangles.size(); t += 3) {
                LottiePiece tp = p;
                float q[6], c[6];
                triangleOf(d, t, q, c);
                if (!affineFrom(q, c, tp.m)) continue;
                tp.key = d.key + tintKey + "#" + std::to_string(t / 3);
                tp.mask = grownTriangle(q, 0.75f);
                frames[f].pieces.push_back(std::move(tp));
            }
        }
    }
    if (images.empty()) { error = "No images found for this skeleton; set the images folder first"; return false; }
    // Keep only the images a layer shows (an image drawn only tinted needs just its tinted copy).
    std::vector<int> remap(images.size(), -1);
    std::vector<LottieImage> used;
    for (auto& frame : frames)
        for (LottiePiece& p : frame.pieces) {
            if (remap[p.image] < 0) { remap[p.image] = (int)used.size(); used.push_back(images[p.image]); }
            p.image = remap[p.image];
        }
    images = std::move(used);
    if (bentMeshes && warnings)
        warnings->push_back(std::to_string(bentMeshes) + " bending mesh(es) are drawn as one layer per triangle; faint seams can show where triangles meet");
    std::string name = anim ? anim->name : "setup";
    if (!writeTextFile(path, buildLottie(frames, images, w, h, fps, name))) { error = "Cannot write " + path; return false; }
    return true;
}

int Document::importImagesAsSlots() {
    scanImages();
    std::vector<std::string> missing;
    for (auto& n : imageNames) {
        bool used = false;
        for (auto& s : data.skins)
            for (auto& [si, m] : s.attachments)
                for (auto& [an, a] : m) used |= a.imagePath() == n;
        if (!used) missing.push_back(n);
    }
    if (missing.empty()) return 0;
    checkpoint("Import images");
    updatePose();
    for (auto& n : missing) {
        int si = createSlot(0, fileName(n));
        addRegionAttachment(si, n, {0, 0});
    }
    updatePose(); // the new slots are in the pose at once: panels read it in the same frame
    return (int)missing.size();
}

static std::string safeFileStem(const std::string& in);

int Document::importImageFiles(const std::vector<std::string>& files, Vec2 at, std::string& error) {
    namespace fs = std::filesystem;
    std::vector<std::string> imgs;
    for (auto& f : files) {
        std::string e = extension(f);
        std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        if (e == ".png" || e == ".jpg" || e == ".jpeg" || e == ".bmp") imgs.push_back(normalizePath(f));
    }
    if (imgs.empty()) { error = "No image files (PNG, JPG, BMP) were chosen"; return -1; }
    if (imagesDir.empty()) imagesDir = parentDir(imgs[0]); // the first image's folder becomes the images folder
    auto lower = [](std::string s) { std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); }); return s; };
    const std::string root = lower(imagesDir) + "/";
    std::vector<std::string> names; // attachment names, relative to the images folder
    for (auto& f : imgs) {
        if (lower(f).rfind(root, 0) == 0) { // already inside the images folder
            names.push_back(stripExtension(f.substr(imagesDir.size() + 1)));
            continue;
        }
        std::string stem = safeFileStem(stripExtension(fileName(f))), ext = extension(f), n = stem;
        for (int i = 2; fs::exists(fs::path(utf8Text(joinPath(imagesDir, n + ext)))); i++) n = stem + "_" + std::to_string(i);
        std::error_code ec;
        fs::copy_file(fs::path(utf8Text(f)), fs::path(utf8Text(joinPath(imagesDir, n + ext))), ec);
        if (ec) { error = "Cannot copy " + f + " into the images folder"; return -1; }
        names.push_back(n);
    }
    checkpoint("Import images");
    scanImages();
    updatePose();
    int last = -1;
    for (auto& n : names) {
        last = createSlot(0, fileName(n));
        addRegionAttachment(last, n, at);
    }
    selection = {{SelType::Slot, last, ""}};
    updatePose(); // the new slots are in the pose at once: panels read it in the same frame
    return (int)names.size();
}

static std::string safeFileStem(const std::string& in) {
    std::string s;
    for (unsigned char c : in) s += (c < 32 || std::strchr("<>:\"/\\|?*", c)) ? '_' : (char)c;
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    size_t b = s.find_first_not_of(' ');
    s = b == std::string::npos ? "" : s.substr(b);
    return s.empty() ? "layer" : s;
}

// FNV-1a of a layer's pixels and bounds: tells a reload which layers changed.
static uint64_t layerHash(const PsdLayer& L) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](const void* p, size_t n) { for (size_t i = 0; i < n; i++) { h ^= ((const uint8_t*)p)[i]; h *= 1099511628211ull; } };
    int b[4] = {L.left, L.top, L.right, L.bottom};
    mix(b, sizeof b);
    mix(&L.opacity, sizeof L.opacity);
    if (!L.rgba.empty()) mix(L.rgba.data(), L.rgba.size());
    return h;
}

// The attachment for a layer: a region on the root bone placed as in the canvas (centred on the origin, y up).
static Attachment layerAttachment(const PsdLayer& L, const std::string& path, int canvasW, int canvasH) {
    Attachment a;
    a.type = AttachmentType::Region;
    a.name = a.path = path;
    a.width = (float)L.width();
    a.height = (float)L.height();
    a.x = (L.left + L.right) / 2.0f - canvasW / 2.0f;
    a.y = canvasH / 2.0f - (L.top + L.bottom) / 2.0f;
    a.color.a = L.opacity;
    return a;
}

int64_t Document::fileStamp(const std::string& path) {
    std::error_code ec;
    auto t = std::filesystem::last_write_time(std::filesystem::path(std::u8string(path.begin(), path.end())), ec);
    if (ec) return 0;
    return (int64_t)t.time_since_epoch().count();
}

int Document::importPsd(const std::string& psdPath, std::string& error, int* hidden) {
    PsdDocument psd;
    if (!readLayeredImage(psdPath, psd, error)) return -1;
    std::string stem = safeFileStem(stripExtension(fileName(psdPath)));
    std::string outDir = imagesDir.empty() ? joinPath(parentDir(psdPath), stem + "_images") : joinPath(imagesDir, stem);
    if (!makeDirs(outDir)) { error = "Cannot create folder " + outDir; return -1; }
    std::string prefix = imagesDir.empty() ? "" : stem + "/"; // attachment path relative to the images folder
    int hid = 0;
    std::vector<const PsdLayer*> vis;
    for (auto& L : psd.layers) { if (L.visible) vis.push_back(&L); else hid++; }
    if (hidden) *hidden = hid;
    if (vis.empty()) { error = "The file has no visible pixel layers"; return -1; }

    // Write the PNGs first so a failure leaves the document untouched.
    std::vector<std::string> names;
    for (auto* L : vis) {
        std::string base = safeFileStem(L->name), n = base;
        for (int i = 2;; i++) {
            bool used = false;
            for (auto& e : names) used |= e == n;
            if (!used) break;
            n = base + "_" + std::to_string(i);
        }
        if (!savePngFile(joinPath(outDir, n + ".png"), L->width(), L->height(), L->rgba.data())) {
            error = "Cannot write " + joinPath(outDir, n + ".png");
            return -1;
        }
        names.push_back(n);
    }

    checkpoint("Import PSD");
    if (imagesDir.empty()) imagesDir = outDir;
    scanImages();
    LayeredSource src;
    src.path = normalizePath(psdPath);
    src.outDir = normalizePath(outDir);
    src.prefix = prefix;
    src.width = psd.width;
    src.height = psd.height;
    src.stamp = fileStamp(psdPath);
    for (size_t i = 0; i < vis.size(); i++) {
        const PsdLayer& L = *vis[i];
        int si = createSlot(0, L.name.empty() ? names[i] : L.name);
        Attachment a = layerAttachment(L, prefix + names[i], psd.width, psd.height);
        data.defaultSkin().set(si, a);
        data.slots[si].attachment = a.name;
        src.layers.push_back({L.name, names[i], L.left, L.top, L.right, L.bottom, layerHash(L)});
    }
    // Importing the same file again replaces its record (the new slots are the ones a reload updates from now on).
    layeredSources.erase(std::remove_if(layeredSources.begin(), layeredSources.end(), [&](const LayeredSource& s) { return s.path == src.path; }), layeredSources.end());
    layeredSources.push_back(std::move(src));
    updatePose();
    return (int)vis.size();
}

bool Document::reloadLayered(int index, std::string& error, ReloadReport* report) {
    ReloadReport rep;
    if (index < 0 || index >= (int)layeredSources.size()) { error = "No such linked file"; return false; }
    LayeredSource& src = layeredSources[index];
    PsdDocument psd;
    if (!readLayeredImage(src.path, psd, error)) return false;
    const int64_t stamp = fileStamp(src.path);

    // Match the visible layers to the recorded ones by name (the n-th layer of a name to the n-th record of it).
    std::vector<const PsdLayer*> vis;
    for (auto& L : psd.layers) if (L.visible) vis.push_back(&L);
    std::vector<int> match(vis.size(), -1);
    std::vector<bool> used(src.layers.size(), false);
    for (size_t i = 0; i < vis.size(); i++)
        for (size_t r = 0; r < src.layers.size(); r++)
            if (!used[r] && src.layers[r].name == vis[i]->name) { match[i] = (int)r; used[r] = true; break; }
    for (bool u : used) rep.missing += !u;

    // Write the PNGs of new and changed layers first; nothing in the document changes if one fails.
    std::set<std::string> taken;
    for (auto& r : src.layers) taken.insert(r.image);
    std::vector<std::string> images(vis.size());
    std::vector<bool> changed(vis.size(), false);
    for (size_t i = 0; i < vis.size(); i++) {
        const PsdLayer& L = *vis[i];
        if (match[i] >= 0) {
            images[i] = src.layers[match[i]].image;
            changed[i] = src.layers[match[i]].hash != layerHash(L);
        } else {
            std::string base = safeFileStem(L.name), n = base;
            for (int k = 2; taken.count(n); k++) n = base + "_" + std::to_string(k);
            taken.insert(n);
            images[i] = n;
            changed[i] = true;
        }
        if (changed[i] && !savePngFile(joinPath(src.outDir, images[i] + ".png"), L.width(), L.height(), L.rgba.data())) {
            error = "Cannot write " + joinPath(src.outDir, images[i] + ".png");
            return false;
        }
    }

    // Resize and move the attachments of changed layers; add the new layers as slots.
    bool needsEdit = false;
    for (size_t i = 0; i < vis.size(); i++) {
        if (!changed[i]) continue;
        if (match[i] < 0) { needsEdit = true; continue; }
        const auto& old = src.layers[match[i]];
        const PsdLayer& L = *vis[i];
        if (old.left != L.left || old.top != L.top || old.right != L.right || old.bottom != L.bottom) needsEdit = true;
    }
    if (needsEdit) {
        checkpoint("Reload " + fileName(src.path));
        Skeleton setup(data);
        setup.updateWorldTransform(Physics::None);
        for (size_t i = 0; i < vis.size(); i++) {
            if (!changed[i]) continue;
            const PsdLayer& L = *vis[i];
            const std::string path = src.prefix + images[i];
            if (match[i] < 0) {
                int si = createSlot(0, L.name.empty() ? images[i] : L.name);
                Attachment a = layerAttachment(L, path, psd.width, psd.height);
                data.defaultSkin().set(si, a);
                data.slots[si].attachment = a.name;
                rep.added++;
                continue;
            }
            const auto& old = src.layers[match[i]];
            const bool sizeChanged = old.right - old.left != L.width() || old.bottom - old.top != L.height();
            // The canvas move of the layer's centre, in world units (y up).
            const Vec2 move{((L.left + L.right) - (old.left + old.right)) / 2.0f, -((L.top + L.bottom) - (old.top + old.bottom)) / 2.0f};
            const bool moved = move.x != 0 || move.y != 0;
            for (Skin& skin : data.skins)
                for (auto& [si, atts] : skin.attachments)
                    for (auto& [name, a] : atts) {
                        const std::string& p = a.path.empty() ? a.name : a.path;
                        if (p != path) continue;
                        if (a.type == AttachmentType::Region) {
                            a.width = (float)L.width();
                            a.height = (float)L.height();
                            if (moved && si < (int)setup.slots.size()) {
                                const Bone& bone = setup.bones[data.slots[si].bone];
                                Vec2 at = bone.localToWorld({a.x, a.y});
                                Vec2 to = bone.worldToLocal({at.x + move.x, at.y + move.y});
                                a.x = to.x; a.y = to.y;
                            }
                        } else if ((a.type == AttachmentType::Mesh || a.type == AttachmentType::LinkedMesh) && sizeChanged) {
                            rep.meshesResized++;
                        }
                    }
            if (moved) rep.moved++;
        }
    }
    for (size_t i = 0; i < vis.size(); i++) if (changed[i] && match[i] >= 0) rep.updated++;

    // The record now describes the file as it is.
    std::vector<LayeredSource::Layer> layers;
    for (size_t i = 0; i < vis.size(); i++) {
        const PsdLayer& L = *vis[i];
        layers.push_back({L.name, images[i], L.left, L.top, L.right, L.bottom, layerHash(L)});
    }
    for (size_t r = 0; r < src.layers.size(); r++) if (!used[r]) layers.push_back(src.layers[r]); // keep the missing ones: they may come back
    src.layers = std::move(layers);
    src.width = psd.width;
    src.height = psd.height;
    src.stamp = stamp;
    scanImages();
    updatePose();
    if (report) *report = rep;
    return true;
}

std::vector<AutoRigPart> Document::autoRigParts(std::vector<int>* slots) const {
    std::vector<AutoRigPart> parts;
    if (slots) slots->clear();
    if (data.bones.empty()) return parts;
    Skeleton setupSk(data);
    setupSk.updateWorldTransform(Physics::None);
    for (int si = 0; si < (int)data.slots.size(); si++) {
        const SlotData& slot = data.slots[si];
        if (slot.bone != 0 || slot.attachment.empty()) continue;
        const Attachment* a = nullptr;
        for (const Skin& skin : data.skins)
            if ((a = skin.get(si, slot.attachment))) break;
        if (!a) continue;
        std::vector<Vec2> local;
        if (a->type == AttachmentType::Region) {
            const float c = cosDeg(a->rotation), s = sinDeg(a->rotation);
            for (int k = 0; k < 4; k++) {
                float lx = (k == 1 || k == 2 ? 0.5f : -0.5f) * a->width * a->scaleX;
                float ly = (k >= 2 ? 0.5f : -0.5f) * a->height * a->scaleY;
                local.push_back({a->x + lx * c - ly * s, a->y + lx * s + ly * c});
            }
        } else if (a->type == AttachmentType::Mesh && !a->isWeighted()) {
            for (size_t i = 0; i + 1 < a->vertices.size(); i += 2) local.push_back({a->vertices[i], a->vertices[i + 1]});
        }
        if (local.empty()) continue;
        AutoRigPart p{slot.name, 1e30f, 1e30f, -1e30f, -1e30f};
        for (Vec2 l : local) {
            Vec2 w = setupSk.bones[0].localToWorld(l);
            p.x0 = std::min(p.x0, w.x); p.y0 = std::min(p.y0, w.y);
            p.x1 = std::max(p.x1, w.x); p.y1 = std::max(p.y1, w.y);
        }
        parts.push_back(p);
        if (slots) slots->push_back(si);
    }
    return parts;
}

int Document::addMotions(const std::vector<std::string>& ids, const MotionOptions& options, std::string& error) {
    if (ids.empty()) { error = "No motion chosen"; return -1; }
    const RigRoles roles = detectRigRoles(data);
    std::vector<Animation> made;
    for (const std::string& id : ids) {
        Animation a;
        if (!makeMotion(data, roles, id, options, a, error)) return -1;
        made.push_back(std::move(a));
    }
    checkpoint(made.size() == 1 ? "Add " + made[0].name + " motion" : "Add motions");
    const int first = (int)data.animations.size();
    for (Animation& a : made) {
        a.name = data.uniqueAnimationName(a.name);
        data.animations.push_back(std::move(a));
    }
    animation = first;
    return (int)made.size();
}

int Document::autoRig(const AutoRigOptions& options, std::string& error) {
    std::vector<int> slots;
    std::vector<AutoRigPart> parts = autoRigParts(&slots);
    if (parts.empty()) { error = "No images sit on the root bone: auto rig makes bones for images that have none yet"; return -1; }
    AutoRigPlan plan = planAutoRig(parts, options);
    if (!plan.error.empty()) { error = plan.error; return -1; }
    // Every step below records its own undo state; they are folded into this one at the end.
    static const char* kMark = "\x01auto rig";
    checkpoint(kMark);
    std::vector<std::string> names; // bone indices move as bones are added (the bone list stays sorted)
    for (const AutoRigBone& b : plan.bones) {
        int parent = b.parent < 0 ? 0 : data.findBone(names[b.parent]);
        int bi = createBone(parent < 0 ? 0 : parent, b.start, b.end, b.name);
        names.push_back(bi >= 0 ? data.bones[bi].name : std::string());
    }
    for (size_t i = 0; i < parts.size(); i++) {
        int bi = data.findBone(names[plan.partBone[i]]);
        if (bi >= 0) reparentSlot(slots[i], bi);
    }
    for (const AutoRigIk& k : plan.ik) {
        Vec2 at = k.target;
        createIk(k.name, {data.findBone(names[k.upper]), data.findBone(names[k.lower])}, -1, &at);
    }
    while (!undoStack.empty() && undoStack.back().label != kMark) undoStack.pop_back();
    if (!undoStack.empty()) undoStack.back().label = "Auto rig";
    int top = data.findBone(names[1]);
    selection = top >= 0 ? std::vector<Sel>{{SelType::Bone, top, ""}} : std::vector<Sel>{};
    updatePose();
    return (int)plan.bones.size();
}

void Document::addRecent(const std::string& path) {
    if (!keepRecent) return;
    std::string p = normalizePath(path);
    recentFiles.erase(std::remove(recentFiles.begin(), recentFiles.end(), p), recentFiles.end());
    recentFiles.insert(recentFiles.begin(), p);
    if (recentFiles.size() > 10) recentFiles.resize(10);
    saveRecent();
}

void Document::loadRecent() {
    std::string text;
    recentFiles.clear();
    if (!readTextFile(joinPath(appDataDir(), "recent.txt"), text)) return;
    size_t s = 0;
    while (s < text.size()) {
        size_t e = text.find('\n', s);
        std::string line = text.substr(s, e == std::string::npos ? std::string::npos : e - s);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) recentFiles.push_back(line);
        if (e == std::string::npos) break;
        s = e + 1;
    }
}

void Document::saveRecent() {
    std::string text;
    for (auto& r : recentFiles) text += r + "\n";
    writeTextFile(joinPath(appDataDir(), "recent.txt"), text);
}

// ---- pre-export checks ----

std::vector<Document::Problem> Document::findProblems() const {
    std::vector<Problem> out;
    auto error = [&](std::string t) { out.push_back({true, std::move(t)}); };
    auto warn = [&](std::string t) { out.push_back({false, std::move(t)}); };
    std::string why;
    if (!validateSkeletonData(data, why)) error("The data is damaged: " + why + " (undo the last change, or reopen the file)");
    // Names: exports and game code find things by name, so two with the same name are ambiguous.
    auto duplicates = [&](const char* what, auto& list) {
        std::set<std::string> seen, reported;
        for (auto& item : list)
            if (!seen.insert(item.name).second && reported.insert(item.name).second)
                error(std::string("Two ") + what + " are named '" + item.name + "': rename one");
    };
    duplicates("bones", data.bones);
    duplicates("slots", data.slots);
    duplicates("skins", data.skins);
    duplicates("animations", data.animations);
    duplicates("events", data.events);
    {
        std::set<std::string> seen, reported;
        auto constraint = [&](const std::string& n) {
            if (!seen.insert(n).second && reported.insert(n).second) error("Two constraints are named '" + n + "': rename one");
        };
        for (auto& c : data.ik) constraint(c.name);
        for (auto& c : data.transforms) constraint(c.name);
        for (auto& c : data.paths) constraint(c.name);
        for (auto& c : data.physics) constraint(c.name);
        for (auto& c : data.sliders) constraint(c.name);
    }
    for (const auto& loop : findConstraintLoops(data)) {
        if (loop.size() == 1) warn("Constraint '" + loop[0] + "' follows a bone that it moves itself: the bones can shake or drift. Move its target bone out of the bones it moves");
        else {
            std::string names;
            for (size_t i = 0; i < loop.size(); i++) names += (i == 0 ? "'" : i + 1 == loop.size() ? " and '" : ", '") + loop[i] + "'";
            warn("Constraints " + names + " follow each other in a circle: the result depends on their order and can shake. Give one of them a target the others do not move");
        }
    }
    for (const BoneData& b : data.bones)
        if (b.scaleX == 0 || b.scaleY == 0)
            warn("Bone '" + b.name + "' is scaled to 0 in setup: its children and images vanish and it cannot be rotated back by hand");
    for (size_t si = 0; si < data.slots.size(); si++)
        for (const Skin& s : data.skins)
            if (auto it = s.attachments.find((int)si); it != s.attachments.end())
                for (const auto& [n, a] : it->second) {
                    const std::string where = data.slots[si].name + "/" + n + (data.skins.size() > 1 ? " (skin " + s.name + ")" : "");
                    if ((a.type == AttachmentType::Region || a.type == AttachmentType::Mesh) && imagePathFor(a).empty())
                        error("Missing image '" + a.imagePath() + "' for " + where);
                    if ((a.type == AttachmentType::Region || a.type == AttachmentType::Mesh) && (a.width > 4096 || a.height > 4096))
                        warn(where + " is " + std::to_string((int)a.width) + " x " + std::to_string((int)a.height) +
                             " px; many phones and some engines load at most 4096 px per image");
                    if (a.isWeighted() && a.isVertex()) {
                        // bones = [count, bone, ...] per vertex; vertices = (x, y, weight) per influence
                        int bad = 0;
                        size_t bi = 0, vi = 0;
                        while (bi < a.bones.size()) {
                            const int count = a.bones[bi++];
                            float sum = 0;
                            for (int k = 0; k < count && vi + 2 < a.vertices.size(); k++, bi++, vi += 3) sum += a.vertices[vi + 2];
                            if (std::fabs(sum - 1) > 0.02f) bad++;
                        }
                        if (bad) warn(where + ": " + std::to_string(bad) + " vertices have weights that do not add up to 100% (use Weights > Normalize)");
                    }
                }
    for (const SlotData& s : data.slots)
        if (!s.attachment.empty() && data.findAttachment(skin, data.findSlot(s.name), s.attachment) == nullptr)
            warn("Slot '" + s.name + "' shows '" + s.attachment + "' in setup, but the active skin has no attachment by that name");
    for (const Animation& an : data.animations) {
        if (an.timelines.empty()) warn("Animation '" + an.name + "' has no keys");
        else if (an.duration() <= 0) warn("Animation '" + an.name + "' lasts 0 seconds (all keys are on frame 0): it will not play");
    }
    return out;
}

} // namespace osteon
