// Window > State Machine: a graph of states and transitions, parameters, live play in the Preview panel and the
// transition blend preview.
#include "App.h"
#include "Icons.h"
#include "imgui_internal.h" // GetActiveID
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

bool stateMissingAnimation(const SkeletonData& d, const SmState& s) {
    if (!s.isBlend()) return !s.animation.empty() && d.findAnimation(s.animation) < 0;
    return std::any_of(s.blend.begin(), s.blend.end(), [&](const SmState::Clip& c) { return d.findAnimation(c.animation) < 0; });
}

/** What a state plays, for its card: the animation, or the blended ones. */
std::string statePlays(const SmState& s) {
    if (!s.isBlend()) return s.animation;
    std::string out;
    for (const SmState::Clip& c : s.blend) out += (out.empty() ? "" : " / ") + c.animation;
    return out;
}

bool numberParam(const SmParam& p) { return p.type == SmParamType::Float || p.type == SmParamType::Int; }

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


ImU32 withAlpha(ImU32 c, int a) { return (c & 0x00FFFFFFu) | ((ImU32)std::clamp(a, 0, 255) << 24); }

ImU32 mixColor(ImU32 a, ImU32 b, float t) {
    auto ch = [&](int sh) { return (ImU32)std::lround(((a >> sh) & 0xFF) * (1 - t) + ((b >> sh) & 0xFF) * t) << sh; };
    return ch(0) | ch(8) | ch(16) | (a & 0xFF000000u);
}

/** One colour per animation (by its place in the list), so a state shows which animation it plays at a glance. */
ImU32 stateHue(const SkeletonData& d, const std::string& anim) {
    static const ImU32 palette[] = {IM_COL32(86, 156, 255, 255), IM_COL32(72, 204, 140, 255), IM_COL32(255, 166, 64, 255), IM_COL32(186, 120, 255, 255),
                                    IM_COL32(255, 98, 130, 255), IM_COL32(64, 206, 222, 255), IM_COL32(236, 208, 72, 255), IM_COL32(150, 206, 84, 255)};
    if (anim.empty()) return IM_COL32(130, 134, 146, 255);
    const int i = d.findAnimation(anim);
    return i < 0 ? IM_COL32(230, 70, 60, 255) : palette[i % 8];
}
ImU32 stateHue(const SkeletonData& d, const SmState& s) { return stateHue(d, s.isBlend() ? s.blend[0].animation : s.animation); }
} // namespace

void Editor::stateMachinePreview(float dt) {
    StateMachine& m = doc.stateMachine;
    SkeletonData& d = doc.data;
    if (smSk.needsRebuild(d)) { smSk.build(d); smState = AnimationState(&d); smShowKey.clear(); }
    smState.data = &d;
    smSk.skin = doc.skin;
    if (smPlaying && m.states.empty()) smPlaying = false;
    const float sdt = dt * smSpeed;
    if (smPlaying) { // the running machine
        smRunner.machine = &m;
        smState.timeScale = 1;
        smRunner.update(sdt, smState);
        smSk.setToSetupPose();
        smState.apply(smSk);
        smShowKey.clear();
    } else if (smSelTrans >= 0 && smSelTrans < (int)m.transitions.size()) { // the selected transition's crossfade
        const SmTransition& t = m.transitions[smSelTrans];
        const int fs = blendFromState(m, t), ts = m.findState(t.to);
        const float mix = std::max(0.0f, t.mix);
        if (smPlayTransition) { // the from pose a moment, the crossfade, the to pose a moment, again
            smBlendT += sdt;
            if (smBlendT > mix + 0.4f) smBlendT = -0.4f;
        }
        const float bt = std::clamp(smBlendT, 0.0f, mix);
        const float fsp = fs >= 0 ? m.states[fs].speed : 1;
        poseTransition(d, smSk, m, fs, smFromTime, ts, mix, bt);
        if (smGhosts) {
            if (smGhostFrom.needsRebuild(d)) smGhostFrom.build(d);
            if (smGhostTo.needsRebuild(d)) smGhostTo.build(d);
            smGhostFrom.skin = smGhostTo.skin = doc.skin;
            // The from state alone, then the to state alone (no mix: only the second state shows). Their speed is in t already.
            poseTransition(d, smGhostFrom, m, -1, 0, fs, 0, fsp > 0 ? smFromTime / fsp + bt : 0);
            poseTransition(d, smGhostTo, m, -1, 0, ts, 0, bt);
        }
        smShowKey.clear();
    } else { // the selected state's animation, else the entry state's
        const int si = smSelState >= 0 && smSelState < (int)m.states.size() ? smSelState : m.entryState();
        const SmState state = si >= 0 ? m.states[si] : SmState();
        const float value = paramDefault(m, state.blendParam); // the parameter's starting value is the preview's slider
        std::string key = std::to_string(d.findAnimation(state.animation)) + (state.loop ? "L" : "O");
        for (const SmState::Clip& c : state.blend) key += "|" + std::to_string(d.findAnimation(c.animation)) + "@" + std::to_string(c.at);
        if (key != smShowKey) {
            smShowKey = key;
            smState = AnimationState(&d);
            playState(smState, state, value);
        }
        if (state.isBlend() && !smState.tracks.empty() && smState.tracks[0]) smState.setBlendValue(*smState.tracks[0], value);
        smState.timeScale = si >= 0 ? m.states[si].speed : 1;
        smState.update(sdt);
        smSk.setToSetupPose();
        smState.apply(smSk);
    }
    smSk.update(sdt);
    smSk.updateWorldTransform(Physics::Update);
}

void Editor::stateMachineGhosts(const RenderOptions& opt) {
    const bool blend = !smPlaying && smGhosts && smSelTrans >= 0 && smSelTrans < (int)doc.stateMachine.transitions.size();
    if (!blend || smGhostFrom.bones.empty() || smGhostTo.bones.empty()) return;
    for (Skeleton* g : {&smGhostFrom, &smGhostTo}) {
        g->x = smSk.x;
        g->y = smSk.y;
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

void Editor::previewPanZoom(PreviewCam& cam, ImVec2 p0, ImVec2 size, float baseZoom) {
    const float u = uiScale;
    ImGuiIO& io = ImGui::GetIO();
    if (cam.x != 0 || cam.y != 0 || cam.zoom != 1) { // moved: the zoom, and a button back to the automatic framing (drawn first, so it wins the click)
        const float bs = 22 * u;
        char pct[16];
        std::snprintf(pct, sizeof pct, "%.0f%%", cam.zoom * 100);
        const ImVec2 ts = ImGui::CalcTextSize(pct);
        const ImVec2 b1(p0.x + size.x - 8 * u, p0.y + size.y - 14 * u), b0(b1.x - bs - ts.x - 14 * u, b1.y - bs);
        ImGui::GetWindowDrawList()->AddRectFilled(b0, b1, theme::hex(theme::kAppBg, 215), bs / 2);
        ImGui::GetWindowDrawList()->AddText(ImVec2(b0.x + 9 * u, b0.y + (bs - ts.y) / 2), theme::hex(theme::kText), pct);
        ImGui::SetCursorScreenPos(ImVec2(b1.x - bs, b0.y));
        if (iconOnlyButton("##previewfit", Icon::Fit, false, bs, tr("Show the whole character (or double-click the preview)"))) cam = PreviewCam();
    }
    ImGui::SetCursorScreenPos(p0);
    ImGui::InvisibleButton("##panzoom", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY); // the wheel zooms here instead of scrolling the panel
    const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    float z = baseZoom * cam.zoom;
    if (active) {
        cam.x -= io.MouseDelta.x / z;
        cam.y += io.MouseDelta.y / z;
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }
    if (hovered && io.MouseWheel != 0) { // the point under the cursor stays where it is
        const float mx = io.MousePos.x - p0.x - size.x / 2, my = io.MousePos.y - p0.y - size.y / 2;
        const float nz = std::clamp(cam.zoom * std::pow(1.15f, io.MouseWheel), 0.1f, 10.0f);
        const float z1 = baseZoom * nz;
        cam.x += mx / z - mx / z1;
        cam.y -= my / z - my / z1;
        cam.zoom = nz;
    }
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) cam = PreviewCam();
    if (hovered && !active && cam.x == 0 && cam.y == 0 && cam.zoom == 1) ImGui::SetTooltip("%s", tr("Drag to move, mouse wheel to zoom, double-click to reset"));
}

void Editor::stateMachinePreviewPane(float height) {
    const float u = uiScale;
    StateMachine& m = doc.stateMachine;
    SkeletonData& d = doc.data;
    stateMachinePreview(ImGui::GetIO().DeltaTime);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 size(std::max(40.0f, ImGui::GetContentRegionAvail().x), std::max(40.0f, height));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = 8 * u;
    gfx.ensureTarget(smRT, (int)size.x, (int)size.y);
    float x0, y0, x1, y1;
    Skeleton setup(d);
    setup.updateWorldTransform(Physics::None);
    if (!setup.bounds(x0, y0, x1, y1)) { x0 = y0 = -100; x1 = y1 = 100; }
    const float z = std::min(size.x / std::max(1.0f, x1 - x0), size.y / std::max(1.0f, y1 - y0)) * 0.78f;
    RenderOptions opt = renderOptions();
    opt.slotVisible = nullptr;
    // Settings > Viewport is about the viewport: this picture keeps its own plain look.
    opt.bgA = bgA; opt.bgB = bgB;
    opt.checker = 50;
    opt.smoothing = 1;
    opt.gradient = opt.anisotropic = opt.keepEdges = opt.cullBack = opt.missing = false;
    gfx.begin(smRT, (x0 + x1) / 2 + smCam.x, (y0 + y1) / 2 + smCam.y, z * smCam.zoom, opt);
    stateMachineGhosts(opt);
    gfx.drawSkeleton(smSk, [this](const Attachment& a, int seq) { return doc.imagePathFor(a, seq); }, opt);
    gfx.end();
    dl->AddImageRounded((ImTextureID)smRT.srv, p0, add(p0, size), ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255), r);
    dl->AddRect(p0, add(p0, size), uiCol(theme::kStroke), r, 0, 1 * u);

    // A chip at the top left says what is shown; a thin bar at the bottom shows crossfade progress.
    std::string chip;
    ImU32 dot = theme::hex(theme::kTextSecondary);
    float progress = -1;
    if (smPlaying) {
        chip = smRunner.currentState().empty() ? "-" : smRunner.currentState();
        const int si = m.findState(chip);
        if (si >= 0) dot = stateHue(d, m.states[si]);
        if (smRunner.transitionProgress() >= 0) { chip = smRunner.previousState() + "  >  " + chip; progress = smRunner.transitionProgress(); }
    } else if (smSelTrans >= 0 && smSelTrans < (int)m.transitions.size()) {
        const SmTransition& t = m.transitions[smSelTrans];
        chip = std::string(t.anyState ? tr("Any State") : t.from.c_str()) + "  >  " + t.to;
        dot = IM_COL32(255, 160, 50, 255);
        progress = t.mix > 0 ? std::clamp(smBlendT, 0.0f, t.mix) / t.mix : 1;
    } else {
        const int si = smSelState >= 0 && smSelState < (int)m.states.size() ? smSelState : m.entryState();
        chip = si >= 0 ? m.states[si].name : tr("Setup pose");
        if (si >= 0) dot = stateHue(d, m.states[si]);
    }
    const ImVec2 ts = ImGui::CalcTextSize(chip.c_str());
    const ImVec2 c0(p0.x + 8 * u, p0.y + 8 * u), c1(c0.x + ts.x + 24 * u, c0.y + ts.y + 8 * u);
    dl->AddRectFilled(c0, c1, theme::hex(theme::kAppBg, 215), (c1.y - c0.y) / 2);
    dl->AddCircleFilled(ImVec2(c0.x + 10 * u, (c0.y + c1.y) / 2), 3.5f * u, dot);
    dl->AddText(ImVec2(c0.x + 18 * u, c0.y + 4 * u), theme::hex(theme::kText), chip.c_str());
    if (smPlaying) { // a small "live" tag at the top right
        const char* live = tr("Live");
        const ImVec2 ls = ImGui::CalcTextSize(live);
        const ImVec2 l1(p0.x + size.x - 8 * u, c0.y + ls.y + 8 * u), l0(l1.x - ls.x - 22 * u, c0.y);
        dl->AddRectFilled(l0, l1, IM_COL32(30, 110, 60, 220), (l1.y - l0.y) / 2);
        dl->AddCircleFilled(ImVec2(l0.x + 9 * u, (l0.y + l1.y) / 2), 3 * u, IM_COL32(120, 255, 150, 255));
        dl->AddText(ImVec2(l0.x + 16 * u, l0.y + 4 * u), IM_COL32(235, 255, 240, 255), live);
    }
    if (progress >= 0) {
        const float bx0 = p0.x + 10 * u, bx1 = p0.x + size.x - 10 * u, by = p0.y + size.y - 8 * u;
        dl->AddRectFilled(ImVec2(bx0, by - 1.5f * u), ImVec2(bx1, by + 1.5f * u), IM_COL32(255, 255, 255, 40), 2 * u);
        dl->AddRectFilled(ImVec2(bx0, by - 1.5f * u), ImVec2(bx0 + (bx1 - bx0) * std::clamp(progress, 0.0f, 1.0f), by + 1.5f * u), dot, 2 * u);
    }
    previewPanZoom(smCam, p0, size, z);
}

// This window keeps spacing of its own: its layout is tuned to it.
struct SmSpacing {
    SmSpacing() {
        const auto px = [](float x, float y) { return ImVec2(std::floor(x * gUiScale), std::floor(y * gUiScale)); };
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, px(7, 5));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, px(4, 4));
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, px(4, 2));
    }
    ~SmSpacing() { ImGui::PopStyleVar(3); }
    SmSpacing(const SmSpacing&) = delete;
    SmSpacing& operator=(const SmSpacing&) = delete;
};

void Editor::stateMachineWindow() {
    const SmSpacing spacing;
    const LeftButtons left;
    const float u = uiScale;
    // One undo step per gesture: a drag, a slider or a name being typed is one change until its control is let go.
    auto finishEdit = [&] {
        if (!smEditOpen || (smEditItem != 0 && ImGui::GetActiveID() == smEditItem)) return;
        smEditOpen = false;
        doc.commitEdit();
    };
    finishEdit();
    ImGui::SetNextWindowSize(ImVec2(960 * u, 580 * u), ImGuiCond_FirstUseEver);
    minPanelSize(uiScale);
    if (!ImGui::Begin(trWindow("State Machine"), &showStateMachine, ImGuiWindowFlags_NoCollapse)) { smGraphFocused = false; ImGui::End(); return; }
    if (ImGui::IsWindowAppearing() && !doc.stateMachine.states.empty()) smFitPending = true; // open on every state
    StateMachine& m = doc.stateMachine;
    SkeletonData& d = doc.data;
    if (smSelState >= (int)m.states.size()) smSelState = -1;
    if (smSelTrans >= (int)m.transitions.size()) smSelTrans = -1;
    const StateMachine before = m;
    auto changed = [&] {
        if (smEditOpen && smEditItem != ImGui::GetActiveID()) { // another control took over in this very frame: its own step
            StateMachine other = before;
            std::swap(m, other); // swapping keeps references into the machine valid
            doc.commitEdit();
            std::swap(m, other);
        }
        doc.beginMachineEdit("State machine", before);
        doc.dirty = true;
        smEditOpen = true;
        smEditItem = ImGui::GetActiveID();
    };
    smZoom = std::clamp(smZoom, 0.4f, 2.0f);

    // ---- toolbar ----
    const ImVec2 btn(88 * u, 24 * u);
    if (iconButton("##smplay", smPlaying ? Icon::Pause : Icon::Play, smPlaying ? tr("Stop") : tr("Play"), smPlaying, btn, tr("Runs the machine in the Preview panel"))) {
        smPlaying = !smPlaying;
        if (smPlaying) {
            smRunner = StateMachineRunner(&m);
            smRunner.reset();
            smState = AnimationState(&d);
            smPlayTransition = false;
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!smPlaying);
    if (iconButton("##smrestart", Icon::FirstKey, tr("Restart"), false, btn)) { smRunner.reset(); smState = AnimationState(&d); }
    ImGui::EndDisabled();
    ImGui::SameLine();
    const float rightW = 150 * u;
    const float statusEnd = ImGui::GetContentRegionMax().x - rightW;
    ImGui::AlignTextToFramePadding();
    if (smPlaying) ImGui::TextColored(uiNote(ImVec4(0.45f, 0.9f, 0.55f, 1)), "%s %s", tr("State:"), smRunner.currentState().empty() ? "-" : smRunner.currentState().c_str());
    else if (smLinking) ImGui::TextColored(uiNote(ImVec4(1, 0.75f, 0.3f, 1)), "%s", tr("Drop on the state the transition goes to (Esc cancels)."));
    else ImGui::TextDisabled("%s", tr("Right-click to add states. Drag from a state's dot to another state to connect them."));
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), statusEnd));
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%3.0f%%", smZoom * 100);
    ImGui::SameLine();
    const bool fitClicked = iconButton("##smfit", Icon::Fit, tr("Fit"), false, ImVec2(70 * u, 24 * u), tr("Show every state (or double-click the background)"));

    // ---- layout: the side panel goes under the graph when the window is narrow ----
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const bool stacked = avail.x < 640 * u;
    const float sideW = stacked ? avail.x : std::clamp(avail.x * 0.34f, 260 * u, 390 * u);
    const ImVec2 graphSize = stacked ? ImVec2(avail.x, std::max(180 * u, avail.y * 0.55f)) : ImVec2(avail.x - sideW - ImGui::GetStyle().ItemSpacing.x, avail.y);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##smgraph", graphSize, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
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
        const ImVec2 mp = io.MousePos;

        // Fit: frame every state.
        auto fit = [&] {
            float x0 = m.anyX, y0 = m.anyY, x1 = m.anyX, y1 = m.anyY;
            for (const SmState& s : m.states) { x0 = std::min(x0, s.x); y0 = std::min(y0, s.y); x1 = std::max(x1, s.x); y1 = std::max(y1, s.y); }
            const float w = (x1 - x0) + 220, h = (y1 - y0) + 120;
            smZoom = std::clamp(std::min(size.x / (w * u), size.y / (h * u)), 0.4f, 1.4f);
            smPanX = -(x0 + x1) / 2 * u * smZoom;
            smPanY = -(y0 + y1) / 2 * u * smZoom;
        };
        if (fitClicked || smFitPending || (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && smHoverNode == -2)) { fit(); smFitPending = false; }
        // Zoom with the wheel, around the mouse.
        if (hovered && io.MouseWheel != 0) {
            const float s0 = u * smZoom;
            const ImVec2 o0(p0.x + size.x / 2 + smPanX, p0.y + size.y / 2 + smPanY);
            const ImVec2 world((mp.x - o0.x) / s0, (mp.y - o0.y) / s0);
            smZoom = std::clamp(smZoom * std::pow(1.12f, io.MouseWheel), 0.4f, 2.0f);
            const float s1 = u * smZoom;
            smPanX = mp.x - world.x * s1 - p0.x - size.x / 2;
            smPanY = mp.y - world.y * s1 - p0.y - size.y / 2;
        }
        const float s = u * smZoom;
        const ImVec2 origin(p0.x + size.x / 2 + smPanX, p0.y + size.y / 2 + smPanY);

        dl->PushClipRect(p0, add(p0, size), true);
        // Dot grid.
        dl->AddRectFilled(p0, add(p0, size), theme::hex(theme::kAppBg));
        {
            float g = 24 * s;
            while (g < 12 * u) g *= 2;
            const float ox = std::fmod(origin.x - p0.x, g), oy = std::fmod(origin.y - p0.y, g);
            const int major = (int)std::lround(4);
            const int ix0 = (int)std::floor((p0.x - origin.x) / g), iy0 = (int)std::floor((p0.y - origin.y) / g);
            for (float y = p0.y + (oy < 0 ? oy + g : oy), j = 0; y < p0.y + size.y; y += g, j++)
                for (float x = p0.x + (ox < 0 ? ox + g : ox), i = 0; x < p0.x + size.x; x += g, i++) {
                    const bool big = ((ix0 + (int)i + 1) % major == 0) && ((iy0 + (int)j + 1) % major == 0);
                    const float r = big ? 1.4f * u : 1.0f * u;
                    dl->AddRectFilled(ImVec2(x - r, y - r), ImVec2(x + r, y + r), big ? theme::hex(theme::kTick) : theme::hex(theme::kStroke));
                }
        }

        const ImVec2 half(78 * s, 24 * s), anyHalf(58 * s, 16 * s);
        auto halfOf = [&](int i) { return i < 0 ? anyHalf : half; };
        auto nodePos = [&](int i) { return i < 0 ? ImVec2(origin.x + m.anyX * s, origin.y + m.anyY * s) : ImVec2(origin.x + m.states[i].x * s, origin.y + m.states[i].y * s); };
        auto inside = [&](ImVec2 p, int i) { const ImVec2 c = nodePos(i), h = halfOf(i); return std::fabs(p.x - c.x) <= h.x && std::fabs(p.y - c.y) <= h.y; };
        auto portPos = [&](int i) { const ImVec2 c = nodePos(i); return ImVec2(c.x + halfOf(i).x, c.y); };
        auto hitNode = [&](ImVec2 p) { // -1 Any State, -2 nothing
            for (int i = (int)m.states.size() - 1; i >= 0; i--) if (inside(p, i)) return i;
            return inside(p, -1) ? -1 : -2;
        };
        auto hitPort = [&](ImVec2 p) {
            for (int i = (int)m.states.size() - 1; i >= -1; i--) {
                const ImVec2 q = portPos(i);
                if (std::hypot(p.x - q.x, p.y - q.y) <= 8 * s) return i;
            }
            return -2;
        };
        auto edgePoint = [&](int i, ImVec2 dir) { // where a ray from the box centre leaves the box
            const ImVec2 c = nodePos(i), h = halfOf(i);
            const float e = std::min(dir.x != 0 ? h.x / std::fabs(dir.x) : 1e9f, dir.y != 0 ? h.y / std::fabs(dir.y) : 1e9f);
            return add(c, mul(dir, e));
        };
        // A transition's curve: box edge to box edge, bowed to one side when the pair goes both ways.
        struct Curve { ImVec2 a, c1, c2, b; bool self = false; };
        auto curveOf = [&](const SmTransition& t, Curve& cv) {
            const int fi = t.anyState ? -1 : m.findState(t.from), ti = m.findState(t.to);
            if (ti < 0 || (!t.anyState && fi < 0)) return false;
            if (!t.anyState && fi == ti) {
                const ImVec2 c = nodePos(fi);
                cv.self = true;
                cv.a = ImVec2(c.x + half.x * 0.35f, c.y - half.y);
                cv.b = ImVec2(c.x + half.x * 0.75f, c.y - half.y);
                cv.c1 = ImVec2(cv.a.x - 6 * s, cv.a.y - 46 * s);
                cv.c2 = ImVec2(cv.b.x + 26 * s, cv.b.y - 40 * s);
                return true;
            }
            const ImVec2 pa = nodePos(fi), pb = nodePos(ti);
            ImVec2 dir = sub(pb, pa);
            const float len = std::hypot(dir.x, dir.y);
            if (len < 1) return false;
            dir = mul(dir, 1 / len);
            bool both = false;
            for (const SmTransition& o : m.transitions)
                if (!o.anyState && !t.anyState && o.from == t.to && o.to == t.from) both = true;
            const ImVec2 n(-dir.y, dir.x);
            const float bend = both ? 26 * s : 0;
            cv.a = add(edgePoint(fi, dir), mul(n, both ? 7 * s : 0));
            cv.b = add(edgePoint(ti, mul(dir, -1)), mul(n, both ? 7 * s : 0));
            const ImVec2 ab = sub(cv.b, cv.a);
            cv.c1 = add(add(cv.a, mul(ab, 1.0f / 3)), mul(n, bend));
            cv.c2 = add(add(cv.a, mul(ab, 2.0f / 3)), mul(n, bend));
            return true;
        };
        auto bez = [](const Curve& c, float t) {
            const float k = 1 - t;
            return ImVec2(k * k * k * c.a.x + 3 * k * k * t * c.c1.x + 3 * k * t * t * c.c2.x + t * t * t * c.b.x,
                          k * k * k * c.a.y + 3 * k * k * t * c.c1.y + 3 * k * t * t * c.c2.y + t * t * t * c.b.y);
        };
        auto curveDistance = [&](const Curve& c, ImVec2 p) {
            float best = 1e9f;
            ImVec2 prev = c.a;
            for (int k = 1; k <= 20; k++) { const ImVec2 q = bez(c, k / 20.0f); best = std::min(best, segmentDistance(p, prev, q)); prev = q; }
            return best;
        };
        auto arrowHead = [&](ImVec2 tip, ImVec2 from, ImU32 col, float sz) {
            ImVec2 dir = sub(tip, from);
            const float len = std::max(0.001f, std::hypot(dir.x, dir.y));
            dir = mul(dir, 1 / len);
            const ImVec2 n(-dir.y, dir.x), back = sub(tip, mul(dir, sz * 1.6f));
            dl->AddTriangleFilled(tip, add(back, mul(n, sz)), sub(back, mul(n, sz)), col);
        };
        auto summary = [&](const SmTransition& t) {
            std::string out;
            for (const SmCondition& c : t.conditions) {
                if (!out.empty()) out += ", ";
                out += c.param;
                switch (c.op) {
                case SmOp::IsFalse: out = out.insert(out.size() - c.param.size(), "!"); break;
                case SmOp::Greater: case SmOp::Less: case SmOp::Equal: case SmOp::NotEqual: {
                    char b[32];
                    std::snprintf(b, sizeof b, " %s %g", opLabel(c.op), c.value);
                    out += b;
                    break;
                }
                default: break;
                }
            }
            if (t.hasExitTime) { char b[32]; std::snprintf(b, sizeof b, "%sexit %.2f", out.empty() ? "" : ", ", t.exitTime); out += b; }
            return out;
        };

        // Hover.
        smHoverNode = hovered ? hitNode(mp) : -2;
        const int hoverPort = hovered && !smLinking ? hitPort(mp) : -2;

        // Transitions.
        const int activeT = smPlaying ? smRunner.activeTransition() : -1;
        int hoverTrans = -1;
        if (hovered && smHoverNode == -2 && hoverPort == -2)
            for (int i = 0; i < (int)m.transitions.size() && hoverTrans < 0; i++) {
                Curve cv;
                if (curveOf(m.transitions[i], cv) && curveDistance(cv, mp) < 7 * s) hoverTrans = i;
            }
        for (int i = 0; i < (int)m.transitions.size(); i++) {
            const SmTransition& t = m.transitions[i];
            Curve cv;
            if (!curveOf(t, cv)) continue;
            const bool sel = i == smSelTrans, active = i == activeT, hot = i == hoverTrans;
            const ImU32 col = active ? IM_COL32(90, 230, 120, 255) : sel ? IM_COL32(255, 160, 50, 255) : hot ? IM_COL32(210, 212, 220, 255)
                                    : t.anyState ? IM_COL32(90, 170, 200, 200) : IM_COL32(140, 143, 152, 230);
            const float w = (active || sel ? 2.6f : hot ? 2.0f : 1.6f) * s;
            dl->AddBezierCubic(cv.a, cv.c1, cv.c2, cv.b, col, w);
            arrowHead(cv.b, bez(cv, 0.88f), col, 5.5f * s);
            if (active) {
                const float pr = std::clamp(smRunner.transitionProgress(), 0.0f, 1.0f);
                dl->AddCircleFilled(bez(cv, pr), 4.5f * s, col);
            }
            const std::string label = summary(t);
            if (!label.empty() && smZoom > 0.65f && !cv.self) {
                const ImVec2 mid = bez(cv, 0.5f), ts = ImGui::CalcTextSize(label.c_str());
                const ImVec2 lo(mid.x - ts.x / 2 - 6 * u, mid.y - ts.y / 2 - 2 * u), hi(mid.x + ts.x / 2 + 6 * u, mid.y + ts.y / 2 + 2 * u);
                dl->AddRectFilled(lo, hi, theme::hex(theme::kField, 235), 8 * u);
                dl->AddRect(lo, hi, col, 8 * u, 0, 1 * u);
                dl->AddText(ImVec2(mid.x - ts.x / 2, mid.y - ts.y / 2), theme::hex(theme::kText), label.c_str());
            }
        }

        // State cards.
        const float t = (float)ImGui::GetTime();
        auto drawNode = [&](int i) {
            const ImVec2 c = nodePos(i), h = halfOf(i), lo = sub(c, h), hi = add(c, h);
            const bool any = i < 0;
            const bool current = !any && smPlaying && m.states[i].name == smRunner.currentState();
            const bool sel = any ? smSelAny : i == smSelState;
            const bool missing = !any && stateMissingAnimation(d, m.states[i]);
            const bool entry = !any && i == m.entryState();
            const bool linkTarget = smLinking && !any && smHoverNode == i;
            const ImU32 hue = any ? IM_COL32(70, 180, 210, 255) : missing ? IM_COL32(230, 70, 60, 255) : stateHue(d, m.states[i]);
            const float r = 8 * s;
            // Glow for the playing state and the selection.
            if (current) {
                const float pulse = 0.5f + 0.5f * std::sin(t * 5);
                dl->AddRect(sub(lo, ImVec2(4 * s, 4 * s)), add(hi, ImVec2(4 * s, 4 * s)), IM_COL32(90, 230, 120, (int)(120 + 100 * pulse)), r + 4 * s, 0, 3 * s);
            }
            if (sel || linkTarget) dl->AddRect(sub(lo, ImVec2(3 * s, 3 * s)), add(hi, ImVec2(3 * s, 3 * s)), withAlpha(hue, 110), r + 3 * s, 0, 3 * s);
            dl->AddRectFilled(add(lo, ImVec2(0, 3 * s)), add(hi, ImVec2(0, 3 * s)), IM_COL32(0, 0, 0, 90), r); // shadow
            dl->AddRectFilled(lo, hi, mixColor(theme::hex(theme::kRaised), hue, any ? 0.30f : 0.16f), r);
            if (!any) dl->AddRectFilled(lo, ImVec2(lo.x + 5 * s, hi.y), hue, r, ImDrawFlags_RoundCornersLeft); // colour strip
            dl->AddRect(lo, hi, sel ? IM_COL32(255, 255, 255, 230) : withAlpha(hue, missing ? 255 : 150), r, 0, (sel ? 2.0f : 1.2f) * s);
            // Text: the name, and the animation under it.
            dl->PushClipRect(lo, hi, true);
            const char* name = any ? tr("Any State") : m.states[i].name.c_str();
            const ImVec2 ns = ImGui::CalcTextSize(name);
            if (any) {
                dl->AddText(ImVec2(c.x - ns.x / 2, c.y - ns.y / 2), IM_COL32(225, 240, 248, 255), name);
            } else {
                const std::string an = statePlays(m.states[i]);
                const char* sub2 = missing ? tr("animation missing") : an.empty() ? tr("(no animation)") : an.c_str();
                const ImVec2 as = ImGui::CalcTextSize(sub2);
                const float x = lo.x + 14 * s;
                if (smZoom >= 0.7f) {
                    dl->AddText(ImVec2(x, c.y - ns.y - 1 * s), theme::hex(theme::kText), name);
                    dl->AddText(ImVec2(x, c.y + 1 * s), missing ? IM_COL32(255, 120, 110, 255) : withAlpha(mixColor(hue, IM_COL32(255, 255, 255, 255), 0.35f), 230), sub2);
                    (void)as;
                } else {
                    dl->AddText(ImVec2(x, c.y - ns.y / 2), theme::hex(theme::kText), name);
                }
            }
            dl->PopClipRect();
            if (entry) { // a small "Entry" tag above the card
                const char* tag = tr("Entry");
                const ImVec2 ts = ImGui::CalcTextSize(tag);
                const ImVec2 tl(lo.x + 6 * s, lo.y - ts.y - 6 * u), br(tl.x + ts.x + 12 * u, lo.y - 2 * u);
                dl->AddRectFilled(tl, br, IM_COL32(60, 170, 90, 255), 6 * u);
                dl->AddText(ImVec2(tl.x + 6 * u, tl.y + 1 * u), IM_COL32(255, 255, 255, 255), tag);
            }
            // The connection dot: drag from it to another state.
            const bool showPort = smHoverNode == i || hoverPort == i || (smLinking && smLinkFrom == i);
            const ImVec2 pp = portPos(i);
            if (showPort) {
                dl->AddCircleFilled(pp, (hoverPort == i ? 7.0f : 5.5f) * s, hue);
                dl->AddCircle(pp, (hoverPort == i ? 7.0f : 5.5f) * s, IM_COL32(255, 255, 255, 200), 0, 1.5f * s);
            }
        };
        drawNode(-1);
        for (int i = 0; i < (int)m.states.size(); i++) drawNode(i);

        // A transition being drawn follows the mouse.
        if (smLinking) {
            if (smLinkFrom >= -1 && smLinkFrom < (int)m.states.size()) {
                const ImVec2 a = portPos(smLinkFrom);
                const int target = smHoverNode >= 0 ? smHoverNode : -2;
                const ImVec2 b = target >= 0 ? edgePoint(target, [&] { ImVec2 v = sub(a, nodePos(target)); const float l = std::max(1.0f, std::hypot(v.x, v.y)); return mul(v, 1 / l); }()) : mp;
                const float dx = std::max(30 * s, std::fabs(b.x - a.x) * 0.4f);
                const ImU32 col = IM_COL32(255, 190, 80, 255);
                dl->AddBezierCubic(a, ImVec2(a.x + dx, a.y), ImVec2(b.x - (b.x > a.x ? dx : -dx) * 0.3f, b.y), b, col, 2.2f * s);
                arrowHead(b, ImVec2(b.x - (b.x > a.x ? dx : -dx) * 0.3f, b.y), col, 5.5f * s);
            } else {
                smLinking = false;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) smLinking = false;
        }
        dl->PopClipRect();

        // ---- mouse ----
        auto makeTransition = [&](int from, int to) {
            SmTransition tr2;
            tr2.anyState = from < 0;
            if (!tr2.anyState) tr2.from = m.states[from].name;
            tr2.to = m.states[to].name;
            for (int k = 0; k < (int)m.transitions.size(); k++) { // one arrow per pair: select the existing one
                const SmTransition& o = m.transitions[k];
                if (o.anyState == tr2.anyState && o.from == tr2.from && o.to == tr2.to) { smSelTrans = k; smSelState = -1; smSelAny = false; return; }
            }
            m.transitions.push_back(tr2);
            smSelTrans = (int)m.transitions.size() - 1;
            smSelState = -1; smSelAny = false;
            changed();
        };
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            smDragNode = -2;
            smPanning = false;
            if (smLinking && !smLinkDrag) { // started from the menu: this click picks the target
                if (smHoverNode >= 0) makeTransition(smLinkFrom, smHoverNode);
                smLinking = false;
            } else if (hoverPort != -2) { // drag a new arrow out of the dot
                smLinking = true;
                smLinkDrag = true;
                smLinkFrom = hoverPort;
            } else if (smHoverNode != -2) {
                smSelAny = smHoverNode == -1;
                smSelState = smHoverNode >= 0 ? smHoverNode : -1;
                smSelTrans = -1;
                smDragNode = smHoverNode;
            } else {
                smSelTrans = hoverTrans;
                smSelState = -1; smSelAny = false;
                smPanning = hoverTrans < 0;
            }
        }
        if (smLinking && smLinkDrag && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
            const int target = hitNode(mp);
            if (target >= 0) makeTransition(smLinkFrom, target);
            smLinking = false;
            smLinkDrag = false;
        }
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsItemActive() && !smLinking && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) {
            if (smDragNode == -1) { m.anyX += io.MouseDelta.x / s; m.anyY += io.MouseDelta.y / s; changed(); }
            else if (smDragNode >= 0 && smDragNode < (int)m.states.size()) { m.states[smDragNode].x += io.MouseDelta.x / s; m.states[smDragNode].y += io.MouseDelta.y / s; changed(); }
            else if (smPanning) { smPanX += io.MouseDelta.x; smPanY += io.MouseDelta.y; }
        }
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) { smPanX += io.MouseDelta.x; smPanY += io.MouseDelta.y; }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) { smDragNode = -2; smPanning = false; }
        if (hovered && smHoverNode != -2 && !smLinking) ImGui::SetMouseCursor(hoverPort != -2 ? ImGuiMouseCursor_Hand : ImGuiMouseCursor_ResizeAll);
        else if (hovered && hoverPort != -2) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            smCtxNode = smHoverNode;
            smCtxTrans = smHoverNode == -2 ? hoverTrans : -1;
            smCtxX = (mp.x - origin.x) / s;
            smCtxY = (mp.y - origin.y) / s;
            smLinking = false;
            ImGui::OpenPopup("##smctx");
        }
        if (ImGui::BeginPopup("##smctx")) {
            if (smCtxNode >= -1 && smCtxNode < (int)m.states.size()) {
                if (ImGui::MenuItem(tr("Add Transition"))) { smLinking = true; smLinkDrag = false; smLinkFrom = smCtxNode; }
                if (smCtxNode >= 0) {
                    if (ImGui::MenuItem(tr("Set as Entry"))) { m.entry = m.states[smCtxNode].name; changed(); }
                    if (ImGui::MenuItem(tr("Delete State"))) { m.removeState(smCtxNode); smSelState = smSelTrans = -1; changed(); }
                }
            } else if (smCtxTrans >= 0 && smCtxTrans < (int)m.transitions.size()) {
                if (ImGui::MenuItem(tr("Delete Transition"))) { m.transitions.erase(m.transitions.begin() + smCtxTrans); smSelTrans = -1; changed(); }
            } else {
                auto addState = [&](const std::string& name, const std::string& anim) {
                    SmState st;
                    st.name = m.uniqueStateName(name);
                    st.animation = anim;
                    st.x = smCtxX; st.y = smCtxY;
                    m.states.push_back(st);
                    if (m.entry.empty()) m.entry = st.name;
                    smSelState = (int)m.states.size() - 1;
                    smSelTrans = -1; smSelAny = false;
                    changed();
                };
                if (!d.animations.empty()) {
                    ImGui::TextDisabled("%s", tr("Add a state that plays:"));
                    for (const Animation& a : d.animations) {
                        const ImVec2 cp = ImGui::GetCursorScreenPos();
                        const float lh = ImGui::GetTextLineHeight();
                        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(cp.x, cp.y + lh * 0.2f), ImVec2(cp.x + 4 * u, cp.y + lh * 0.95f), stateHue(d, a.name), 2 * u);
                        ImGui::SetCursorScreenPos(ImVec2(cp.x + 10 * u, cp.y));
                        if (ImGui::MenuItem(a.name.c_str())) addState(a.name, a.name);
                    }
                    ImGui::Separator();
                }
                if (ImGui::MenuItem(tr("Add Empty State"))) addState("State", "");
                if (ImGui::MenuItem(tr("Fit"))) fit();
            }
            ImGui::EndPopup();
        }
        if (smGraphFocused && !io.WantTextInput && (ImGui::IsKeyPressed(ImGuiKey_Delete) || ImGui::IsKeyPressed(ImGuiKey_Backspace))) {
            if (smSelState >= 0) { m.removeState(smSelState); smSelState = -1; changed(); }
            else if (smSelTrans >= 0) { m.transitions.erase(m.transitions.begin() + smSelTrans); smSelTrans = -1; changed(); }
        }
        if (m.states.empty()) { // an empty graph explains itself
            const char* hint = tr("Right-click here to add your first state");
            const ImVec2 hs = ImGui::CalcTextSize(hint);
            dl->AddText(ImVec2(p0.x + (size.x - hs.x) / 2, p0.y + size.y * 0.62f), theme::hex(theme::kTextSecondary), hint);
        }
    }
    ImGui::EndChild();
    if (!stacked) ImGui::SameLine();

    // ---- side panel: the live preview on top, then the settings ----
    ImGui::BeginChild("##smside", ImVec2(stacked ? 0 : sideW, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    {
        const float sideAvailY = ImGui::GetContentRegionAvail().y;
        const float sideAvailX = ImGui::GetContentRegionAvail().x;
        stateMachinePreviewPane(std::clamp(sideAvailX * 0.8f, 140 * u, std::max(140 * u, sideAvailY * 0.45f)));
        // Playback speed, under the preview.
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", tr("Speed"));
        ImGui::SameLine(64 * u);
        ImGui::SetNextItemWidth(-1);
        sliderFloat("##smspeed", &smSpeed, 0.1f, 2, "%.2fx");
    }
    ImGui::Spacing();
    ImGui::BeginChild("##smprops", ImVec2(0, 0), ImGuiChildFlags_None);
    const float labelW = 92 * u;
    const float fh = ImGui::GetFrameHeight();
    auto rowLabel = [&](const char* label) { // a label at the left, the control fills the rest of the row
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", label);
        ImGui::SameLine(labelW);
        ImGui::SetNextItemWidth(-1);
    };
    auto header = [&](const char* title, bool withAdd, const char* addTip) { // a section title with an optional + at the right
        ImGui::Spacing();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(title);
        bool add = false;
        if (withAdd) {
            ImGui::SameLine(ImGui::GetContentRegionMax().x - fh);
            ImGui::PushID(title);
            add = iconOnlyButton("##add", Icon::New, false, fh, addTip);
            ImGui::PopID();
        }
        const ImVec2 a = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddLine(a, ImVec2(a.x + ImGui::GetContentRegionAvail().x, a.y), ImGui::GetColorU32(ImGuiCol_Separator), 1);
        ImGui::Dummy(ImVec2(0, 4 * u));
        return add;
    };
    auto trash = [&](const char* id, const char* tip) { // a small grey bin that turns red on hover
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const bool hot = ImGui::IsMouseHoveringRect(at, ImVec2(at.x + fh, at.y + fh));
        return iconOnlyButton(id, Icon::Trash, false, fh, tip, hot ? uiCol(theme::kDanger) : uiDimTextColor());
    };

    // Parameters.
    if (header(tr("Parameters"), true, tr("Add Parameter"))) ImGui::OpenPopup("##smaddparam");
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
    if (m.params.empty()) ImGui::TextDisabled("%s", tr("Add a parameter with + to drive transitions."));
    else ImGui::TextDisabled("%s", smPlaying ? tr("Live values") : tr("Starting values"));
    int removeAt = -1;
    for (int i = 0; i < (int)m.params.size(); i++) {
        SmParam& p = m.params[i];
        ImGui::PushID(i);
        const float rowW = ImGui::GetContentRegionAvail().x;
        const float sp = ImGui::GetStyle().ItemSpacing.x;
        const float nameW = std::max(60 * u, rowW * 0.38f);
        const float valueW = std::max(40 * u, rowW - nameW - fh - 2 * sp);
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s", p.name.c_str());
        ImGui::SetNextItemWidth(nameW);
        if (ImGui::InputText("##name", buf, sizeof buf)) {
            const std::string n = buf;
            if (!n.empty() && m.findParam(n) < 0) { m.renameParam(p.name, n); changed(); }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", typeLabel(p.type));
        { // a thin mark in the type's colour at the left of the name
            const ImVec2 a = ImGui::GetItemRectMin(), z = ImGui::GetItemRectMax();
            const ImU32 tc = p.type == SmParamType::Bool ? IM_COL32(72, 204, 140, 255) : p.type == SmParamType::Trigger ? IM_COL32(255, 166, 64, 255)
                           : p.type == SmParamType::Float ? IM_COL32(86, 156, 255, 255) : IM_COL32(186, 120, 255, 255);
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(a.x, a.y + 3 * u), ImVec2(a.x + 3 * u, z.y - 3 * u), tc, 1.5f * u);
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(valueW);
        const std::string name = p.name;
        switch (p.type) {
        case SmParamType::Bool: {
            bool v = (smPlaying ? smRunner.value(name) : p.def) != 0;
            if (ImGui::Checkbox("##v", &v)) { if (smPlaying) smRunner.setBool(name, v); else { p.def = v ? 1.0f : 0.0f; changed(); } }
            ImGui::SameLine(ImGui::GetCursorStartPos().x + nameW + valueW + 2 * sp);
            break;
        }
        case SmParamType::Trigger: {
            ImGui::BeginDisabled(!smPlaying);
            const bool pending = smPlaying && smRunner.triggerPending(name);
            if (pending) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.5f, 0.1f, 1));
            if (ImGui::Button(tr("Fire"), ImVec2(valueW, 0))) smRunner.fireTrigger(name);
            if (pending) ImGui::PopStyleColor();
            ImGui::EndDisabled();
            if (!smPlaying && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr("Press Play to fire triggers"));
            ImGui::SameLine();
            break;
        }
        case SmParamType::Float: {
            float v = smPlaying ? smRunner.value(name) : p.def;
            float hi = std::max(1.0f, std::ceil(std::fabs(v))), lo = std::min(0.0f, -std::ceil(std::max(0.0f, -v)));
            for (const SmState& s : m.states) // a blend along this parameter: the slider covers all of it
                if (s.blendParam == name)
                    for (const SmState::Clip& c : s.blend) { hi = std::max(hi, c.at); lo = std::min(lo, c.at); }
            if (sliderFloat("##v", &v, lo, hi, "%.2f") && std::isfinite(v)) { if (smPlaying) smRunner.setFloat(name, v); else { p.def = v; changed(); } }
            ImGui::SameLine();
            break;
        }
        case SmParamType::Int: {
            int v = (int)std::lround(smPlaying ? smRunner.value(name) : p.def);
            if (ImGui::DragInt("##v", &v, 0.1f)) { if (smPlaying) smRunner.setInt(name, v); else { p.def = (float)v; changed(); } }
            ImGui::SameLine();
            break;
        }
        }
        if (trash("##del", tr("Remove the parameter and its conditions"))) removeAt = i;
        ImGui::PopID();
    }
    if (removeAt >= 0) { m.removeParam(removeAt); changed(); }

    if (smSelState >= 0) {
        SmState& s = m.states[smSelState];
        header(tr("State"), false, nullptr);
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s", s.name.c_str());
        rowLabel(tr("Name"));
        if (ImGui::InputText("##sname", buf, sizeof buf)) {
            const std::string n = buf;
            if (!n.empty() && m.findState(n) < 0) { m.renameState(s.name, n); changed(); }
        }
        const bool missing = stateMissingAnimation(d, s);
        auto animCombo = [&](const char* id, std::string& anim, bool allowNone) { // red while the animation is missing
            const bool gone = !anim.empty() && d.findAnimation(anim) < 0;
            if (gone) ImGui::PushStyleColor(ImGuiCol_Text, uiNote(ImVec4(1, 0.45f, 0.4f, 1)));
            const bool open = ImGui::BeginCombo(id, anim.empty() ? tr("(no animation)") : anim.c_str());
            if (gone) ImGui::PopStyleColor();
            if (!open) return;
            if (allowNone && ImGui::Selectable(tr("(no animation)"), anim.empty())) { anim.clear(); changed(); }
            for (const Animation& a : d.animations)
                if (ImGui::Selectable(a.name.c_str(), a.name == anim)) { anim = a.name; changed(); }
            ImGui::EndCombo();
        };
        rowLabel(tr("Plays"));
        if (ImGui::BeginCombo("##splays", s.isBlend() ? tr("A blend") : tr("One animation"))) {
            if (ImGui::Selectable(tr("One animation"), !s.isBlend()) && s.isBlend()) {
                s.animation = s.blend[0].animation;
                s.blend.clear();
                s.blendParam.clear();
                changed();
            }
            ImGui::BeginDisabled(d.animations.empty());
            if (ImGui::Selectable(tr("A blend"), s.isBlend()) && !s.isBlend()) {
                // This animation at 0 and the next one at 1, along the first number parameter (made when there is none).
                const int first = std::max(0, d.findAnimation(s.animation));
                s.blend = {{d.animations[first].name, 0}, {d.animations[(first + 1) % d.animations.size()].name, 1}};
                const auto p = std::find_if(m.params.begin(), m.params.end(), numberParam);
                if (p != m.params.end()) s.blendParam = p->name;
                else {
                    s.blendParam = m.uniqueParamName("speed");
                    m.params.push_back({s.blendParam, SmParamType::Float, 0});
                }
                s.animation.clear();
                changed();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Mixes animations along a number parameter: idle at 0, walk at 1, run at 2"));
            ImGui::EndDisabled();
            ImGui::EndCombo();
        }
        if (s.isBlend()) {
            rowLabel(tr("Parameter"));
            if (ImGui::BeginCombo("##sparam", s.blendParam.empty() ? tr("(choose)") : s.blendParam.c_str())) {
                for (const SmParam& p : m.params)
                    if (numberParam(p) && ImGui::Selectable(p.name.c_str(), p.name == s.blendParam)) { s.blendParam = p.name; changed(); }
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Move this parameter's slider above to see the blend"));
            int removeClip = -1;
            const float sp = ImGui::GetStyle().ItemSpacing.x, atW = 60 * u;
            for (int i = 0; i < (int)s.blend.size(); i++) {
                SmState::Clip& c = s.blend[i];
                ImGui::PushID(i);
                ImGui::SetNextItemWidth(std::max(60 * u, ImGui::GetContentRegionAvail().x - atW - fh - 2 * sp));
                animCombo("##clip", c.animation, false);
                ImGui::SameLine();
                ImGui::SetNextItemWidth(atW);
                if (ImGui::DragFloat("##at", &c.at, 0.01f, 0, 0, "%.2f")) {
                    if (!std::isfinite(c.at)) c.at = 0;
                    changed();
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("The parameter's value where only this animation plays"));
                ImGui::SameLine();
                ImGui::BeginDisabled(s.blend.size() < 2);
                if (trash("##delclip", tr("Remove"))) removeClip = i;
                ImGui::EndDisabled();
                ImGui::PopID();
            }
            if (removeClip >= 0) { s.blend.erase(s.blend.begin() + removeClip); changed(); }
            ImGui::BeginDisabled(d.animations.empty() || s.blend.size() >= 64);
            if (iconButton("##addclip", Icon::New, tr("Add Animation"), false, ImVec2(ImGui::GetContentRegionAvail().x, fh))) {
                float top = s.blend[0].at;
                for (const SmState::Clip& c : s.blend) top = std::max(top, c.at);
                std::string name = d.animations[0].name; // the first one not in the blend yet
                for (const Animation& a : d.animations)
                    if (std::none_of(s.blend.begin(), s.blend.end(), [&](const SmState::Clip& c) { return c.animation == a.name; })) { name = a.name; break; }
                s.blend.push_back({name, top + 1});
                changed();
            }
            ImGui::EndDisabled();
        } else {
            rowLabel(tr("Animation"));
            animCombo("##sanim", s.animation, true);
        }
        if (missing) ImGui::TextColored(uiNote(ImVec4(1, 0.45f, 0.4f, 1)), "%s", tr("This animation was deleted. Choose another."));
        rowLabel(tr("Speed"));
        if (sliderFloat("##sspeed", &s.speed, 0, 3, "%.2fx")) { s.speed = std::clamp(s.speed, 0.0f, 10.0f); changed(); }
        rowLabel(tr("Loop"));
        if (ImGui::Checkbox("##sloop", &s.loop)) changed();
        ImGui::Spacing();
        const float bw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2;
        if (smSelState == m.entryState()) {
            ImGui::BeginDisabled();
            iconButton("##sentry", Icon::Play, tr("Entry state"), false, ImVec2(bw, fh));
            ImGui::EndDisabled();
        } else if (iconButton("##sentry", Icon::Play, tr("Set as Entry"), false, ImVec2(bw, fh), tr("The machine starts in this state"))) {
            m.entry = s.name;
            changed();
        }
        ImGui::SameLine();
        if (iconButton("##sdel", Icon::Trash, tr("Delete State"), false, ImVec2(bw, fh), nullptr, uiCol(theme::kDanger))) {
            m.removeState(smSelState);
            smSelState = -1;
            changed();
        }
    } else if (smSelTrans >= 0) {
        SmTransition& t = m.transitions[smSelTrans];
        if (smLastSelTrans != smSelTrans) { // a new selection: preview it from its exit time
            smLastSelTrans = smSelTrans;
            smFromTime = t.hasExitTime ? t.exitTime * stateDuration(d, m, blendFromState(m, t)) : 0;
            smBlendT = 0;
        }
        const std::string title = std::string(tr("Transition")) + "   " + (t.anyState ? tr("Any State") : t.from) + "  >  " + t.to;
        header(title.c_str(), false, nullptr);

        // Conditions.
        ImGui::TextDisabled("%s", tr("Conditions"));
        int removeCond = -1;
        for (int i = 0; i < (int)t.conditions.size(); i++) {
            SmCondition& c = t.conditions[i];
            ImGui::PushID(i);
            const int pi = m.findParam(c.param);
            const float rowW = ImGui::GetContentRegionAvail().x - fh - ImGui::GetStyle().ItemSpacing.x;
            const bool number = pi >= 0 && (m.params[pi].type == SmParamType::Float || m.params[pi].type == SmParamType::Int);
            const bool hasOp = pi >= 0 && m.params[pi].type != SmParamType::Trigger;
            const float sp = ImGui::GetStyle().ItemSpacing.x;
            const float opW = hasOp ? 56 * u : 0, valW = number ? std::max(44 * u, rowW * 0.28f) : 0;
            const float paramW = rowW - (hasOp ? opW + sp : 0) - (number ? valW + sp : 0);
            ImGui::SetNextItemWidth(paramW);
            if (ImGui::BeginCombo("##cp", c.param.c_str())) {
                for (const SmParam& p : m.params)
                    if (ImGui::Selectable(p.name.c_str(), p.name == c.param)) {
                        c.param = p.name;
                        if (!smOpValid(p.type, c.op)) c.op = smDefaultOp(p.type);
                        changed();
                    }
                ImGui::EndCombo();
            }
            if (hasOp) {
                const SmParamType type = m.params[pi].type;
                ImGui::SameLine();
                ImGui::SetNextItemWidth(opW);
                if (ImGui::BeginCombo("##op", opLabel(c.op))) {
                    const SmOp ops[] = {SmOp::IsTrue, SmOp::IsFalse, SmOp::Triggered, SmOp::Greater, SmOp::Less, SmOp::Equal, SmOp::NotEqual};
                    for (SmOp o : ops)
                        if (smOpValid(type, o) && ImGui::Selectable(opLabel(o), o == c.op)) { c.op = o; changed(); }
                    ImGui::EndCombo();
                }
                if (number) {
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(valW);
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
            if (trash("##cdel", tr("Remove the condition"))) removeCond = i;
            ImGui::PopID();
        }
        if (removeCond >= 0) { t.conditions.erase(t.conditions.begin() + removeCond); changed(); }
        ImGui::BeginDisabled(m.params.empty());
        if (iconButton("##addcond", Icon::New, tr("Add Condition"), false, ImVec2(ImGui::GetContentRegionAvail().x, fh))) {
            t.conditions.push_back({m.params[0].name, smDefaultOp(m.params[0].type), 0});
            changed();
        }
        ImGui::EndDisabled();
        if (m.params.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr("Add a parameter first"));
        if (t.conditions.empty() && !t.hasExitTime) ImGui::TextColored(uiNote(ImVec4(1, 0.75f, 0.3f, 1)), "%s", tr("No conditions: taken at once."));
        ImGui::Spacing();

        // Timing.
        rowLabel(tr("Exit time"));
        if (ImGui::Checkbox("##exiton", &t.hasExitTime)) changed();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Waits until this much of the animation has played"));
        if (t.hasExitTime) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1);
            if (sliderFloat("##exit", &t.exitTime, 0, 1, "%.2f")) { t.exitTime = std::clamp(t.exitTime, 0.0f, 1.0f); changed(); }
        }
        rowLabel(tr("Mix"));
        if (sliderFloat("##mix", &t.mix, 0, 1, "%.2fs")) { t.mix = std::clamp(t.mix, 0.0f, 5.0f); changed(); }
        if (sliderHovered()) ImGui::SetTooltip("%s", tr("Crossfade length in seconds"));
        rowLabel(tr("Interruptible"));
        if (ImGui::Checkbox("##intr", &t.interruptible)) changed();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Other transitions may cut the crossfade short"));

        // Item 18: the blend preview, shown in the preview above.
        header(tr("Blend preview"), false, nullptr);
        rowLabel(tr("From time"));
        sliderFloat("##from", &smFromTime, 0, std::max(0.001f, stateDuration(d, m, blendFromState(m, t))), "%.2fs");
        if (sliderHovered()) ImGui::SetTooltip("%s", tr("Where the from animation is when the transition starts"));
        rowLabel(tr("Blend"));
        float bt = std::clamp(smBlendT, 0.0f, t.mix);
        if (sliderFloat("##blend", &bt, 0, std::max(0.001f, t.mix), "%.2fs")) { smBlendT = bt; smPlayTransition = false; }
        ImGui::BeginDisabled(smPlaying);
        const float bw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2;
        if (iconButton("##playtr", smPlayTransition ? Icon::Pause : Icon::Play, smPlayTransition ? tr("Stop") : tr("Play Transition"), smPlayTransition, ImVec2(bw, fh))) {
            smPlayTransition = !smPlayTransition;
            if (smPlayTransition) smBlendT = -0.4f;
        }
        ImGui::SameLine();
        if (iconButton("##ghosts", Icon::Eye, tr("Ghosts"), smGhosts, ImVec2(bw, fh), tr("Faint from (red) and to (blue) poses"))) smGhosts = !smGhosts;
        ImGui::EndDisabled();
        if (smPlaying) ImGui::TextDisabled("%s", tr("Stop the machine to preview the blend."));
        ImGui::Spacing();
        if (iconButton("##deltr", Icon::Trash, tr("Delete Transition"), false, ImVec2(ImGui::GetContentRegionAvail().x, fh), nullptr, uiCol(theme::kDanger))) {
            m.transitions.erase(m.transitions.begin() + smSelTrans);
            smSelTrans = -1;
            changed();
        }
    } else {
        header(smSelAny ? tr("Any State") : tr("Selection"), false, nullptr);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", smSelAny ? tr("Any State: its transitions can start from every state.") : tr("Click a state or an arrow to edit it."));
        ImGui::PopStyleColor();
    }
    if (smSelTrans < 0) smLastSelTrans = -1;
    ImGui::EndChild();
    ImGui::EndChild();
    finishEdit();
    ImGui::End();
}

} // namespace osteon
