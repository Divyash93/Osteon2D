// Ragdoll (Window > Ragdoll): body parts and joint limits on the bones, a live test in the viewport (let it fall, grab it with
// the mouse, hit it), and keeping a fall as an animation. The settings are Document::ragdoll; the simulation is Ragdoll.h.
#include "Icons.h"
#include "App.h"
#include <algorithm>
#include <cmath>

namespace osteon {

namespace {

constexpr float kMaxTake = 30;   // seconds of a test that are kept
constexpr float kHandleR = 5.0f; // before the UI scale
const ImU32 kLimitCol = IM_COL32(244, 164, 72, 255);

float toDeg(double rad) { return (float)(rad * 180 / 3.14159265358979323846); }
Vec2 turned(float deg, float x, float y) { const float c = cosDeg(deg), s = sinDeg(deg); return {c * x - s * y, s * x + c * y}; }

// The outline of a body part, in the bone's space.
std::vector<Vec2> outline(const RagdollBodyData& p) {
    std::vector<Vec2> out;
    auto add = [&](float x, float y) { const Vec2 v = turned(p.rotation, x, y); out.push_back({p.x + v.x, p.y + v.y}); };
    const float w = p.width / 2, l = p.length / 2;
    if (p.shape == RagdollShape::Box) { add(-l, -w); add(l, -w); add(l, w); add(-l, w); return out; }
    const bool circle = p.shape == RagdollShape::Circle;
    const float r = circle ? w : std::min(w, l), half = circle ? 0 : l - r;
    for (int i = 0; i <= 12; i++) add(half + r * cosDeg(-90 + i * 15.0f), r * sinDeg(-90 + i * 15.0f));
    for (int i = 0; i <= 12; i++) add(-half + r * cosDeg(90 + i * 15.0f), r * sinDeg(90 + i * 15.0f));
    return out;
}

// The lowest point of the parts in the setup pose: where the floor belongs.
float feetHeight(const SkeletonData& d, const RagdollData& r) {
    Skeleton sk(d);
    sk.updateWorldTransform(Physics::None);
    float low = 1e9f;
    for (const RagdollBodyData& p : r.bodies) {
        const int b = d.findBone(p.bone);
        if (b < 0) continue;
        for (Vec2 v : outline(p)) low = std::min(low, sk.bones[b].localToWorld(v).y);
    }
    return low < 1e8f ? low : 0;
}

} // namespace

// Where the limits of a part are drawn: the joint, the direction of the setup pose (degrees, world) and which way angles count.
bool Editor::ragdollJoint(const RagdollBodyData& p, Vec2& at, float& zero, float& sign) {
    const SkeletonData& d = doc.data;
    const int b = d.findBone(p.bone);
    if (b < 0 || doc.sk.needsRebuild(d)) return false;
    int parent = d.bones[b].parent;
    while (parent >= 0 && doc.ragdoll.find(d.bones[parent].name) < 0) parent = d.bones[parent].parent;
    if (parent < 0) return false; // the part everything hangs from has no joint
    Skeleton setup(d);
    setup.updateWorldTransform(Physics::None);
    auto angle = [](const Bone& bone) { return toDeg(std::atan2((double)bone.c, (double)bone.a)); };
    const Bone& q = setup.bones[d.bones[b].parent];
    at = {doc.sk.bones[b].worldX, doc.sk.bones[b].worldY};
    zero = angle(doc.sk.bones[parent]) + angle(setup.bones[b]) - angle(setup.bones[parent]);
    sign = q.a * q.d - q.b * q.c < 0 ? -1.0f : 1.0f;
    return true;
}

// ---- the test ----

void Editor::startRagdollTest() {
    if (doc.ragdoll.empty()) return;
    stopRagdollTest();
    doc.updatePose();
    ragRun = Ragdoll(doc.data, doc.ragdoll);
    ragSeen = doc.ragdoll;
    if (ragRun.bodyCount() == 0) { setStatus(tr("None of the body parts has its bone in this rig")); return; }
    if (!ragFloorSet) { ragFloor = feetHeight(doc.data, doc.ragdoll); ragFloorSet = true; }
    RagdollCollider ground;
    ground.y = ragFloor;
    ragRun.colliders = {ground};
    if (ragWalls && ragKind == 0) { // at the edges of what is shown, so a throw stays in view
        RagdollCollider left, right;
        left.nx = 1; left.ny = 0; left.x = toWorld(vpOrigin).x;
        right.nx = -1; right.ny = 0; right.x = toWorld(ImVec2(vpOrigin.x + vpSize.x, vpOrigin.y)).x;
        ragRun.colliders.push_back(left);
        ragRun.colliders.push_back(right);
    }
    ragTake.clear();
    ragClock = 0;
    if (ragKind == 0) {
        doc.playing = false;
        ragRun.start(doc.sk, ragPush[0], ragPush[1]);
        doc.beginRagdollTake(ragTake, doc.sk, ragRun);
        ragTake.frames.clear();
        doc.addRagdollFrame(ragTake, doc.sk, 0);
    } else if (ragKind == 1 && !ragRun.startPart(doc.sk, ragSel)) {
        setStatus(tr("Choose a body part in the list first"));
        return;
    }
    ragMode = doc.mode; ragAnim = doc.animation; ragBones = doc.data.bones.size();
    ragTest = true;
    doc.ragdollRun = &ragRun;
    drag = Drag();
    ragDrag = RagDrag();
}

void Editor::stopRagdollTest() {
    if (!ragTest) return;
    ragTest = false;
    ragHitting = false;
    doc.ragdollRun = nullptr;
    doc.sk.overrides.clear();
    doc.simInvalid = true;
    doc.updatePose();
}

void Editor::tickRagdoll(float dt) {
    if (ragPath != doc.projectPath) { // another project
        ragPath = doc.projectPath;
        ragFloorSet = false;
        if (doc.ragdoll.find(ragSel) < 0) { ragSel.clear(); stopRagdollTest(); ragTake.clear(); }
    }
    if (!ragTest) return;
    if (!showRagdoll || doc.mode != ragMode || doc.animation != ragAnim || doc.data.bones.size() != ragBones || doc.ragdoll.empty()) { stopRagdollTest(); return; }
    if (!(doc.ragdoll == ragSeen)) { ragRun.configure(doc.data, doc.ragdoll); ragSeen = doc.ragdoll; }
    if (ragRun.colliders[0].y != ragFloor) { ragRun.colliders[0].y = ragFloor; ragRun.wake(); }
    doc.ragdollDelta = std::min(dt, 0.1f);
    if (!ragRun.resting()) ragClock += doc.ragdollDelta; // lying still is not kept
}

void Editor::recordRagdoll() {
    if (!ragTest || ragKind != 0) return;
    if (!ragRun.active()) { stopRagdollTest(); return; } // it is back in the animation
    if (!ragRun.resting() && ragClock < kMaxTake) doc.addRagdollFrame(ragTake, doc.sk, ragClock);
}

// ---- in the viewport ----

void Editor::drawRagdoll(ImDrawList* dl) {
    if (!showRagdoll || doc.ragdoll.empty() || doc.sk.needsRebuild(doc.data)) return;
    const float u = uiScale;
    if (ragTest || ragShapes) { // the floor, with a grip at the left
        if (!ragFloorSet) { ragFloor = feetHeight(doc.data, doc.ragdoll); ragFloorSet = true; }
        const float y = toScreen({0, ragFloor}).y;
        const ImU32 col = uiCol(theme::kAccentSoft, ragDrag.kind == RagDrag::Floor ? 255 : 150);
        dl->AddLine(ImVec2(vpOrigin.x, y), ImVec2(vpOrigin.x + vpSize.x, y), col, 1.5f * u);
        for (float x = std::fmod(vpSize.x / 2 - camX * zoom, 22 * u); x < vpSize.x; x += 22 * u)
            dl->AddLine(ImVec2(vpOrigin.x + x, y), ImVec2(vpOrigin.x + x - 7 * u, y + 7 * u), uiCol(theme::kAccentSoft, 70), 1.0f * u);
    }
    if (ragTest) {
        if (ragHitting) {
            const ImVec2 from = toScreen(ragHitFrom), to = ImGui::GetIO().MousePos;
            dl->AddLine(from, to, kLimitCol, 2.5f * u);
            dl->AddCircleFilled(from, 4 * u, kLimitCol);
            const float dx = to.x - from.x, dy = to.y - from.y, n = std::sqrt(dx * dx + dy * dy);
            if (n > 8 * u) {
                const ImVec2 d(dx / n * 9 * u, dy / n * 9 * u);
                dl->AddTriangleFilled(ImVec2(to.x + d.x, to.y + d.y), ImVec2(to.x - d.y * 0.6f, to.y + d.x * 0.6f), ImVec2(to.x + d.y * 0.6f, to.y - d.x * 0.6f), kLimitCol);
            }
        } else if (ragRun.grabbed() >= 0) dl->AddCircle(ImGui::GetIO().MousePos, 8 * u, uiCol(theme::kAccentSoft), 0, 2 * u);
        const char* msg = tr(ragKind == 2 || (ragKind == 0 && ragMouse == 1) ? "Click a part to hit it, or pull an arrow from it: longer is harder. Esc stops."
                                                                            : "Drag a part to pull and throw it. Esc stops.");
        dl->AddText(ImVec2(vpOrigin.x + (vpSize.x - ImGui::CalcTextSize(msg).x) / 2, vpOrigin.y + 12 * u), uiTextColor(), msg);
        return;
    }
    if (!ragShapes) return;
    auto shapePoints = [&](const RagdollBodyData& p, int b) {
        std::vector<ImVec2> pts;
        for (Vec2 v : outline(p)) pts.push_back(toScreen(doc.sk.bones[b].localToWorld(v)));
        return pts;
    };
    const RagdollBodyData* sel = nullptr;
    for (const RagdollBodyData& p : doc.ragdoll.bodies) {
        const int b = doc.data.findBone(p.bone);
        if (b < 0) continue;
        if (p.bone == ragSel) { sel = &p; continue; }
        const auto pts = shapePoints(p, b);
        const bool hot = p.bone == ragHover;
        dl->AddConvexPolyFilled(pts.data(), (int)pts.size(), uiCol(theme::kAccentSoft, hot ? 70 : 34));
        dl->AddPolyline(pts.data(), (int)pts.size(), uiCol(theme::kAccentSoft, hot ? 255 : 170), ImDrawFlags_Closed, 1.3f * u);
    }
    if (!sel) return;
    const int b = doc.data.findBone(sel->bone);
    const auto pts = shapePoints(*sel, b);
    dl->AddConvexPolyFilled(pts.data(), (int)pts.size(), uiCol(theme::kSelectedHi, 80));
    dl->AddPolyline(pts.data(), (int)pts.size(), IM_COL32(255, 255, 255, 255), ImDrawFlags_Closed, 1.8f * u);
    // How far the joint turns: an arc with a grip at both ends, and a line where the part is now.
    Vec2 at;
    float zero, sign;
    if (sel->limited && ragdollJoint(*sel, at, zero, sign)) {
        const ImVec2 c = toScreen(at);
        const float r = kLimitR * u;
        auto dir = [&](float deg) { return ImVec2(c.x + cosDeg(deg) * r, c.y - sinDeg(deg) * r); };
        std::vector<ImVec2> fan = {c};
        const float lo = std::min(sel->minAngle, sel->maxAngle), hi = std::max(sel->minAngle, sel->maxAngle);
        const int n = std::max(2, (int)((hi - lo) / 6));
        for (int i = 0; i <= n; i++) fan.push_back(dir(zero + sign * (lo + (hi - lo) * i / n)));
        dl->AddConcavePolyFilled(fan.data(), (int)fan.size(), IM_COL32(244, 164, 72, 45));
        dl->AddPolyline(fan.data() + 1, (int)fan.size() - 1, kLimitCol, 0, 2 * u);
        dl->AddLine(c, fan[1], kLimitCol, 1.3f * u);
        dl->AddLine(c, fan.back(), kLimitCol, 1.3f * u);
        const Bone& bone = doc.sk.bones[b];
        const float now = toDeg(std::atan2((double)bone.c, (double)bone.a));
        dl->AddLine(c, dir(now), IM_COL32(255, 255, 255, 200), 1.3f * u);
        for (const ImVec2& p : {fan[1], fan.back()}) { dl->AddCircleFilled(p, kHandleR * u, kLimitCol); dl->AddCircle(p, kHandleR * u, IM_COL32(20, 20, 22, 220), 0, 1.2f * u); }
    }
    for (Vec2 v : ragdollGrips(*sel)) {
        const ImVec2 p = toScreen(doc.sk.bones[b].localToWorld(v));
        const float s = 4 * u;
        dl->AddRectFilled(ImVec2(p.x - s, p.y - s), ImVec2(p.x + s, p.y + s), IM_COL32(255, 255, 255, 255), 1.5f * u);
        dl->AddRect(ImVec2(p.x - s, p.y - s), ImVec2(p.x + s, p.y + s), IM_COL32(20, 20, 22, 220), 1.5f * u, 0, 1.2f * u);
    }
}

// Near end, far end (not on a circle) and one side, in the bone's space.
std::vector<Vec2> Editor::ragdollGrips(const RagdollBodyData& p) const {
    std::vector<Vec2> out;
    for (Vec2 v : {Vec2{-p.length / 2, 0}, Vec2{p.length / 2, 0}, Vec2{0, p.width / 2}}) {
        if (p.shape == RagdollShape::Circle && v.x != 0) continue;
        const Vec2 t = turned(p.rotation, v.x, v.y);
        out.push_back({p.x + t.x, p.y + t.y});
    }
    return out;
}

// The mouse on the parts. True when it was for the ragdoll.
bool Editor::ragdollInput() {
    ragHover.clear();
    if (!showRagdoll || doc.ragdoll.empty() || doc.sk.needsRebuild(doc.data)) { ragDrag = RagDrag(); return false; }
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const Vec2 w = toWorld(mouse);
    const float u = uiScale;
    const bool click = vpHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !panKeyHeld();
    const bool down = ImGui::IsMouseDown(ImGuiMouseButton_Left);

    if (ragTest) {
        hoverBone = hoverSlot = -1;
        auto pick = [&] { // the part of the picture on top, else the nearest shape
            const int slot = pickSlot(mouse);
            const int b = slot >= 0 ? ragRun.bodyFor(doc.data.slots[slot].bone) : -1;
            return b >= 0 ? b : ragRun.bodyAt(w.x, w.y, 8 * u / zoom);
        };
        if (ragKind == 2 || (ragKind == 0 && ragMouse == 1)) { // press on a part, pull the arrow, let go
            if (click) { ragHitBody = pick(); ragHitting = ragHitBody >= 0; ragHitFrom = w; }
            if (ragHitting && !down) {
                float vx = w.x - ragHitFrom.x, vy = w.y - ragHitFrom.y;
                const float pulled = std::hypot(vx, vy) * zoom;
                if (pulled < 8 * u) { // a plain click: knocked away from the side it was hit on
                    float x, y, a;
                    ragRun.bodyTransform(ragHitBody, x, y, a);
                    vx = (ragHitFrom.x <= x ? 0.6f : -0.6f) * doc.ragdoll.gravity;
                    vy = 0.15f * doc.ragdoll.gravity;
                } else { vx *= 5; vy *= 5; }
                if (ragRun.full()) ragRun.pushAt(ragHitBody, ragHitFrom.x, ragHitFrom.y, vx, vy);
                else ragRun.hit(doc.sk, doc.data.bones[ragRun.bodyBone(ragHitBody)].name, vx, vy);
                ragHitting = false;
            }
        } else {
            if (click) { const int b = pick(); if (b >= 0 && ragRun.bodyLoose(b)) ragRun.grab(b, w.x, w.y); }
            if (ragRun.grabbed() >= 0) { if (down) ragRun.moveGrab(w.x, w.y); else ragRun.release(); }
        }
        if (vpHovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        return true; // nothing can be selected or posed while it is limp
    }
    if (!ragShapes) { ragDrag = RagDrag(); return false; }

    const int si = doc.ragdoll.find(ragSel);
    const int sb = si >= 0 ? doc.data.findBone(ragSel) : -1;
    if (ragDrag.kind != RagDrag::None) {
        if (!down || (ragDrag.kind != RagDrag::Floor && sb < 0)) { ragDrag = RagDrag(); doc.commitEdit(); return true; }
        if (!ragDrag.moved && std::hypot(mouse.x - ragDrag.from.x, mouse.y - ragDrag.from.y) < 3) return true;
        ragDrag.moved = true;
        if (ragDrag.kind == RagDrag::Floor) { ragFloor = w.y - ragDrag.world.y; return true; }
        doc.beginExtrasEdit("Ragdoll part", ragDrag.before);
        doc.dirty = true;
        const RagdollBodyData& o = ragDrag.start;
        RagdollBodyData& p = doc.ragdoll.bodies[si];
        const Vec2 l = doc.sk.bones[sb].worldToLocal(w), l0 = doc.sk.bones[sb].worldToLocal(ragDrag.world);
        if (ragDrag.kind == RagDrag::Move) { p.x = o.x + l.x - l0.x; p.y = o.y + l.y - l0.y; }
        else if (ragDrag.kind == RagDrag::Side) {
            const Vec2 v = turned(-o.rotation, l.x - o.x, l.y - o.y);
            p.width = std::max(1.0f, 2 * std::fabs(v.y));
        } else if (ragDrag.kind == RagDrag::Near || ragDrag.kind == RagDrag::Far) { // the other end stays
            const float s = ragDrag.kind == RagDrag::Far ? 1.0f : -1.0f;
            const Vec2 e = turned(o.rotation, -s * o.length / 2, 0), stay{o.x + e.x, o.y + e.y};
            const float dx = (l.x - stay.x) * s, dy = (l.y - stay.y) * s, len = std::hypot(dx, dy);
            if (len > 1) {
                p.length = len;
                p.rotation = o.rotation + wrapDeg(toDeg(std::atan2((double)dy, (double)dx)) - o.rotation);
                p.x = (stay.x + l.x) / 2; p.y = (stay.y + l.y) / 2;
            }
        } else {
            Vec2 at;
            float zero, sign;
            if (!ragdollJoint(p, at, zero, sign)) return true;
            const bool lo = ragDrag.kind == RagDrag::Min;
            const float was = lo ? o.minAngle : o.maxAngle;
            float v = sign * (toDeg(std::atan2((double)w.y - at.y, (double)w.x - at.x)) - zero);
            v = was + wrapDeg(v - was);
            v = std::round(clampf(v, -180, 180));
            if (lo) p.minAngle = std::min(v, p.maxAngle); else p.maxAngle = std::max(v, p.minAngle);
        }
        return true;
    }
    if (!vpHovered || drag.active || picking() || bindMode) return false;

    // What is under the mouse: a grip of the chosen part, then a part, then the floor.
    RagDrag::Kind hit = RagDrag::None;
    auto closeTo = [&](ImVec2 p) { return std::hypot(p.x - mouse.x, p.y - mouse.y) <= 9 * u; };
    if (sb >= 0) {
        const RagdollBodyData& p = doc.ragdoll.bodies[si];
        const auto grips = ragdollGrips(p);
        for (size_t i = 0; i < grips.size(); i++)
            if (closeTo(toScreen(doc.sk.bones[sb].localToWorld(grips[i])))) hit = grips.size() == 1 || i == 2 ? RagDrag::Side : i == 0 ? RagDrag::Near : RagDrag::Far;
        Vec2 at;
        float zero, sign;
        if (hit == RagDrag::None && p.limited && ragdollJoint(p, at, zero, sign)) {
            const ImVec2 c = toScreen(at);
            auto end = [&](float a) { const float d = zero + sign * a; return ImVec2(c.x + cosDeg(d) * kLimitR * u, c.y - sinDeg(d) * kLimitR * u); };
            if (closeTo(end(p.maxAngle))) hit = RagDrag::Max;
            else if (closeTo(end(p.minAngle))) hit = RagDrag::Min;
        }
    }
    std::string over;
    if (hit == RagDrag::None) {
        auto inside = [&](const RagdollBodyData& p) {
            const int b = doc.data.findBone(p.bone);
            if (b < 0) return false;
            const auto o = outline(p);
            bool in = false;
            for (size_t i = 0, j = o.size() - 1; i < o.size(); j = i++) {
                const ImVec2 a = toScreen(doc.sk.bones[b].localToWorld(o[i])), c = toScreen(doc.sk.bones[b].localToWorld(o[j]));
                if ((a.y > mouse.y) != (c.y > mouse.y) && mouse.x < (c.x - a.x) * (mouse.y - a.y) / (c.y - a.y) + a.x) in = !in;
            }
            return in;
        };
        if (si >= 0 && inside(doc.ragdoll.bodies[si])) over = ragSel; // the chosen one keeps the mouse where parts overlap
        for (size_t i = doc.ragdoll.bodies.size(); i-- > 0 && over.empty();) if (inside(doc.ragdoll.bodies[i])) over = doc.ragdoll.bodies[i].bone;
        if (!over.empty()) hit = RagDrag::Move;
        else if (std::fabs(mouse.y - toScreen({0, ragFloor}).y) < 4 * u) hit = RagDrag::Floor;
    }
    if (hit == RagDrag::None) return false;
    hoverBone = hoverSlot = -1;
    ragHover = over;
    ImGui::SetMouseCursor(hit == RagDrag::Floor ? ImGuiMouseCursor_ResizeNS : hit == RagDrag::Move ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_Hand);
    if (click) {
        if (hit == RagDrag::Move) ragSel = over;
        ragDrag.kind = hit;
        ragDrag.from = mouse;
        ragDrag.world = hit == RagDrag::Floor ? Vec2{0, w.y - ragFloor} : w;
        ragDrag.before = doc.extras();
        if (const int i = doc.ragdoll.find(ragSel); i >= 0) ragDrag.start = doc.ragdoll.bodies[i];
    }
    return true;
}

// ---- the window ----

void Editor::ragdollWindow() {
    const float u = uiScale;
    ImGui::SetNextWindowSize(ImVec2(330 * u, 640 * u), ImGuiCond_FirstUseEver);
    minPanelSize(u);
    if (!ImGui::Begin(trWindow("Ragdoll"), &showRagdoll, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    const ImGuiStyle& style = ImGui::GetStyle();
    auto tip = [](const char* text) { if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr(text)); };
    auto dim = [](const char* text) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", tr(text));
        ImGui::PopStyleColor();
    };
    const Document::Extras before = doc.extras();
    bool ch = false;
    auto make = [&] {
        std::string error;
        RagdollData r;
        if (!autoRagdoll(doc.data, r, error)) { setStatus(error); return; }
        doc.ragdoll = r;
        ragFloor = feetHeight(doc.data, r);
        ragFloorSet = true;
        ragPush[0] = std::round(r.gravity * 0.1f); ragPush[1] = 0;
        ragSel = r.bodies.front().bone;
        ragShapes = true;
        ch = true;
        setStatus(std::to_string(r.bodies.size()) + " " + tr("body parts made"));
    };
    const std::vector<int> picked = doc.selectedBones();
    const bool canAdd = !picked.empty() && std::any_of(picked.begin(), picked.end(), [&](int b) { return doc.ragdoll.find(doc.data.bones[b].name) < 0; });
    auto addSelected = [&] {
        for (int b : picked) {
            if (doc.ragdoll.find(doc.data.bones[b].name) >= 0) continue;
            doc.ragdoll.bodies.push_back(ragdollBodyFor(doc.data, b));
            ragSel = doc.data.bones[b].name;
            ch = true;
        }
    };
    const float full = ImGui::GetContentRegionAvail().x, sp = style.ItemSpacing.x;
    if (doc.ragdoll.empty()) {
        dim("The character goes limp: it falls, is thrown or takes a hit, and gets up again. Every game runtime plays it the same way.");
        ImGui::Spacing();
        ImGui::BeginDisabled(doc.data.bones.size() < 2);
        ImGui::PushStyleColor(ImGuiCol_Button, uiVec(theme::kSelectedBg));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, uiVec(theme::kSelectedHi));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
        if (ImGui::Button(tr("Make Ragdoll"), ImVec2(full, 0))) make();
        ImGui::PopStyleColor(3);
        ImGui::EndDisabled();
        tip("Finds the body, arms, legs and head, and gives each a shape, a weight and joint limits");
        ImGui::BeginDisabled(!canAdd);
        if (ImGui::Button(tr("Add Selected Bones"), ImVec2(full, 0))) addSelected();
        ImGui::EndDisabled();
        tip("A body part on every selected bone");
        if (ch) extrasEdited("Make ragdoll", before);
        ImGui::End();
        return;
    }

    // ---- test ----
    const char* kinds[] = {tr("Fall down"), tr("One part goes limp"), tr("Take a hit")};
    ImGui::SetNextItemWidth(full);
    if (ImGui::BeginCombo("##ragkind", kinds[ragKind])) {
        for (int i = 0; i < 3; i++) if (ImGui::Selectable(kinds[i], i == ragKind) && i != ragKind) { stopRagdollTest(); ragKind = i; }
        ImGui::EndCombo();
    }
    tip("What the test shows");
    const float half = (full - sp) / 2;
    if (!ragTest) {
        ImGui::PushStyleColor(ImGuiCol_Button, uiVec(theme::kSelectedBg));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, uiVec(theme::kSelectedHi));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
        const bool go = ImGui::Button(tr("Start Test"), ImVec2(half, 0));
        ImGui::PopStyleColor(3);
        tip("Shows it in the viewport, from the pose you see now");
        if (go) startRagdollTest();
    } else {
        if (ImGui::Button(tr("Stop Test"), ImVec2(half, 0))) stopRagdollTest();
        tip("Back to the pose before (Esc)");
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!ragTest || ragKind == 2 || !ragRun.active());
    if (ImGui::Button(tr("Get Up"), ImVec2(half, 0))) ragRun.getUp(0.6f);
    ImGui::EndDisabled();
    tip("Blends from where it lies back into the animation");
    if (ragKind == 0) {
        ImGui::BeginDisabled(ragTake.frames.size() < 2);
        if (ImGui::Button(tr("Keep as Animation"), ImVec2(full, 0))) {
            const Document::RagdollTake take = ragTake;
            stopRagdollTest();
            const int a = doc.bakeRagdoll(take, "ragdoll");
            if (a >= 0) {
                doc.setMode(Mode::Animate);
                selKeys.clear();
                ragTake.clear();
                setStatus(std::string(tr("Kept as animation:")) + " " + doc.data.animations[a].name);
            }
        }
        ImGui::EndDisabled();
        tip("Makes a normal animation with keys from what you just saw, your throws included");
    }

    // Rows: the name at the left, the control in the rest.
    const float nameW = std::min(118 * u, full * 0.45f);
    auto row = [&](const char* name, const char* help) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", tr(name));
        if (help) tip(help);
        ImGui::SameLine(style.WindowPadding.x + nameW);
        ImGui::SetNextItemWidth(-1);
    };
    if (ragKind == 0) {
        row("Mouse", "What the mouse does while the test runs");
        const char* uses[] = {tr("Pull and throw"), tr("Hit")};
        ImGui::Combo("##ragmouse", &ragMouse, uses, 2);
        row("First push", "Speed at the start, sideways and up. Without a push it sinks down on the spot.");
        ImGui::DragFloat2("##ragpush", ragPush, 5, -20000, 20000, "%.0f");
    }
    row("Floor", "Height of the floor in the test. You can also drag its line in the viewport.");
    ImGui::DragFloat("##ragfloor", &ragFloor, 1, -100000, 100000, "%.0f");
    if (ragKind == 0) {
        ImGui::Checkbox(tr("Walls at the edges of the view"), &ragWalls);
        tip("A throw stays in view. Used from the next start.");
    }

    // ---- body parts ----
    ImGui::Spacing();
    ImGui::SeparatorText((std::string(tr("Body parts")) + "  " + std::to_string(doc.ragdoll.bodies.size())).c_str());
    ImGui::Checkbox(tr("Show and edit in the viewport"), &ragShapes);
    tip("Drag a shape to move it, its squares to resize or turn it, and the orange dots to set how far the joint turns.\nTurn it off to pose the bones.");
    const float rowH = ImGui::GetTextLineHeightWithSpacing();
    ImGui::BeginChild("##ragparts", ImVec2(0, rowH * std::clamp((int)doc.ragdoll.bodies.size(), 3, 8) + 2 * style.WindowPadding.y), ImGuiChildFlags_Borders);
    for (const RagdollBodyData& p : doc.ragdoll.bodies) {
        const bool lost = doc.data.findBone(p.bone) < 0;
        if (lost) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        if (ImGui::Selectable(p.bone.c_str(), p.bone == ragSel)) ragSel = ragListed = p.bone;
        if (p.bone == ragSel && ragListed != ragSel) { ImGui::SetScrollHereY(0.5f); ragListed = ragSel; } // picked in the viewport
        if (lost) { ImGui::PopStyleColor(); tip("This bone is not in the rig any more"); }
        else if (ImGui::IsItemHovered()) ragHover = p.bone;
    }
    ImGui::EndChild();
    ImGui::BeginDisabled(!canAdd);
    if (ImGui::Button(tr("Add Selected Bones"), ImVec2(half, 0))) addSelected();
    ImGui::EndDisabled();
    tip("A body part on every selected bone");
    ImGui::SameLine();
    int si = doc.ragdoll.find(ragSel);
    ImGui::BeginDisabled(si < 0);
    if (ImGui::Button(tr("Remove Part"), ImVec2(half, 0)) && si >= 0) {
        doc.ragdoll.bodies.erase(doc.ragdoll.bodies.begin() + si);
        ragSel = doc.ragdoll.bodies.empty() ? std::string() : doc.ragdoll.bodies[std::min(si, (int)doc.ragdoll.bodies.size() - 1)].bone;
        ch = true;
        si = -1; // its settings come back in the next frame
    }
    ImGui::EndDisabled();

    if (si >= 0) {
        RagdollBodyData& p = doc.ragdoll.bodies[si];
        ImGui::Spacing();
        ImGui::SeparatorText(p.bone.c_str());
        ImGui::PushID(p.bone.c_str());
        row("Shape", nullptr);
        const char* shapes[] = {tr("Capsule"), tr("Box"), tr("Circle")};
        int shape = (int)p.shape;
        if (ImGui::Combo("##shape", &shape, shapes, 3)) { p.shape = (RagdollShape)shape; ch = true; }
        if (p.shape == RagdollShape::Circle) {
            row("Size", nullptr);
            ch |= ImGui::DragFloat("##w", &p.width, 0.5f, 1, 100000, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        } else {
            row("Length, width", nullptr);
            float lw[2] = {p.length, p.width};
            if (ImGui::DragFloat2("##lw", lw, 0.5f, 1, 100000, "%.1f", ImGuiSliderFlags_AlwaysClamp)) { p.length = lw[0]; p.width = lw[1]; ch = true; }
        }
        row("Weight", "Only the balance between the parts matters: a heavy hip and light hands fall best");
        ch |= ImGui::DragFloat("##mass", &p.mass, 0.05f, 0.01f, 10000, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        row("Friction", "0 slides like ice");
        ch |= sliderFloat("##friction", &p.friction, 0, 1, "%.2f");
        row("Bounce", nullptr);
        ch |= sliderFloat("##bounce", &p.bounce, 0, 1, "%.2f");
        row("Muscle", "0 is limp. More pulls the part toward the animation, for a body that still fights.");
        ch |= sliderFloat("##strength", &p.strength, 0, 1, "%.2f");
        Vec2 at;
        float zero, sign;
        if (ragdollJoint(p, at, zero, sign)) {
            ch |= ImGui::Checkbox(tr("Limit the joint"), &p.limited);
            tip("Off: it turns all the way round");
            if (p.limited) {
                row("From, to", "Degrees from the setup pose");
                float r[2] = {p.minAngle, p.maxAngle};
                if (ImGui::DragFloat2("##limits", r, 0.5f, -180, 180, "%.0f\xC2\xB0", ImGuiSliderFlags_AlwaysClamp)) {
                    if (r[0] != p.minAngle) p.minAngle = std::min(r[0], p.maxAngle); else p.maxAngle = std::max(r[1], p.minAngle);
                    ch = true;
                }
            }
        }
        ImGui::PopID();
    }

    // ---- all of it ----
    ImGui::Spacing();
    ImGui::SeparatorText(tr("Whole body"));
    row("Gravity", "How fast it falls. The value made for you suits a grown person of this size.");
    ch |= ImGui::DragFloat("##gravity", &doc.ragdoll.gravity, 5, -100000, 100000, "%.0f");
    row("Air drag", "How fast movement dies in the air. High values look like water.");
    ch |= ImGui::DragFloat("##air", &doc.ragdoll.airDrag, 0.01f, 0, 50, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    row("Loose joints", "How long the joints keep swinging");
    float loose = 1 - std::clamp(doc.ragdoll.jointDamping / 10, 0.0f, 1.0f);
    if (sliderFloat("##loose", &loose, 0, 1, "%.2f")) { doc.ragdoll.jointDamping = (1 - loose) * 10; ch = true; }
    row("All muscles", "Sets the muscle of every part at once");
    float all = 0;
    for (const RagdollBodyData& p : doc.ragdoll.bodies) all += p.strength;
    all /= std::max<size_t>(1, doc.ragdoll.bodies.size());
    if (sliderFloat("##all", &all, 0, 1, "%.2f")) { for (RagdollBodyData& p : doc.ragdoll.bodies) p.strength = all; ch = true; }
    ImGui::Spacing();
    if (ImGui::Button(tr("Make Again"), ImVec2(half, 0))) { stopRagdollTest(); make(); }
    tip("Makes all parts new from the rig. Your changes to them are lost (Ctrl+Z brings them back).");
    ImGui::SameLine();
    if (ImGui::Button(tr("Remove All"), ImVec2(half, 0))) { stopRagdollTest(); doc.ragdoll = RagdollData(); ragSel.clear(); ragTake.clear(); ch = true; }
    tip("This project has no ragdoll any more (Ctrl+Z brings it back)");
    if (ch) extrasEdited("Ragdoll", before);
    ImGui::End();
}

} // namespace osteon
