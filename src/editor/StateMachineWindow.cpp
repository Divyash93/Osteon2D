// Window > State Machine: a graph of states and transitions, parameters, live play in the Preview panel and the
// transition blend preview.
#include "App.h"
#include "Icons.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace osteon {

namespace {

ImVec2 add(ImVec2 a, ImVec2 b) { return ImVec2(a.x + b.x, a.y + b.y); }
ImVec2 sub(ImVec2 a, ImVec2 b) { return ImVec2(a.x - b.x, a.y - b.y); }
ImVec2 mul(ImVec2 a, float s) { return ImVec2(a.x * s, a.y * s); }

float segmentDistance(ImVec2 p, ImVec2 a, ImVec2 b) {
    const ImVec2 ab = sub(b, a), ap = sub(p, a);
    const float len2 = ab.x * ab.x + ab.y * ab.y;
    const float t = len2 > 0 ? std::clamp((ap.x * ab.x + ap.y * ab.y) / len2, 0.0f, 1.0f) : 0;
    const ImVec2 q = add(a, mul(ab, t));
    return std::hypot(p.x - q.x, p.y - q.y);
}

/** The state a transition is previewed from: its from state, or for Any State the first other state. */
int blendFromState(const StateMachine& m, const SmTransition& t) {
    if (!t.anyState) return m.findState(t.from);
    for (int i = 0; i < (int)m.states.size(); i++)
        if (m.states[i].name != t.to) return i;
    return -1;
}

int stateAnimation(const SkeletonData& d, const StateMachine& m, int state) {
    return state >= 0 && state < (int)m.states.size() ? d.findAnimation(m.states[state].animation) : -1;
}

float animDuration(const SkeletonData& d, int anim) { return anim >= 0 ? d.animations[anim].duration() : 0; }

bool stateMissingAnimation(const SkeletonData& d, const SmState& s) { return !s.animation.empty() && d.findAnimation(s.animation) < 0; }

const char* opLabel(SmOp op) {
    switch (op) {
    case SmOp::IsTrue: return tr("is true");
    case SmOp::IsFalse: return tr("is false");
    case SmOp::Triggered: return tr("triggered");
    default: return smOpName(op);
    }
}

const char* typeLabel(SmParamType t) {
    switch (t) {
    case SmParamType::Bool: return tr("Bool");
    case SmParamType::Trigger: return tr("Trigger");
    case SmParamType::Float: return tr("Float");
    case SmParamType::Int: return tr("Int");
    }
    return "";
}

} // namespace

bool Editor::stateMachinePreview(float dt) {
    StateMachine& m = doc.stateMachine;
    SkeletonData& d = doc.data;
    const bool blend = !smPlaying && smBlendFrame >= ImGui::GetFrameCount() - 1 && smSelTrans >= 0 && smSelTrans < (int)m.transitions.size();
    if (smPlaying && m.states.empty()) smPlaying = false;
    if (!smPlaying && !blend) return false;
    const float u = uiScale;
    previewSk.skin = doc.skin;
    if (smPlaying) {
        smRunner.machine = &m;
        if (ImGui::Button(tr("Stop"))) smPlaying = false;
        ImGui::SameLine();
        ImGui::Text("%s %s", tr("State:"), smRunner.currentState().empty() ? "-" : smRunner.currentState().c_str());
        if (smRunner.transitionProgress() >= 0) {
            ImGui::SameLine();
            const std::string label = smRunner.previousState() + " > " + smRunner.currentState();
            ImGui::ProgressBar(smRunner.transitionProgress(), ImVec2(160 * u, 0), label.c_str());
        }
        ImGui::SameLine(); ImGui::SetNextItemWidth(140 * u); sliderFloat("Speed", &previewSpeed, 0.1f, 2);
        previewState.timeScale = previewSpeed;
        smRunner.update(dt, previewState);
        previewSk.setToSetupPose();
        previewState.apply(previewSk);
        return true;
    }
    const SmTransition& t = m.transitions[smSelTrans];
    const int fs = blendFromState(m, t), ts = m.findState(t.to);
    const int fa = stateAnimation(d, m, fs), ta = stateAnimation(d, m, ts);
    const float mix = std::max(0.0f, t.mix);
    if (smPlayTransition) { // the from pose a moment, the crossfade, the to pose a moment, again
        smBlendT += dt * previewSpeed;
        if (smBlendT > mix + 0.4f) smBlendT = -0.4f;
    }
    const float bt = std::clamp(smBlendT, 0.0f, mix);
    ImGui::Text("%s  %s > %s  %.2fs / %.2fs", tr("Blend preview"), fs >= 0 ? m.states[fs].name.c_str() : "-", t.to.c_str(), bt, mix);
    const bool fl = fs >= 0 ? m.states[fs].loop : true, tl = ts >= 0 ? m.states[ts].loop : true;
    const float fsp = fs >= 0 ? m.states[fs].speed : 1, tsp = ts >= 0 ? m.states[ts].speed : 1;
    poseTransition(d, previewSk, fa, fl, smFromTime, fsp, ta, tl, tsp, mix, bt);
    if (smGhosts) {
        if (smGhostFrom.needsRebuild(d)) smGhostFrom.build(d);
        if (smGhostTo.needsRebuild(d)) smGhostTo.build(d);
        smGhostFrom.skin = smGhostTo.skin = doc.skin;
        poseTransition(d, smGhostFrom, -1, false, 0, 1, fa, fl, 1, 0, smFromTime + bt * fsp);
        poseTransition(d, smGhostTo, -1, false, 0, 1, ta, tl, 1, 0, bt * tsp);
    }
    return true;
}

void Editor::stateMachineGhosts(const RenderOptions& opt) {
    const bool blend = !smPlaying && smGhosts && smBlendFrame >= ImGui::GetFrameCount() - 1 && smSelTrans >= 0 &&
                       smSelTrans < (int)doc.stateMachine.transitions.size();
    if (!blend || smGhostFrom.bones.empty() || smGhostTo.bones.empty()) return;
    for (Skeleton* g : {&smGhostFrom, &smGhostTo}) { // follow the preview's position (Root Motion travel)
        g->x = previewSk.x;
        g->y = previewSk.y;
        g->updateWorldTransform(Physics::None);
    }
    RenderOptions o = opt;
    o.alphaScale = 0.3f;
    auto path = [this](const Attachment& a, int seq) { return doc.imagePathFor(a, seq); };
    o.tint = {1, 0.45f, 0.4f, 1};
    gfx.drawSkeleton(smGhostFrom, path, o);
    o.tint = {0.4f, 0.6f, 1, 1};
    gfx.drawSkeleton(smGhostTo, path, o);
}

void Editor::stateMachineWindow() {
    const float u = uiScale;
    ImGui::SetNextWindowSize(ImVec2(900 * u, 520 * u), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(trWindow("State Machine"), &showStateMachine, ImGuiWindowFlags_NoCollapse)) { smGraphFocused = false; ImGui::End(); return; }
    StateMachine& m = doc.stateMachine;
    SkeletonData& d = doc.data;
    if (smSelState >= (int)m.states.size()) smSelState = -1;
    if (smSelTrans >= (int)m.transitions.size()) smSelTrans = -1;
    auto changed = [&] { doc.dirty = true; };

    // Toolbar.
    if (smPlaying ? ImGui::Button(tr("Stop")) : ImGui::Button(tr("Play"))) {
        smPlaying = !smPlaying;
        if (smPlaying) {
            smRunner = StateMachineRunner(&m);
            smRunner.reset();
            previewState = AnimationState(&d);
            showPreview = true;
        }
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Runs the machine in the Preview panel"));
    ImGui::SameLine();
    ImGui::BeginDisabled(!smPlaying);
    if (ImGui::Button(tr("Restart"))) { smRunner.reset(); previewState = AnimationState(&d); }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (smPlaying) ImGui::Text("%s %s", tr("State:"), smRunner.currentState().c_str());
    else if (smLinking) ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "%s", tr("Click the state the transition goes to (Esc cancels)."));
    else ImGui::TextDisabled("%s", tr("Right-click the graph to add states."));

    const float sideW = 310 * u;
    const ImVec2 avail = ImGui::GetContentRegionAvail();

    // Graph.
    ImGui::BeginChild("##smgraph", ImVec2(std::max(120 * u, avail.x - sideW - 8 * u), 0), ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    smGraphFocused = ImGui::IsWindowFocused();
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImVec2 size = ImGui::GetContentRegionAvail();
        size.x = std::max(size.x, 50.0f);
        size.y = std::max(size.y, 50.0f);
        ImGui::InvisibleButton("##canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
        const bool hovered = ImGui::IsItemHovered();
        const ImGuiIO& io = ImGui::GetIO();
        dl->PushClipRect(p0, add(p0, size), true);
        dl->AddRectFilled(p0, add(p0, size), IM_COL32(26, 27, 31, 255));
        const ImVec2 origin(p0.x + size.x / 2 + smPanX, p0.y + size.y / 2 + smPanY);
        const ImVec2 half(62 * u, 15 * u);
        auto nodePos = [&](int i) { return i < 0 ? ImVec2(origin.x + m.anyX * u, origin.y + m.anyY * u) : ImVec2(origin.x + m.states[i].x * u, origin.y + m.states[i].y * u); };
        auto inside = [&](ImVec2 p, int i) { const ImVec2 c = nodePos(i); return std::fabs(p.x - c.x) <= half.x && std::fabs(p.y - c.y) <= half.y; };
        auto hitNode = [&](ImVec2 p) { // -1 Any State, -2 nothing
            for (int i = (int)m.states.size() - 1; i >= 0; i--) if (inside(p, i)) return i;
            return inside(p, -1) ? -1 : -2;
        };
        // Where a transition's arrow runs: box edge to box edge, moved sideways so A>B and B>A do not overlap.
        auto arrow = [&](const SmTransition& t, ImVec2& a, ImVec2& b) {
            const int fi = t.anyState ? -1 : m.findState(t.from), ti = m.findState(t.to);
            if (ti < 0 || (!t.anyState && fi < 0)) return false;
            ImVec2 pa = nodePos(fi), pb = nodePos(ti);
            if (!t.anyState && fi == ti) { a = ImVec2(pa.x - 20 * u, pa.y - half.y); b = ImVec2(pa.x + 20 * u, pa.y - half.y); return true; }
            ImVec2 dir = sub(pb, pa);
            const float len = std::hypot(dir.x, dir.y);
            if (len < 1) return false;
            dir = mul(dir, 1 / len);
            const ImVec2 side(-dir.y * 6 * u, dir.x * 6 * u);
            const float edge = std::min(dir.x != 0 ? half.x / std::fabs(dir.x) : 1e9f, dir.y != 0 ? half.y / std::fabs(dir.y) : 1e9f);
            a = add(add(pa, mul(dir, edge)), side);
            b = add(sub(pb, mul(dir, edge)), side);
            return true;
        };
        const int activeT = smPlaying ? smRunner.activeTransition() : -1;
        for (int i = 0; i < (int)m.transitions.size(); i++) {
            const SmTransition& t = m.transitions[i];
            ImVec2 a, b;
            if (!arrow(t, a, b)) continue;
            const bool sel = i == smSelTrans, active = i == activeT;
            const ImU32 col = active ? IM_COL32(90, 230, 120, 255) : sel ? IM_COL32(255, 150, 40, 255) : IM_COL32(150, 152, 160, 255);
            const float w = (active || sel ? 2.5f : 1.5f) * u;
            const bool self = !t.anyState && t.from == t.to;
            ImVec2 mid;
            if (self) {
                dl->AddBezierCubic(a, ImVec2(a.x - 10 * u, a.y - 34 * u), ImVec2(b.x + 10 * u, b.y - 34 * u), b, col, w);
                mid = ImVec2((a.x + b.x) / 2, a.y - 25 * u);
            } else {
                dl->AddLine(a, b, col, w);
                mid = mul(add(a, b), 0.5f);
            }
            ImVec2 dir = self ? ImVec2(1, 0) : sub(b, a);
            const float len = std::max(1.0f, std::hypot(dir.x, dir.y));
            dir = mul(dir, 1 / len);
            const ImVec2 n(-dir.y, dir.x), tip = add(mid, mul(dir, 6 * u));
            dl->AddTriangleFilled(tip, add(sub(mid, mul(dir, 4 * u)), mul(n, 5 * u)), sub(sub(mid, mul(dir, 4 * u)), mul(n, 5 * u)), col);
            if (active && !self) dl->AddCircleFilled(add(a, mul(sub(b, a), smRunner.transitionProgress())), 4 * u, col);
        }
        // Boxes.
        auto drawBox = [&](int i) {
            const ImVec2 c = nodePos(i), lo = sub(c, half), hi = add(c, half);
            const bool any = i < 0;
            const bool current = !any && smPlaying && m.states[i].name == smRunner.currentState();
            const bool sel = any ? smSelAny : i == smSelState;
            const bool missing = !any && stateMissingAnimation(d, m.states[i]);
            const bool entry = !any && i == m.entryState();
            ImU32 fill = any ? IM_COL32(40, 70, 110, 255) : current ? IM_COL32(40, 130, 70, 255) : IM_COL32(58, 60, 68, 255);
            dl->AddRectFilled(lo, hi, fill, 5 * u);
            if (entry) dl->AddRectFilled(lo, ImVec2(lo.x + 5 * u, hi.y), IM_COL32(90, 200, 110, 255), 5 * u, ImDrawFlags_RoundCornersLeft);
            const ImU32 border = sel ? IM_COL32(255, 150, 40, 255) : missing ? IM_COL32(230, 70, 60, 255) : IM_COL32(95, 98, 110, 255);
            dl->AddRect(lo, hi, border, 5 * u, 0, (sel || missing ? 2.0f : 1.0f) * u);
            const char* label = any ? tr("Any State") : m.states[i].name.c_str();
            const ImVec2 ts = ImGui::CalcTextSize(label);
            dl->PushClipRect(lo, hi, true);
            dl->AddText(ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), missing ? IM_COL32(255, 120, 110, 255) : IM_COL32(230, 230, 235, 255), label);
            dl->PopClipRect();
        };
        drawBox(-1);
        for (int i = 0; i < (int)m.states.size(); i++) drawBox(i);
        if (smLinking) {
            if (smLinkFrom >= -1 && smLinkFrom < (int)m.states.size())
                dl->AddLine(nodePos(smLinkFrom), io.MousePos, IM_COL32(255, 190, 80, 255), 2 * u);
            else smLinking = false;
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) smLinking = false;
        }
        dl->PopClipRect();

        // Mouse.
        const ImVec2 mp = io.MousePos;
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            const int h = hitNode(mp);
            smDragNode = -2;
            smPanning = false;
            if (smLinking) {
                if (h >= 0) {
                    SmTransition t;
                    t.anyState = smLinkFrom < 0;
                    if (!t.anyState) t.from = m.states[smLinkFrom].name;
                    t.to = m.states[h].name;
                    m.transitions.push_back(t);
                    smSelTrans = (int)m.transitions.size() - 1;
                    smSelState = -1; smSelAny = false;
                    changed();
                }
                smLinking = false;
            } else if (h != -2) {
                smSelAny = h == -1;
                smSelState = h >= 0 ? h : -1;
                smSelTrans = -1;
                smDragNode = h;
            } else {
                int hit = -1;
                for (int i = 0; i < (int)m.transitions.size() && hit < 0; i++) {
                    ImVec2 a, b;
                    if (!arrow(m.transitions[i], a, b)) continue;
                    if (!m.transitions[i].anyState && m.transitions[i].from == m.transitions[i].to) { if (std::hypot(mp.x - (a.x + b.x) / 2, mp.y - (a.y - 25 * u)) < 10 * u) hit = i; }
                    else if (segmentDistance(mp, a, b) < 6 * u) hit = i;
                }
                smSelTrans = hit;
                smSelState = -1; smSelAny = false;
                smPanning = hit < 0;
            }
        }
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsItemActive() && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) {
            if (smDragNode == -1) { m.anyX += io.MouseDelta.x / u; m.anyY += io.MouseDelta.y / u; changed(); }
            else if (smDragNode >= 0 && smDragNode < (int)m.states.size()) { m.states[smDragNode].x += io.MouseDelta.x / u; m.states[smDragNode].y += io.MouseDelta.y / u; changed(); }
            else if (smPanning) { smPanX += io.MouseDelta.x; smPanY += io.MouseDelta.y; }
        }
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) { smPanX += io.MouseDelta.x; smPanY += io.MouseDelta.y; }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) { smDragNode = -2; smPanning = false; }
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            smCtxNode = hitNode(mp);
            smCtxX = (mp.x - origin.x) / u;
            smCtxY = (mp.y - origin.y) / u;
            smLinking = false;
            ImGui::OpenPopup("##smctx");
        }
        if (ImGui::BeginPopup("##smctx")) {
            if (smCtxNode >= -1 && smCtxNode < (int)m.states.size()) {
                if (ImGui::MenuItem(tr("Add Transition"))) { smLinking = true; smLinkFrom = smCtxNode; }
                if (smCtxNode >= 0) {
                    if (ImGui::MenuItem(tr("Set as Entry"))) { m.entry = m.states[smCtxNode].name; changed(); }
                    if (ImGui::MenuItem(tr("Delete State"))) { m.removeState(smCtxNode); smSelState = smSelTrans = -1; changed(); }
                }
            } else {
                auto addState = [&](const std::string& name, const std::string& anim) {
                    SmState s;
                    s.name = m.uniqueStateName(name);
                    s.animation = anim;
                    s.x = smCtxX; s.y = smCtxY;
                    m.states.push_back(s);
                    if (m.entry.empty()) m.entry = s.name;
                    smSelState = (int)m.states.size() - 1;
                    smSelTrans = -1; smSelAny = false;
                    changed();
                };
                if (ImGui::MenuItem(tr("Add State"))) addState("State", "");
                if (!d.animations.empty()) {
                    ImGui::Separator();
                    ImGui::TextDisabled("%s", tr("Add a state that plays:"));
                    for (const Animation& a : d.animations)
                        if (ImGui::MenuItem(a.name.c_str())) addState(a.name, a.name);
                }
            }
            ImGui::EndPopup();
        }
        if (smGraphFocused && !io.WantTextInput && (ImGui::IsKeyPressed(ImGuiKey_Delete) || ImGui::IsKeyPressed(ImGuiKey_Backspace))) {
            if (smSelState >= 0) { m.removeState(smSelState); smSelState = -1; changed(); }
            else if (smSelTrans >= 0) { m.transitions.erase(m.transitions.begin() + smSelTrans); smSelTrans = -1; changed(); }
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();

    // Side panel: parameters, then the selected state or transition.
    ImGui::BeginChild("##smside", ImVec2(0, 0));
    if (ImGui::CollapsingHeader(tr("Parameters"), ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("%s", smPlaying ? tr("Live values") : tr("Starting values"));
        int removeAt = -1;
        for (int i = 0; i < (int)m.params.size(); i++) {
            SmParam& p = m.params[i];
            ImGui::PushID(i);
            char buf[96];
            std::snprintf(buf, sizeof buf, "%s", p.name.c_str());
            ImGui::SetNextItemWidth(100 * u);
            if (ImGui::InputText("##name", buf, sizeof buf)) {
                const std::string n = buf;
                if (!n.empty() && m.findParam(n) < 0) { m.renameParam(p.name, n); changed(); }
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%-7s", typeLabel(p.type));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(80 * u);
            const std::string name = p.name;
            switch (p.type) {
            case SmParamType::Bool: {
                bool v = (smPlaying ? smRunner.value(name) : p.def) != 0;
                if (ImGui::Checkbox("##v", &v)) { if (smPlaying) smRunner.setBool(name, v); else { p.def = v ? 1.0f : 0.0f; changed(); } }
                break;
            }
            case SmParamType::Trigger: {
                ImGui::BeginDisabled(!smPlaying);
                const bool pending = smPlaying && smRunner.triggerPending(name);
                if (pending) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.5f, 0.1f, 1));
                if (ImGui::Button(tr("Fire"), ImVec2(80 * u, 0))) smRunner.fireTrigger(name);
                if (pending) ImGui::PopStyleColor();
                ImGui::EndDisabled();
                break;
            }
            case SmParamType::Float: {
                float v = smPlaying ? smRunner.value(name) : p.def;
                if (ImGui::DragFloat("##v", &v, 0.01f, 0, 0, "%.2f") && std::isfinite(v)) { if (smPlaying) smRunner.setFloat(name, v); else { p.def = v; changed(); } }
                break;
            }
            case SmParamType::Int: {
                int v = (int)std::lround(smPlaying ? smRunner.value(name) : p.def);
                if (ImGui::DragInt("##v", &v, 0.1f)) { if (smPlaying) smRunner.setInt(name, v); else { p.def = (float)v; changed(); } }
                break;
            }
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("x")) removeAt = i;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Remove the parameter and its conditions"));
            ImGui::PopID();
        }
        if (removeAt >= 0) { m.removeParam(removeAt); changed(); }
        if (ImGui::Button(tr("Add Parameter"))) ImGui::OpenPopup("##smaddparam");
        if (ImGui::BeginPopup("##smaddparam")) {
            const SmParamType types[] = {SmParamType::Bool, SmParamType::Trigger, SmParamType::Float, SmParamType::Int};
            const char* bases[] = {"isGrounded", "jump", "speed", "count"};
            for (int k = 0; k < 4; k++)
                if (ImGui::MenuItem(typeLabel(types[k]))) {
                    m.params.push_back({m.uniqueParamName(bases[k]), types[k], 0});
                    changed();
                }
            ImGui::EndPopup();
        }
    }
    ImGui::Spacing();
    if (smSelState >= 0) {
        SmState& s = m.states[smSelState];
        ImGui::SeparatorText(tr("State"));
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s", s.name.c_str());
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputText("##sname", buf, sizeof buf)) {
            const std::string n = buf;
            if (!n.empty() && m.findState(n) < 0) { m.renameState(s.name, n); changed(); }
        }
        const bool missing = stateMissingAnimation(d, s);
        ImGui::SetNextItemWidth(-1);
        if (missing) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.45f, 0.4f, 1));
        const bool open = ImGui::BeginCombo("##sanim", s.animation.empty() ? tr("(no animation)") : s.animation.c_str());
        if (missing) ImGui::PopStyleColor();
        if (open) {
            if (ImGui::Selectable(tr("(no animation)"), s.animation.empty())) { s.animation.clear(); changed(); }
            for (const Animation& a : d.animations)
                if (ImGui::Selectable(a.name.c_str(), a.name == s.animation)) { s.animation = a.name; changed(); }
            ImGui::EndCombo();
        }
        if (missing) ImGui::TextColored(ImVec4(1, 0.45f, 0.4f, 1), "%s", tr("This animation was deleted. Choose another."));
        if (ImGui::Checkbox(tr("Loop"), &s.loop)) changed();
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90 * u);
        if (ImGui::DragFloat(tr("Speed"), &s.speed, 0.01f, 0, 10, "%.2fx")) { s.speed = std::clamp(s.speed, 0.0f, 10.0f); changed(); }
        if (smSelState == m.entryState()) ImGui::TextDisabled("%s", tr("Entry state"));
        else if (ImGui::Button(tr("Set as Entry"))) { m.entry = s.name; changed(); }
        ImGui::SameLine();
        if (ImGui::Button(tr("Delete State"))) { m.removeState(smSelState); smSelState = -1; changed(); }
    } else if (smSelTrans >= 0) {
        SmTransition& t = m.transitions[smSelTrans];
        if (smLastSelTrans != smSelTrans) { // a new selection: preview it from its exit time
            smLastSelTrans = smSelTrans;
            const int fa = stateAnimation(d, m, blendFromState(m, t));
            smFromTime = t.hasExitTime ? t.exitTime * animDuration(d, fa) : 0;
            smBlendT = 0;
        }
        ImGui::SeparatorText(tr("Transition"));
        ImGui::Text("%s  >  %s", t.anyState ? tr("Any State") : t.from.c_str(), t.to.c_str());
        int removeCond = -1;
        for (int i = 0; i < (int)t.conditions.size(); i++) {
            SmCondition& c = t.conditions[i];
            ImGui::PushID(i);
            const int pi = m.findParam(c.param);
            ImGui::SetNextItemWidth(100 * u);
            if (ImGui::BeginCombo("##cp", c.param.c_str())) {
                for (const SmParam& p : m.params)
                    if (ImGui::Selectable(p.name.c_str(), p.name == c.param)) {
                        c.param = p.name;
                        if (!smOpValid(p.type, c.op)) c.op = smDefaultOp(p.type);
                        changed();
                    }
                ImGui::EndCombo();
            }
            if (pi >= 0) {
                const SmParamType type = m.params[pi].type;
                ImGui::SameLine();
                ImGui::SetNextItemWidth(70 * u);
                if (ImGui::BeginCombo("##op", opLabel(c.op))) {
                    const SmOp ops[] = {SmOp::IsTrue, SmOp::IsFalse, SmOp::Triggered, SmOp::Greater, SmOp::Less, SmOp::Equal, SmOp::NotEqual};
                    for (SmOp o : ops)
                        if (smOpValid(type, o) && ImGui::Selectable(opLabel(o), o == c.op)) { c.op = o; changed(); }
                    ImGui::EndCombo();
                }
                if (type == SmParamType::Float || type == SmParamType::Int) {
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(60 * u);
                    if (type == SmParamType::Int) {
                        int v = (int)std::lround(c.value);
                        if (ImGui::DragInt("##cv", &v, 0.1f)) { c.value = (float)v; changed(); }
                    } else if (ImGui::DragFloat("##cv", &c.value, 0.01f, 0, 0, "%.2f")) {
                        if (!std::isfinite(c.value)) c.value = 0;
                        changed();
                    }
                }
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("x")) removeCond = i;
            ImGui::PopID();
        }
        if (removeCond >= 0) { t.conditions.erase(t.conditions.begin() + removeCond); changed(); }
        ImGui::BeginDisabled(m.params.empty());
        if (ImGui::Button(tr("Add Condition"))) {
            t.conditions.push_back({m.params[0].name, smDefaultOp(m.params[0].type), 0});
            changed();
        }
        ImGui::EndDisabled();
        if (m.params.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr("Add a parameter first"));
        if (t.conditions.empty() && !t.hasExitTime) ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "%s", tr("No conditions: taken at once."));
        if (ImGui::Checkbox(tr("Exit time"), &t.hasExitTime)) changed();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Waits until this much of the animation has played"));
        if (t.hasExitTime) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1);
            if (ImGui::SliderFloat("##exit", &t.exitTime, 0, 1, "%.2f")) { t.exitTime = std::clamp(t.exitTime, 0.0f, 1.0f); changed(); }
        }
        if (ImGui::Checkbox(tr("Interruptible"), &t.interruptible)) changed();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Other transitions may cut the crossfade short"));

        // Item 18: the blend preview.
        ImGui::SeparatorText(tr("Blend preview"));
        smBlendFrame = ImGui::GetFrameCount();
        if (!showPreview) { if (ImGui::Button(tr("Show Preview"))) showPreview = true; }
        const int fa = stateAnimation(d, m, blendFromState(m, t));
        ImGui::SetNextItemWidth(120 * u);
        if (ImGui::DragFloat(tr("Mix"), &t.mix, 0.005f, 0, 5, "%.2fs")) { t.mix = std::clamp(t.mix, 0.0f, 5.0f); changed(); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Crossfade length in seconds"));
        ImGui::SetNextItemWidth(120 * u);
        ImGui::SliderFloat(tr("From time"), &smFromTime, 0, std::max(0.001f, animDuration(d, fa)), "%.2fs");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Where the from animation is when the transition starts"));
        ImGui::SetNextItemWidth(120 * u);
        float bt = std::clamp(smBlendT, 0.0f, t.mix);
        if (ImGui::SliderFloat(tr("Blend"), &bt, 0, std::max(0.001f, t.mix), "%.2fs")) { smBlendT = bt; smPlayTransition = false; }
        if (smPlayTransition ? ImGui::Button(tr("Stop")) : ImGui::Button(tr("Play Transition"))) {
            smPlayTransition = !smPlayTransition;
            if (smPlayTransition) { smBlendT = -0.4f; showPreview = true; }
        }
        ImGui::SameLine();
        ImGui::Checkbox(tr("Ghosts"), &smGhosts);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Faint from (red) and to (blue) poses"));
        if (smPlaying) ImGui::TextDisabled("%s", tr("Stop the machine to preview the blend."));
        ImGui::Spacing();
        if (ImGui::Button(tr("Delete Transition"))) { m.transitions.erase(m.transitions.begin() + smSelTrans); smSelTrans = -1; changed(); }
    } else if (smSelAny) {
        ImGui::TextWrapped("%s", tr("Any State: its transitions can start from every state."));
    } else {
        ImGui::TextWrapped("%s", tr("Click a state or an arrow to edit it."));
    }
    if (smSelTrans < 0) smLastSelTrans = -1;
    ImGui::EndChild();
    ImGui::End();
}

} // namespace osteon
