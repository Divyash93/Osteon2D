// Animate-mode views: playback bar, dopesheet, graph editor and preview.
#include "App.h"
#include "Icons.h"
#include "KeyReduce.h"
#include "LoopTools.h"
#include "imgui_internal.h"
#include <functional>
#include <set>

namespace osteon {

static ImU32 keyColor(TimelineType t) {
    switch (t) {
    // The same colours as the row icons (Icons.cpp), so a key's line matches the icon beside it: rotate green, translate
    // blue, scale red, shear yellow. The X / Y split channels use their family's colour.
    case TimelineType::Rotate: return IM_COL32(100, 210, 110, 255);
    case TimelineType::Translate: case TimelineType::TranslateX: case TimelineType::TranslateY: return IM_COL32(104, 160, 255, 255);
    case TimelineType::Scale: case TimelineType::ScaleX: case TimelineType::ScaleY: return IM_COL32(230, 90, 90, 255);
    case TimelineType::Shear: case TimelineType::ShearX: case TimelineType::ShearY: return IM_COL32(240, 200, 70, 255);
    case TimelineType::Attachment: return IM_COL32(240, 170, 60, 255);
    case TimelineType::RGBA: case TimelineType::RGB: case TimelineType::Alpha: case TimelineType::RGBA2: case TimelineType::RGB2: return IM_COL32(230, 120, 230, 255);
    case TimelineType::Deform: return IM_COL32(170, 120, 255, 255);
    case TimelineType::Event: return IM_COL32(200, 90, 255, 255);
    case TimelineType::DrawOrder: return IM_COL32(120, 230, 230, 255);
    default: return IM_COL32(220, 220, 220, 255);
    }
}

// Icon for each timeline type, as in Spine's dopesheet rows.
static Icon timelineIcon(TimelineType t) {
    switch (t) {
    case TimelineType::Rotate: return Icon::Rotate;
    case TimelineType::Translate: return Icon::Translate;
    case TimelineType::TranslateX: return Icon::TranslateX;
    case TimelineType::TranslateY: return Icon::TranslateY;
    case TimelineType::Scale: return Icon::Scale;
    case TimelineType::ScaleX: return Icon::ScaleX;
    case TimelineType::ScaleY: return Icon::ScaleY;
    case TimelineType::Shear: return Icon::Shear;
    case TimelineType::ShearX: return Icon::ShearX;
    case TimelineType::ShearY: return Icon::ShearY;
    case TimelineType::Inherit: return Icon::AxisParent;
    case TimelineType::Attachment: return Icon::Image;
    case TimelineType::Sequence: return Icon::Sequence;
    case TimelineType::RGBA: case TimelineType::RGB: case TimelineType::Alpha: case TimelineType::RGBA2: case TimelineType::RGB2: return Icon::Color;
    case TimelineType::Deform: return Icon::Deform;
    case TimelineType::DrawOrder: return Icon::DrawOrder;
    case TimelineType::Event: return Icon::Events;
    case TimelineType::Ik: return Icon::Ik;
    case TimelineType::Transform: return Icon::TransformCon;
    case TimelineType::Path: case TimelineType::PathMix: return Icon::PathCon;
    case TimelineType::SliderTime: case TimelineType::SliderMix: return Icon::Adjust;
    case TimelineType::PhysicsInertia: case TimelineType::PhysicsStrength: case TimelineType::PhysicsDamping: case TimelineType::PhysicsMass:
    case TimelineType::PhysicsWind: case TimelineType::PhysicsGravity: case TimelineType::PhysicsMix: case TimelineType::PhysicsReset: return Icon::PhysicsCon;
    }
    return Icon::Dot;
}

static std::string timelineLabel(const SkeletonData& d, const Timeline& t) {
    std::string target;
    if (isBoneTimeline(t.type) && t.target >= 0 && t.target < (int)d.bones.size()) target = d.bones[t.target].name;
    else if ((isSlotTimeline(t.type) || t.type == TimelineType::Deform) && t.target >= 0 && t.target < (int)d.slots.size()) target = d.slots[t.target].name;
    else if (t.type == TimelineType::Ik && t.target < (int)d.ik.size()) target = d.ik[t.target].name;
    else if (t.type == TimelineType::Transform && t.target < (int)d.transforms.size()) target = d.transforms[t.target].name;
    else if ((t.type == TimelineType::Path || t.type == TimelineType::PathMix) && t.target < (int)d.paths.size()) target = d.paths[t.target].name;
    else if (isSliderTimeline(t.type) && t.target >= 0 && t.target < (int)d.sliders.size()) target = d.sliders[t.target].name;
    else if (isPhysicsTimeline(t.type)) {
        std::string who = t.target >= 0 && t.target < (int)d.physics.size() ? d.physics[t.target].name : std::string("(global)");
        return who + "  " + (t.type == TimelineType::PhysicsMix ? "mix" : timelineName(t.type));
    }
    else if (t.type == TimelineType::Event) return "Events";
    else if (t.type == TimelineType::DrawOrder) return "Draw order";
    std::string kind = timelineName(t.type);
    if (t.type == TimelineType::Deform) kind = "deform " + t.attachment;
    return target + "  " + kind;
}

bool Editor::dopeFilterAllows(const Timeline& t) const { return dopeFiltersOff || timelineFilterAllows(dopeFilters, t.type, doc.tool); }

// The Filter button's panel: every kind of row as a small button. A click lights it or puts it out; with none lit all rows show.
void Editor::dopeFilterMenu() {
    enum Column { Left, Right, Half };
    struct Cell { int f; Icon icon; const char* name; Column col; };
    static const Cell cells[FilterCount] = {
        {FilterRotate, Icon::Rotate, "Rotate", Left}, {FilterCurrentTool, Icon::Cursor, "Current tool", Right},
        {FilterTranslate, Icon::Translate, "Translate", Left}, {FilterTranslateX, Icon::TranslateX, "X", Half}, {FilterTranslateY, Icon::TranslateY, "Y", Half},
        {FilterScale, Icon::Scale, "Scale", Left}, {FilterScaleX, Icon::ScaleX, "X", Half}, {FilterScaleY, Icon::ScaleY, "Y", Half},
        {FilterShear, Icon::Shear, "Shear", Left}, {FilterShearX, Icon::ShearX, "X", Half}, {FilterShearY, Icon::ShearY, "Y", Half},
        {FilterInherit, Icon::AxisParent, "Inherit", Left},
        {FilterRgba, Icon::Rgba, "RGBA", Left}, {FilterRgb, Icon::Rgb, "RGB", Half}, {FilterAlpha, Icon::Alpha, "Alpha", Half},
        {FilterAttachment, Icon::Image, "Attachment", Left}, {FilterIk, Icon::Ik, "IK", Right},
        {FilterDeform, Icon::Deform, "Deform", Left}, {FilterTransform, Icon::TransformCon, "Transform", Right},
        {FilterSequence, Icon::Sequence, "Sequence", Left}, {FilterPath, Icon::PathCon, "Path", Right},
        {FilterEvents, Icon::Events, "Event", Left}, {FilterPhysics, Icon::PhysicsCon, "Physics", Right},
        {FilterDrawOrder, Icon::DrawOrder, "Draw order", Left}, {FilterSlider, Icon::Adjust, "Slider", Right}};
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.93f); // a little smaller than the rest
    const float u = uiScale, h = 20 * u, seam = 1 * u, gap = 6 * u, iconW = 21 * u;
    float widths[3] = {}; // the widths the names need, in any language
    for (const Cell& c : cells) widths[c.col] = std::max(widths[c.col], iconW + ImGui::CalcTextSize(tr(c.name)).x + 8 * u);
    const float left = widths[Left], right = std::max(widths[Right], 2 * widths[Half] + seam), half = (right - seam) / 2;
    const ImVec2 o = ImGui::GetCursorPos();
    float y = o.y;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto cell = [&](int f, float x, float w) {
        const Cell& c = cells[f];
        const bool on = dopeFilters.count(f) > 0;
        ImGui::SetCursorPos(ImVec2(x, y));
        ImGui::PushID(f);
        if (iconButton("##f", c.icon, tr(c.name), on, ImVec2(w, h), nullptr, 0, true)) {
            if (on) dopeFilters.erase(f); else dopeFilters.insert(f);
            dopeFiltersOff = false;
        }
        ImGui::PopID();
    };
    const float x2 = o.x + left + gap;
    auto row = [&](int a, std::initializer_list<int> rest) {
        cell(a, o.x, left);
        if (rest.size() == 1) cell(*rest.begin(), x2, right);
        else { float x = x2; for (int f : rest) { cell(f, x, half); x += half + seam; } }
        y += h + seam;
    };
    auto line = [&] {
        ImGui::SetCursorPos(ImVec2(o.x, y + 3 * u));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddLine(p, ImVec2(p.x + left + gap + right, p.y), ImGui::GetColorU32(ImGuiCol_Separator));
        y += 7 * u;
    };
    row(FilterRotate, {FilterCurrentTool});
    row(FilterTranslate, {FilterTranslateX, FilterTranslateY});
    row(FilterScale, {FilterScaleX, FilterScaleY});
    row(FilterShear, {FilterShearX, FilterShearY});
    row(FilterInherit, {});
    line();
    row(FilterRgba, {FilterRgb, FilterAlpha});
    line();
    row(FilterAttachment, {FilterIk});
    row(FilterDeform, {FilterTransform});
    row(FilterSequence, {FilterPath});
    row(FilterEvents, {FilterPhysics});
    row(FilterDrawOrder, {FilterSlider});
    line();
    // Filter switches the lit kinds off and on without forgetting them; Reset forgets them.
    y += 2 * u;
    auto width = [&](const char* name) { return iconW + ImGui::CalcTextSize(tr(name)).x + 10 * u; };
    const float wf = width("Filter"), wr = width("Reset");
    ImGui::SetCursorPos(ImVec2(o.x + (left + gap + right - wf - wr - gap) / 2, y));
    ImGui::BeginDisabled(dopeFilters.empty());
    if (iconButton("##on", Icon::Filter, tr("Filter"), !dopeFilters.empty() && !dopeFiltersOff, ImVec2(wf, h), tr("Switches the filter off and on"))) dopeFiltersOff = !dopeFiltersOff;
    ImGui::SameLine(0, gap);
    if (iconButton("##reset", Icon::Undo, tr("Reset"), false, ImVec2(wr, h), tr("Shows every kind of row again"))) { dopeFilters.clear(); dopeFiltersOff = false; }
    ImGui::EndDisabled();
    ImGui::PopFont();
}

std::vector<int> Editor::visibleTimelines() {
    std::vector<int> out;
    Animation* an = doc.currentAnimation();
    if (!an) return out;
    auto sortRows = [&](std::vector<int>& v) {
        // Group by target then type, like the dopesheet hierarchy.
        std::stable_sort(v.begin(), v.end(), [&](int a, int b) {
            const Timeline &x = an->timelines[a], &y = an->timelines[b];
            bool xb = isBoneTimeline(x.type), yb = isBoneTimeline(y.type);
            if (xb != yb) return xb;
            if (x.target != y.target) return x.target < y.target;
            return x.type < y.type;
        });
    };
    if (dopeSync && !selKeys.empty()) { // Sync: the curves the Graph shows, which are those of the selected keys
        for (auto& k : selKeys)
            if (k.timeline < (int)an->timelines.size() && std::find(out.begin(), out.end(), k.timeline) == out.end()) out.push_back(k.timeline);
        sortRows(out);
        return out;
    }
    std::vector<int> bones, slots, iks, transforms, paths, physics, sliders;
    if (dopeLocked && !dopeSync) { bones = lockBones; slots = lockSlots; }
    else { bones = doc.selectedBones(); slots = doc.selectedSlots(); }
    for (auto& s : doc.selection) {
        if (s.type == SelType::Ik) iks.push_back(s.index);
        else if (s.type == SelType::Transform) transforms.push_back(s.index);
        else if (s.type == SelType::Path) paths.push_back(s.index);
        else if (s.type == SelType::Physics) physics.push_back(s.index);
        else if (s.type == SelType::Slider) sliders.push_back(s.index);
    }
    bool restrictRows = !bones.empty() || !slots.empty() || !iks.empty() || !transforms.empty() || !paths.empty() || !physics.empty() || !sliders.empty();
    auto in = [](const std::vector<int>& v, int x) { return std::find(v.begin(), v.end(), x) != v.end(); };
    for (size_t i = 0; i < an->timelines.size(); i++) {
        const Timeline& t = an->timelines[i];
        if (!dopeSync && !dopeFilterAllows(t)) continue;
        if (restrictRows) {
            bool keep;
            if (isBoneTimeline(t.type)) keep = in(bones, t.target);
            else if (isSlotTimeline(t.type) || t.type == TimelineType::Deform) keep = in(slots, t.target);
            else if (t.type == TimelineType::Ik) keep = in(iks, t.target);
            else if (t.type == TimelineType::Transform) keep = in(transforms, t.target);
            else if (t.type == TimelineType::Path || t.type == TimelineType::PathMix) keep = in(paths, t.target);
            else if (isSliderTimeline(t.type)) keep = in(sliders, t.target);
            else if (isPhysicsTimeline(t.type)) keep = t.target < 0 || in(physics, t.target);
            else keep = !slots.empty(); // draw order and events: shown with a related item
            if (!keep) continue;
        }
        out.push_back((int)i);
    }
    sortRows(out);
    return out;
}

// The bar above the ruler: playback in the middle, the animation and key tools on the left, the rest of the tools and
// the frame fields on the right, all on one line. Every block has the same height and the same gap. A panel too narrow
// for that gets the tools on a line of their own, and a very narrow one wraps block by block.
void Editor::playbackBar() {
    const float u = uiScale, fps = doc.data.fps;
    const float h = 23 * u, gap = 8 * u, seam = 1 * u; // seam: between the cells of one block
    Animation* an = doc.currentAnimation();
    const int total = (int)std::round(doc.playDuration() * fps);

    struct Block { float w; std::function<void()> draw; };
    // A run of joined cells on one plate.
    auto plate = [&](float w) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + w, p.y + h), uiG(theme::hex(theme::kField)), ImGui::GetStyle().FrameRounding);
    };
    auto cell = [&](const char* id, Icon ic, const char* tip, bool active = false, ImU32 color = 0) { return iconOnlyButton(id, ic, active, h, tip, color); };
    auto next = [&]() { ImGui::SameLine(0, seam); };
    // "Start 12": a number with its name inside the field, as wide as the name needs.
    auto fieldWidth = [&](const char* name) { return ImGui::CalcTextSize(name).x + ImGui::CalcTextSize(" 0000").x + 12 * u; };
    auto field = [&](const char* id, const char* name, int& v, int lo, int hi, const char* suffix, float w, const char* tip) {
        std::string fmt = std::string(name) + "  %d" + suffix;
        ImGui::SetNextItemWidth(w);
        bool changed = ImGui::DragInt(id, &v, 0.2f, lo, hi, fmt.c_str(), ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) ImGui::SetTooltip("%s", tip);
        return changed;
    };

    // Left: which animation, and how fast it plays.
    Block chooser{120 * u, [&] {
        ImGui::SetNextItemWidth(120 * u);
        if (ImGui::BeginCombo("##anim", an ? an->name.c_str() : "(no animation)")) {
            for (size_t i = 0; i < doc.data.animations.size(); i++)
                if (ImGui::Selectable(doc.data.animations[i].name.c_str(), (int)i == doc.animation)) { doc.animation = (int)i; doc.setTime(0); }
            ImGui::Separator();
            if (ImGui::Selectable(tr("+ New animation"))) newAnimation();
            if (ImGui::Selectable(tr("+ From Motion Library..."))) showMotionLibrary = true;
            ImGui::EndCombo();
        }
    }};
    Block speed{50 * u, [&] {
        ImGui::SetNextItemWidth(50 * u);
        ImGui::DragFloat("##speed", &doc.speed, 0.01f, 0.1f, 4, "%.2fx");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Playback speed (drag or double-click to type)"));
    }};

    // Middle: record (Auto Key), the transport, repeat.
    Block record{h, [&] {
        plate(h);
        const bool on = doc.autoKey;
        ImVec2 p = ImGui::GetCursorScreenPos();
        if (on) ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + h, p.y + h), IM_COL32(199, 61, 69, 255), ImGui::GetStyle().FrameRounding);
        ImGui::InvisibleButton("##autokey", ImVec2(h, h));
        if (ImGui::IsItemClicked()) doc.autoKey = !doc.autoKey;
        const bool hot = ImGui::IsItemHovered();
        if (hot && !on) ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + h, p.y + h), ImGui::GetColorU32(uiRaisedHi()), ImGui::GetStyle().FrameRounding);
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + h / 2, p.y + h / 2), 4 * u, on ? IM_COL32(255, 255, 255, 255) : IM_COL32(222, 80, 80, 255), 20);
        if (hot) ImGui::SetTooltip(tr("Auto Key (Ctrl+Shift+A): record changes as keys automatically"));
    }};
    const float transportW = 8 * h + 7 * seam;
    Block transport{transportW, [&] {
        std::vector<float> keys;
        if (an) for (auto& t : an->timelines) for (auto& k : t.keys) keys.push_back(k.time);
        std::sort(keys.begin(), keys.end());
        plate(transportW);
        if (cell("##first", Icon::FirstKey, "First key (Q)")) doc.setTime(keys.empty() ? 0 : keys.front());
        next();
        if (cell("##prevkey", Icon::PrevKey, "Previous key (S)")) for (auto it = keys.rbegin(); it != keys.rend(); ++it) if (*it < doc.time - 1e-4f) { doc.setTime(*it); break; }
        next();
        if (cell("##prevframe", Icon::PrevFrame, "Previous frame (F)")) doc.setTime(std::max(0.0f, std::round(doc.time * fps) - 1) / fps);
        next();
        if (cell("##pb", Icon::PlayBack, "Play backward (A)", doc.playing && doc.playBackward)) { doc.playing = !(doc.playing && doc.playBackward); doc.playBackward = true; }
        next();
        const bool fwd = doc.playing && !doc.playBackward;
        if (roundIconButton("##pf", fwd ? Icon::Pause : Icon::Play, fwd, h, fwd ? "Pause (D)" : "Play (D)", fwd ? IM_COL32(222, 120, 50, 255) : theme::hex(theme::kSelectedBg))) {
            doc.playBackward = false;
            doc.playing = !fwd;
        }
        next();
        if (cell("##nextframe", Icon::NextFrame, "Next frame (R)")) doc.setTime(std::round(doc.time * fps + 1) / fps);
        next();
        if (cell("##nextkey", Icon::NextKey, "Next key (W)")) for (float t : keys) if (t > doc.time + 1e-4f) { doc.setTime(t); break; }
        next();
        if (cell("##last", Icon::LastKey, "Last key (E)")) doc.setTime(keys.empty() ? 0 : keys.back());
    }};
    Block repeat{h, [&] {
        plate(h);
        if (cell("##loop", Icon::Loop, "Repeat playback", doc.loop)) doc.loop = !doc.loop;
    }};

    // Right: the current frame of the length, the loop range, the view options.
    const std::string ofTotal = " / " + std::to_string(total);
    const float frameW = fieldWidth(tr("Frame")) + ImGui::CalcTextSize(ofTotal.c_str()).x;
    Block frame{frameW, [&] {
        int cur = (int)std::round(doc.time * fps);
        if (field("##cur", tr("Frame"), cur, 0, 100000, ofTotal.c_str(), frameW, tr("Current frame (drag, or double-click to type)"))) doc.setTime(cur / fps);
    }};
    const float startW = fieldWidth(tr("Start")), endW = fieldWidth(tr("End"));
    Block range{startW + endW + h + 2 * seam, [&] {
        plate(startW + endW + h + 2 * seam);
        int ls = doc.loopStart >= 0 ? (int)std::round(doc.loopStart * fps) : 0;
        int le = doc.loopEnd >= 0 ? (int)std::round(doc.loopEnd * fps) : total;
        if (field("##ls", tr("Start"), ls, 0, std::max(le, 0), "", startW, tr("Loop start frame ([ sets it at the playhead)"))) doc.loopStart = ls / fps;
        next();
        if (field("##le", tr("End"), le, std::max(ls, 0), 100000, "", endW, tr("Loop end frame (] sets it at the playhead)"))) doc.loopEnd = le / fps;
        next();
        ImGui::BeginDisabled(doc.loopStart < 0 && doc.loopEnd < 0);
        if (cell("##clearloop", Icon::Trash, "Clear the loop range")) doc.loopStart = doc.loopEnd = -1;
        ImGui::EndDisabled();
    }};
    Block view{h, [&] {
        plate(h);
        if (cell("##dopeset", Icon::Gear, "Dopesheet view settings")) ImGui::OpenPopup("##dopesettings");
        if (timelinePopup("##dopesettings")) {
            ImGui::Checkbox(tr("Toolbar"), &dopeShowToolbar);
            ImGui::Checkbox(tr("Rows"), &dopeShowRows);
            endTimelinePopup();
        }
    }};

    using Blocks = std::vector<const Block*>;
    std::vector<Block> tools;
    if (dopeShowToolbar)
        for (DopeTools g : {DopeTools::View, DopeTools::Key, DopeTools::Edit, DopeTools::Curve, DopeTools::Animation, DopeTools::Move, DopeTools::NewKeys})
            tools.push_back({dopesheetToolWidth(g, h), [this, g, h] { dopesheetTools(g, h); }});
    Blocks left{&chooser, &speed}, middle{&record, &transport, &repeat}, right{&frame, &range, &view};
    auto width = [&](const Blocks& bs) {
        float w = bs.empty() ? 0 : gap * (bs.size() - 1);
        for (const Block* b : bs) w += b->w;
        return w;
    };
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float W = ImGui::GetContentRegionAvail().x, rowH = h + 6 * u;
    float y = at.y;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, (h - ImGui::GetFontSize()) / 2)); // fields as high as the buttons
    auto put = [&](const Blocks& bs, float x) {
        for (const Block* b : bs) {
            ImGui::SetCursorScreenPos(ImVec2(std::floor(at.x + x), y));
            ImGui::BeginGroup(); // a block may end with SameLine(): keep that from pulling the next one onto its line
            b->draw();
            ImGui::EndGroup();
            x += b->w + gap;
        }
    };
    auto flow = [&](const Blocks& bs) { // left to right, on as many lines as it takes
        float x = 0;
        for (const Block* b : bs) {
            if (x > 0 && x + b->w > W) { x = 0; y += rowH; }
            put({b}, x);
            x += b->w + gap;
        }
    };
    // All on one line: the first four groups of tools go left of playback, the others right of it.
    Blocks lineLeft = left, lineRight, toolLine;
    for (size_t i = 0; i < tools.size(); i++) {
        (i < 4 ? lineLeft : lineRight).push_back(&tools[i]);
        toolLine.push_back(&tools[i]);
    }
    lineRight.insert(lineRight.end(), right.begin(), right.end());
    if (width(lineLeft) + width(middle) + width(lineRight) + 2 * gap <= W) {
        left = lineLeft;
        right = lineRight;
    } else if (!toolLine.empty()) {
        flow(toolLine);
        y += rowH;
    }
    const float L = width(left), R = width(right);
    if (L + width(middle) + R + 2 * gap <= W) {
        const float C = width(middle);
        put(left, 0);
        put(middle, std::max(L + gap, std::min((W - C) / 2, W - R - gap - C)));
        put(right, W - R);
    } else {
        Blocks rest = left;
        if (width(middle) > W) { middle = {&transport}; rest.insert(rest.begin(), {&record, &repeat}); }
        put(middle, std::max(0.0f, (W - width(middle)) / 2));
        y += rowH;
        if (width(rest) + gap + R <= W) {
            put(rest, 0);
            put(right, W - R);
        } else {
            rest.insert(rest.end(), right.begin(), right.end());
            flow(rest);
        }
    }
    ImGui::PopStyleVar();
    ImGui::SetCursorScreenPos(ImVec2(at.x, y + h + ImGui::GetStyle().ItemSpacing.y));
}

// Sets curve type for a key; Bezier presets use handles at 1/3 and 2/3 of the segment.
static void setCurve(Timeline& tl, int ki, CurveType type, float easeIn = 1.0f / 3, float easeOut = 2.0f / 3, bool flat = true) {
    Key& k = tl.keys[ki];
    if (gPrefs.curveLastChosen) Document::newKeyCurve = type; // Settings > Behavior > Default curve
    k.curve = type;
    k.bezier.clear();
    if (type != CurveType::Bezier || ki + 1 >= (int)tl.keys.size()) {
        if (type == CurveType::Bezier) k.curve = CurveType::Linear;
        return;
    }
    const Key& n = tl.keys[ki + 1];
    int vc = std::max(1, timelineValueCount(tl.type));
    for (int v = 0; v < vc; v++) {
        float v0 = tl.type == TimelineType::Deform ? 0 : k.v[v], v1 = tl.type == TimelineType::Deform ? 1 : n.v[v];
        float dt = n.time - k.time;
        k.bezier.push_back(k.time + dt * easeIn);
        k.bezier.push_back(flat ? v0 : v0 + (v1 - v0) * easeIn);
        k.bezier.push_back(k.time + dt * easeOut);
        k.bezier.push_back(flat ? v1 : v0 + (v1 - v0) * easeOut);
    }
}

// Moves one value of a key, and the curve handles that hang on it.
static void shiftKeyValue(Timeline& tl, int ki, int v, float by) {
    if (ki < 0 || ki >= (int)tl.keys.size() || v >= (int)std::size(tl.keys[ki].v)) return;
    tl.keys[ki].v[v] += by;
    if ((int)tl.keys[ki].bezier.size() >= v * 4 + 4) tl.keys[ki].bezier[v * 4 + 1] += by;
    if (ki > 0 && (int)tl.keys[ki - 1].bezier.size() >= v * 4 + 4) tl.keys[ki - 1].bezier[v * 4 + 3] += by;
}

// Zoom controls for the dopesheet and the graph: out / slider / in / fit, and in the graph a vertical pair for the values.
static void timelineZoomControls(Editor& ed, bool graph) {
    const float u = ed.uiScale, h = 26 * u;
    const float fps = ed.doc.data.fps;
    ImGuiIO& io = ImGui::GetIO();
    const float viewW = std::max(120.0f, ImGui::GetWindowWidth() - (graph ? 170 : 215) * u); // the frames' visible width, about
    auto zoomTo = [&](float z) { // the middle of the view stays put
        float cf = ed.tlScroll + viewW / ed.tlZoom * 0.5f;
        ed.tlZoom = clampf(z, 1, 80);
        ed.tlScroll = std::max(0.0f, cf - viewW / ed.tlZoom * 0.5f);
    };
    ButtonGroup g;
    g.begin();
    if (iconOnlyButton("##tzout", Icon::ZoomOut, false, h, "Zoom out (Ctrl+wheel)")) zoomTo(ed.tlZoom / 1.25f);
    ImGui::SameLine(0, 1 * u);
    {
        const float tw = 84 * u;
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##tzslider", ImVec2(tw, h));
        const float lo = 0, hi = std::log(80.0f), pad = 7 * u;
        if (ImGui::IsItemActive()) zoomTo(std::exp(lo + clampf((io.MousePos.x - p.x - pad) / (tw - 2 * pad), 0, 1) * (hi - lo)));
        float t = clampf((std::log(ed.tlZoom) - lo) / (hi - lo), 0, 1), cy = p.y + h / 2, kx = p.x + pad + t * (tw - 2 * pad);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddLine(ImVec2(p.x + pad, cy), ImVec2(p.x + tw - pad, cy), uiG(theme::hex(theme::kBorder)), 2.0f * u);
        dl->AddLine(ImVec2(p.x + pad, cy), ImVec2(kx, cy), theme::hex(theme::kSelectedBg), 2.0f * u);
        drawKnob(dl, ImVec2(kx, cy), 5.5f * u, ImGui::IsItemActive());
        dl->AddCircle(ImVec2(kx, cy), 5.5f * u, theme::hex(theme::kSelectedBg), 18, 1.4f * u);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Zoom the frames"));
    }
    ImGui::SameLine(0, 1 * u);
    if (iconOnlyButton("##tzin", Icon::ZoomIn, false, h, "Zoom in (Ctrl+wheel)")) zoomTo(ed.tlZoom * 1.25f);
    ImGui::SameLine(0, 1 * u);
    if (iconOnlyButton("##tzfit", Icon::Fit, false, h, "Fit the whole animation in view")) {
        if (Animation* an = ed.doc.currentAnimation()) {
            ed.tlScroll = 0;
            ed.tlZoom = clampf((viewW - 30 * u) / std::max(1.0f, an->duration() * fps + 2), 1, 80);
        }
    }
    g.end();
    if (graph) { // the values: zoom the vertical range (Alt+wheel, middle-drag pans)
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled(tr("Values"));
        ImGui::SameLine(0, 5 * u);
        ButtonGroup g2;
        g2.begin();
        if (iconOnlyButton("##tzvout", Icon::ZoomOut, false, h, "Zoom the values out (Alt+wheel)")) ed.graphZoomY = clampf(ed.graphZoomY / 1.25f, 0.2f, 40);
        ImGui::SameLine(0, 1 * u);
        if (iconOnlyButton("##tzvin", Icon::ZoomIn, false, h, "Zoom the values in (Alt+wheel)")) ed.graphZoomY = clampf(ed.graphZoomY * 1.25f, 0.2f, 40);
        ImGui::SameLine(0, 1 * u);
        if (iconOnlyButton("##tzvfit", Icon::Fit, false, h, "Fit all the values in view")) { ed.graphZoomY = 1; ed.graphPanY = 0; }
        g2.end();
    }
}

// The width of a group of dopesheet tools, with cells `h` wide.
float Editor::dopesheetToolWidth(DopeTools group, float h) const {
    int n = 5;
    switch (group) {
    case DopeTools::View: n = dopeSync ? 2 : dopeLocked ? 6 : 4; break;
    case DopeTools::Key: n = 1; break;
    case DopeTools::Edit: n = 4; break;
    case DopeTools::Animation: n = 6; break;
    case DopeTools::Move: n = 3; break;
    case DopeTools::NewKeys: return ImGui::CalcTextSize(tr("New keys")).x + 10 * uiScale + h;
    default: break; // Curve
    }
    return n * h + (n - 1) * uiScale;
}

// One group of dopesheet tools (Sync / Filter / Lock / Onion skin, key editing, curves...), drawn at the cursor.
void Editor::dopesheetTools(DopeTools group, float h) {
    const float fps = doc.data.fps;
    auto tool = [&](const char* id, Icon ic, const char* tip, bool active) {
        bool r = iconOnlyButton(id, ic, active, h, tip);
        ImGui::SameLine(0, 1 * uiScale);
        return r;
    };
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + dopesheetToolWidth(group, h), p.y + h), uiG(theme::hex(theme::kField)), ImGui::GetStyle().FrameRounding);
    }
    if (group == DopeTools::View) {
    if (tool("##sync", Icon::Sync, "Sync: show the rows of the curves in the Graph (hides Lock and Filter)", dopeSync)) dopeSync = !dopeSync;
    if (!dopeSync) {
        bool filtersOn = !dopeFilters.empty() && !dopeFiltersOff;
        if (iconOnlyButton("##filter", Icon::Filter, ImGui::IsPopupOpen("##dopefilter"), h, "Filter: choose the kinds of rows shown (right-click switches the filter off and on). Red when a filter is on",
                           filtersOn ? IM_COL32(240, 84, 84, 255) : 0)) ImGui::OpenPopup("##dopefilter");
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) dopeFiltersOff = !dopeFiltersOff;
        ImGui::SameLine(0, 1 * uiScale);
        if (timelinePopup("##dopefilter")) {
            dopeFilterMenu();
            endTimelinePopup();
        }
        if (tool("##lock", Icon::Lock, "Lock: keep these rows while the selection changes", dopeLocked)) {
            dopeLocked = !dopeLocked;
            if (dopeLocked) { lockBones = doc.selectedBones(); lockSlots = doc.selectedSlots(); }
        }
        if (dopeLocked) {
            if (tool("##lockrefresh", Icon::Sync, "Refresh: show the rows of the current selection", false)) { lockBones = doc.selectedBones(); lockSlots = doc.selectedSlots(); }
            if (tool("##lockselect", Icon::Bone, "Select: select the bones of the rows shown", false)) {
                doc.clearSelection();
                for (int b : lockBones) doc.select({SelType::Bone, b, ""}, true);
                for (int sl : lockSlots) doc.select({SelType::Slot, sl, ""}, true);
            }
        }
    }
    if (tool("##ghost", Icon::Onion, "Onion skin (I): faded copies of the poses before and after. Right-click for its settings", ghosting)) ghosting = !ghosting;
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("##ghostmenu");
    if (timelinePopup("##ghostmenu")) { ghostMenu(); endTimelinePopup(); }
    }

    // Key tools on the selected keys: copy, cut, paste, delete, and the curve type.
    Animation* an = doc.currentAnimation();
    bool hasSel = an && !selKeys.empty();
    auto copyKeys = [&]() {
        keyClipboard.clear();
        float t0 = 1e9f;
        for (auto& k : selKeys) t0 = std::min(t0, an->timelines[k.timeline].keys[k.key].time);
        for (auto& k : selKeys) {
            Timeline shell = an->timelines[k.timeline];
            shell.keys = {an->timelines[k.timeline].keys[k.key]};
            keyClipboard.push_back({shell, {shell.keys[0].time - t0}});
        }
        setStatus(std::to_string(keyClipboard.size()) + " keys copied");
    };
    auto deleteKeys = [&]() {
        doc.checkpoint("Delete keys");
        an = doc.currentAnimation();
        std::sort(selKeys.begin(), selKeys.end(), [](const KeyRef& a, const KeyRef& b) { return a.timeline != b.timeline ? a.timeline > b.timeline : a.key > b.key; });
        for (auto& k : selKeys) an->timelines[k.timeline].keys.erase(an->timelines[k.timeline].keys.begin() + k.key);
        an->timelines.erase(std::remove_if(an->timelines.begin(), an->timelines.end(), [](const Timeline& t) { return t.keys.empty(); }), an->timelines.end());
        selKeys.clear();
    };
    if (group == DopeTools::Key) {
    if (tool("##keyshown", Icon::Key, "Key shown: key every bone property the dopesheet shows, at the current frame", false) && an) {
        doc.checkpoint("Key shown");
        std::set<std::pair<int, int>> done;
        for (int ti : visibleTimelines()) {
            const Timeline& tl = doc.currentAnimation()->timelines[ti];
            int ch = 0;
            switch (tl.type) {
            case TimelineType::Rotate: ch = (int)Channel::Rotate; break;
            case TimelineType::Translate: case TimelineType::TranslateX: case TimelineType::TranslateY: ch = (int)Channel::Translate; break;
            case TimelineType::Scale: case TimelineType::ScaleX: case TimelineType::ScaleY: ch = (int)Channel::Scale; break;
            case TimelineType::Shear: case TimelineType::ShearX: case TimelineType::ShearY: ch = (int)Channel::Shear; break;
            default: break;
            }
            if (ch && done.insert({tl.target, ch}).second) doc.keyBone(tl.target, ch);
        }
    }
    }
    if (group == DopeTools::Edit) {
    ImGui::BeginDisabled(!hasSel);
    if (tool("##copy", Icon::Copy, "Copy the selected keys (Ctrl+C)", false)) copyKeys();
    if (tool("##cut", Icon::Cut, "Cut the selected keys", false)) { copyKeys(); deleteKeys(); }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!an || keyClipboard.empty());
    if (tool("##paste", Icon::Paste, "Paste keys at the current frame (Ctrl+V)", false)) {
        doc.checkpoint("Paste keys");
        an = doc.currentAnimation();
        for (auto& [shell, rel] : keyClipboard) {
            Timeline& tl = an->get(shell.type, shell.target, shell.skin, shell.attachment);
            float t = std::round((doc.time + rel[0]) * fps) / fps;
            Key k = shell.keys[0];
            float shift = t - k.time;
            k.time = t;
            for (size_t b = 0; b < k.bezier.size(); b += 2) k.bezier[b] += shift;
            tl.setKey(t) = k;
        }
        selKeys.clear();
    }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!hasSel);
    if (tool("##delkeys", Icon::Trash, "Delete the selected keys (Del)", false)) deleteKeys();
    ImGui::EndDisabled();
    }
    if (group == DopeTools::Curve) {
    auto curveButton = [&](const char* id, Icon ic, const char* tip, CurveType type) {
        ImGui::BeginDisabled(!hasSel);
        if (tool(id, ic, tip, false)) {
            doc.checkpoint("Curve");
            an = doc.currentAnimation();
            for (auto& k : selKeys) setCurve(an->timelines[k.timeline], k.key, type, 1.0f / 3, 2.0f / 3, true);
        }
        ImGui::EndDisabled();
    };
    curveButton("##clin", Icon::CurveLinear, "Linear curve for the selected keys", CurveType::Linear);
    curveButton("##cbez", Icon::CurveBezier, "Bezier curve for the selected keys", CurveType::Bezier);
    curveButton("##cstep", Icon::CurveStepped, "Stepped curve for the selected keys", CurveType::Stepped);
    if (tool("##easepresets", Icon::Ease, "Ease presets: ready-made curves (sine, cubic, back...) and your own, for the selected keys", false)) ImGui::OpenPopup("##easepop");
    if (timelinePopup("##easepop")) { easePopup(); endTimelinePopup(); }
    ImGui::BeginDisabled(!an);
    if (tool("##simplify", Icon::Simplify, "Simplify keys: replace dense keys with a few smooth keys that follow the same motion", false))
        ImGui::OpenPopup("##simplifykeys");
    ImGui::EndDisabled();
    if (timelinePopup("##simplifykeys")) { simplifyKeysPopup(); endTimelinePopup(); }
    }
    if (group == DopeTools::Animation) {
    ImGui::BeginDisabled(!an);
    if (tool("##mirror", Icon::Mirror, "Mirror: the opposite pose or animation (left and right, front and back swapped)", false)) ImGui::OpenPopup("##mirrorpop");
    ImGui::EndDisabled();
    if (timelinePopup("##mirrorpop")) { mirrorPopup(); endTimelinePopup(); }
    ImGui::BeginDisabled(!an);
    if (tool("##loophelp", Icon::LoopTool, "Loop helper: make the end meet the start, and offset rows around the loop", false)) ImGui::OpenPopup("##looppop");
    ImGui::EndDisabled();
    if (timelinePopup("##looppop")) { loopPopup(); endTimelinePopup(); }
    if (tool("##audiotrack", Icon::Audio, "Audio track: a sound file played with this animation, drawn as a waveform", doc.audioTrack() != nullptr)) ImGui::OpenPopup("##audiopop");
    if (timelinePopup("##audiopop")) { audioPopup(); endTimelinePopup(); }
    if (tool("##animlayers", Icon::Skins, "Animation layers: play other animations under this one, and bake them together", showAnimLayers)) showAnimLayers = !showAnimLayers;
    if (tool("##poses", Icon::Pose, "Pose library: save poses and use them again in any animation", showPoses)) showPoses = !showPoses;
    if (tool("##rootmotion", Icon::Translate, "Root motion: how far this animation travels, make it play in place for a game", showRootMotion)) showRootMotion = !showRootMotion;
    if (tool("##ragdoll", Icon::PhysicsCon, "Ragdoll: let the character fall, throw it with the mouse, and keep the fall as an animation", showRagdoll)) showRagdoll = !showRagdoll;
    }
    if (group == DopeTools::Move) {
    if (tool("##shift", Icon::Shift, "Shift Keys: drag the selected keys in time", !dopeOffset)) dopeOffset = false;
    if (tool("##offset", Icon::Translate, "Offset Keys: dragging a key also moves the keys after it", dopeOffset)) dopeOffset = true;
    if (tool("##adjust", Icon::Adjust, "Adjust: while on, the Rotate, Translate, Scale and Pose tools shift all the selected keys by the same amount", dopeAdjust)) dopeAdjust = !dopeAdjust;
    }
    // The curve new keys get: the button shows the current one and opens the choice.
    if (group == DopeTools::NewKeys) {
        static const Icon icons[] = {Icon::CurveLinear, Icon::CurveStepped, Icon::CurveBezier};
        const char* names[] = {tr("Linear"), tr("Stepped"), tr("Smooth")};
        const int cur = std::max(0, std::min(2, (int)Document::newKeyCurve));
        ImVec2 p = ImGui::GetCursorScreenPos();
        const float tw = ImGui::CalcTextSize(tr("New keys")).x + 10 * uiScale;
        ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + 6 * uiScale, p.y + (h - ImGui::GetFontSize()) / 2), ImGui::GetColorU32(ImGuiCol_TextDisabled), tr("New keys"));
        ImGui::SetCursorScreenPos(ImVec2(p.x + tw, p.y));
        if (tool("##newkeycurve", icons[cur], "The curve new keys get: Linear, Stepped or Smooth (ease in and out)", false)) ImGui::OpenPopup("##newkeypop");
        if (timelinePopup("##newkeypop")) {
            ImGui::TextDisabled("%s", tr("Curve of new keys"));
            ImGui::Separator();
            for (int i : {0, 2, 1})
                if (ImGui::MenuItem(names[i], nullptr, i == cur)) { Document::newKeyCurve = (CurveType)i; saveSettingsFile(); }
            endTimelinePopup();
        }
    }
}

// Mirror: the pose at this frame or the whole animation, sides swapped (and flipped for front-view rigs).
void Editor::mirrorPopup() {
    ImGui::TextUnformatted(tr("Mirror"));
    const MirrorMap map = mirrorMap(doc.data);
    if (map.pairs == 0) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 320 * uiScale);
        ImGui::TextDisabled("%s", tr("No bone pairs found. Name the sides left/right, front/back, or end them in _l/_r (arm_l, arm_r)."));
        ImGui::PopTextWrapPos();
    } else {
        ImGui::TextDisabled(tr("%d bone pairs found"), map.pairs);
        if (ImGui::IsItemHovered()) {
            std::string list;
            for (auto& [a, b] : map.bonePairs) list += doc.data.bones[a].name + "  <->  " + doc.data.bones[b].name + "\n";
            ImGui::SetTooltip("%s", list.c_str());
        }
    }
    ImGui::Separator();
    ImGui::RadioButton(tr("Pose at this frame"), &mirrorWhat, 0);
    ImGui::RadioButton(tr("Whole animation, as a new copy"), &mirrorWhat, 1);
    ImGui::RadioButton(tr("Whole animation, in place"), &mirrorWhat, 2);
    ImGui::Separator();
    int mode = mirrorFlip ? 1 : 0;
    if (ImGui::RadioButton(tr("Swap sides (side view: the other step)"), mode == 0)) mirrorFlip = false;
    if (ImGui::RadioButton(tr("Flip left and right (front view)"), mode == 1)) mirrorFlip = true;
    ImGui::BeginDisabled(doc.selectedBones().empty());
    ImGui::Checkbox(tr("Only the selected bones and their partners"), &mirrorSelected);
    ImGui::EndDisabled();
    ImGui::Separator();
    if (ImGui::Button(tr("Mirror"))) {
        MirrorOptions o;
        o.swap = true;
        o.flip = mirrorFlip;
        const int n = doc.mirror(mirrorWhat, o, mirrorSelected && !doc.selectedBones().empty());
        selKeys.clear();
        if (n >= 0) {
            previewState = AnimationState(&doc.data);
            setStatus(mirrorWhat == 0 ? std::string(tr("Mirrored the pose:")) + " " + std::to_string(n) + " " + tr("bones keyed")
                                      : std::string(tr("Mirrored the animation:")) + " " + std::to_string(n) + " " + tr("rows changed"));
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Cancel"))) ImGui::CloseCurrentPopup();
}

void Editor::applyEaseToSelection(const EasePreset& e) {
    if (selKeys.empty() || !doc.currentAnimation()) return;
    doc.checkpoint("Ease");
    Animation* an = doc.currentAnimation();
    int n = 0;
    for (auto& k : selKeys) n += applyEase(an->timelines[k.timeline], k.key, e);
    doc.updatePose();
    setStatus(std::string(tr("Ease")) + " " + e.name + ": " + std::to_string(n) + " " + tr("keys"));
}

// Ease presets: thumbnails of the built-in curves and the user's own, applied to the selected keys.
void Editor::easePopup() {
    const std::string file = joinPath(appDataDir(), "ease_presets.json");
    if (!userEasesLoaded) {
        std::string text;
        if (readTextFile(file, text)) userEases = easePresetsFromJson(text);
        userEasesLoaded = true;
    }
    const float u = uiScale, w = 74 * u, h = 44 * u;
    // Slim when there is room beside the viewport's tool panels, wide and low when it has to go above them.
    const ImGuiWindow* tools = ImGui::FindWindowByName("##tbTools");
    const int columns = tools && tools->WasActive && tools->Pos.x - vpOrigin.x > 3 * w + 130 * u ? 3 : 6;
    const float textW = columns == 3 ? 240 * u : 480 * u;
    ImGui::TextUnformatted(tr("Ease presets"));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + textW);
    if (selKeys.empty()) ImGui::TextDisabled("%s", tr("Select keys in the dopesheet first; the curve goes from each key to the next."));
    ImGui::PopTextWrapPos();
    int deleteAt = -1;
    auto grid = [&](const std::vector<EasePreset>& list, bool mine) {
        for (size_t i = 0; i < list.size(); i++) {
            const EasePreset& e = list[i];
            if (i % columns) ImGui::SameLine();
            ImGui::PushID((int)i + (mine ? 1000 : 0));
            ImGui::BeginGroup();
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const bool click = ImGui::InvisibleButton("##ease", ImVec2(w, h));
            const bool hov = ImGui::IsItemHovered();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hov ? uiCol(theme::kHover) : uiCol(theme::kField), theme::kRoundS * u);
            // Room above and below for overshoots.
            const float x0 = p.x + 8 * u, x1 = p.x + w - 8 * u, yb = p.y + h - 12 * u, yt = p.y + 12 * u;
            dl->AddLine(ImVec2(x0, yb), ImVec2(x1, yb), uiCol(theme::kStroke));
            dl->AddLine(ImVec2(x0, yt), ImVec2(x1, yt), uiCol(theme::kStroke));
            ImVec2 pts[33];
            for (int k = 0; k <= 32; k++) {
                const float t = k / 32.0f;
                pts[k] = ImVec2(x0 + (x1 - x0) * t, yb + (yt - yb) * easeValue(e, t));
            }
            dl->AddPolyline(pts, 33, hov ? IM_COL32(255, 200, 90, 255) : uiCol(theme::kAccentSoft), 0, 2 * u);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w);
            ImGui::TextDisabled("%s", mine ? e.name.c_str() : tr(e.name.c_str()));
            ImGui::PopTextWrapPos();
            ImGui::EndGroup();
            if (click) applyEaseToSelection(e);
            if (mine && ImGui::BeginPopupContextItem("##del")) {
                if (ImGui::MenuItem(tr("Delete"))) deleteAt = (int)i;
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
    };
    ImGui::BeginDisabled(selKeys.empty());
    grid(builtInEases(), false);
    ImGui::EndDisabled();
    ImGui::Separator();
    ImGui::TextUnformatted(tr("My presets"));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + textW);
    if (userEases.empty()) ImGui::TextDisabled("%s", tr("None yet: shape a key's curve in the Graph, select the key and save it here."));
    else {
        ImGui::BeginDisabled(selKeys.empty());
        grid(userEases, true);
        ImGui::EndDisabled();
        ImGui::TextDisabled("%s", tr("Right-click one of yours to delete it."));
    }
    ImGui::PopTextWrapPos();
    if (deleteAt >= 0) {
        userEases.erase(userEases.begin() + deleteAt);
        writeTextFile(file, easePresetsToJson(userEases));
    }
    EasePreset mine;
    bool canSave = false;
    if (!selKeys.empty() && doc.currentAnimation()) {
        const KeyRef& k = selKeys.front();
        canSave = easeOfKey(doc.currentAnimation()->timelines[k.timeline], k.key, mine);
    }
    ImGui::SetNextItemWidth(180 * u);
    ImGui::InputTextWithHint("##easename", tr("Name"), easeName, sizeof easeName);
    if (columns > 3) ImGui::SameLine();
    ImGui::BeginDisabled(!canSave || !easeName[0]);
    if (ImGui::Button(tr("Save the selected key's curve"))) {
        mine.name = easeName;
        userEases.erase(std::remove_if(userEases.begin(), userEases.end(), [&](const EasePreset& e) { return e.name == mine.name; }), userEases.end());
        userEases.push_back(mine);
        writeTextFile(file, easePresetsToJson(userEases));
        easeName[0] = 0;
    }
    ImGui::EndDisabled();
}

// Loop helper: which rows do not meet at the loop, close them, and offset rows around the loop.
void Editor::loopPopup() {
    Animation* an = doc.currentAnimation();
    if (!an) { ImGui::CloseCurrentPopup(); return; }
    const float duration = an->duration(), fps = doc.data.fps;
    ImGui::TextUnformatted(tr("Loop helper"));
    if (duration <= 0) { ImGui::TextDisabled("%s", tr("The animation has no length yet.")); return; }
    std::set<int> selRows;
    for (auto& k : selKeys) selRows.insert(k.timeline);
    const std::vector<int> open = openLoopRows(*an, duration);
    if (open.empty()) ImGui::TextColored(uiNote(ImVec4(0.5f, 0.9f, 0.5f, 1)), "%s", tr("Every row ends where it starts."));
    else {
        ImGui::TextColored(uiNote(ImVec4(1, 0.7f, 0.3f, 1)), tr("%d rows do not end where they start:"), (int)open.size());
        ImGui::BeginChild("##openrows", ImVec2(320 * uiScale, std::min(6, (int)open.size()) * ImGui::GetTextLineHeightWithSpacing() + 4), ImGuiChildFlags_Borders);
        for (int i : open) ImGui::TextUnformatted(timelineLabel(doc.data, an->timelines[i]).c_str());
        ImGui::EndChild();
    }
    ImGui::Separator();
    if (selRows.empty() && loopScope == 1) loopScope = 0;
    ImGui::RadioButton(tr("Every row"), &loopScope, 0);
    ImGui::SameLine();
    ImGui::BeginDisabled(selRows.empty());
    ImGui::RadioButton(tr("Rows of the selected keys"), &loopScope, 1);
    ImGui::EndDisabled();
    auto include = [&](int i) { return loopScope == 0 || selRows.count(i) > 0; };
    ImGui::Checkbox(tr("Smooth the join"), &loopSmooth);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("The motion carries through the loop point instead of stopping or kinking there."));
    if (ImGui::Button(tr("Close the loop"))) {
        doc.checkpoint("Close loop");
        an = doc.currentAnimation();
        const int n = closeLoop(*an, duration, loopSmooth, include);
        selKeys.clear();
        doc.updatePose();
        setStatus(std::string(tr("Loop closed:")) + " " + std::to_string(n) + " " + tr("rows changed"));
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Copies each row's start to the end of the animation, so it loops without a jump."));
    ImGui::Separator();
    ImGui::TextUnformatted(tr("Offset rows around the loop"));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 320 * uiScale);
    ImGui::TextDisabled("%s", tr("Makes parts follow later (or earlier): hair, tails, capes, a second arm."));
    ImGui::PopTextWrapPos();
    ImGui::SetNextItemWidth(120 * uiScale);
    ImGui::InputInt(tr("frames"), &loopOffsetFrames);
    ImGui::BeginDisabled(selRows.empty() || loopOffsetFrames == 0);
    if (ImGui::Button(tr("Offset the rows of the selected keys"))) {
        doc.checkpoint("Offset loop");
        an = doc.currentAnimation();
        int n = 0;
        for (int i : selRows) n += offsetLoop(an->timelines[i], loopOffsetFrames / fps, duration);
        selKeys.clear();
        doc.updatePose();
        setStatus(std::string(tr("Offset")) + " " + std::to_string(n) + " " + tr("rows by") + " " + std::to_string(loopOffsetFrames) + " " + tr("frames"));
    }
    ImGui::EndDisabled();
}

// Onion skin settings in reach while animating; the same values as Settings > Viewport.
void Editor::ghostMenu() {
    bool ch = false;
    ch |= ImGui::Checkbox(tr("Onion skin"), &ghosting);
    ImGui::Separator();
    int mode = ghostAtKeys ? 1 : 0;
    if (ImGui::RadioButton(tr("Every few frames"), mode == 0)) { ghostAtKeys = false; ch = true; }
    if (ImGui::RadioButton(tr("At keys"), mode == 1)) { ghostAtKeys = true; ch = true; }
    ImGui::Separator();
    ch |= ImGui::RadioButton(tr("Before and after"), &ghostSides, 0);
    ch |= ImGui::RadioButton(tr("Before only"), &ghostSides, 1);
    ch |= ImGui::RadioButton(tr("After only"), &ghostSides, 2);
    ImGui::Separator();
    ImGui::SetNextItemWidth(220 * uiScale);
    ch |= sliderInt(tr("Ghosts each side"), &ghostFrames, 1, 8);
    ImGui::BeginDisabled(ghostAtKeys);
    ImGui::SetNextItemWidth(220 * uiScale);
    ch |= sliderInt(tr("Frames between"), &ghostStep, 1, 10);
    ImGui::EndDisabled();
    ImGui::SetNextItemWidth(220 * uiScale);
    ch |= sliderFloat(tr("Opacity"), &ghostAlpha, 0.05f, 1);
    float b[3] = {ghostBefore.r, ghostBefore.g, ghostBefore.b}, a[3] = {ghostAfter.r, ghostAfter.g, ghostAfter.b};
    if (ImGui::ColorEdit3(tr("Before"), b, ImGuiColorEditFlags_NoInputs)) { ghostBefore = Color(b[0], b[1], b[2], 1); ch = true; }
    ImGui::SameLine();
    if (ImGui::ColorEdit3(tr("After"), a, ImGuiColorEditFlags_NoInputs)) { ghostAfter = Color(a[0], a[1], a[2], 1); ch = true; }
    if (ch) saveSettingsFile();
}

// Simplify keys: the fewest smooth keys that follow the current motion, on the rows chosen. Shows how many keys remain
// before anything changes; one undo step.
void Editor::simplifyKeysPopup() {
    Animation* an = doc.currentAnimation();
    if (!an) { ImGui::CloseCurrentPopup(); return; }
    ImGui::TextUnformatted(tr("Simplify keys"));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 240 * uiScale);
    ImGui::TextDisabled("%s", tr("Replaces dense keys with the fewest smooth keys that follow the same motion. Stepped keys stay."));
    ImGui::PopTextWrapPos();
    ImGui::Separator();
    std::set<int> selRows;
    for (auto& k : selKeys) selRows.insert(k.timeline);
    if (selRows.empty() && simplifyScope == 0) simplifyScope = 2;
    ImGui::BeginDisabled(selRows.empty());
    ImGui::RadioButton(tr("Rows of the selected keys"), &simplifyScope, 0);
    ImGui::EndDisabled();
    ImGui::RadioButton(tr("Rows shown in the dopesheet"), &simplifyScope, 1);
    ImGui::RadioButton(tr("Whole animation"), &simplifyScope, 2);
    ImGui::SetNextItemWidth(220 * uiScale);
    sliderFloat(tr("Tolerance"), &simplifyTolerance, 0.25f, 8);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 240 * uiScale);
    ImGui::TextDisabled("%s", tr("Lower follows the motion more closely, higher keeps fewer keys."));
    ImGui::PopTextWrapPos();

    std::set<int> rows;
    if (simplifyScope == 0) rows = selRows;
    else if (simplifyScope == 1) for (int ti : visibleTimelines()) rows.insert(ti);
    auto include = [&](int ti) { return simplifyScope == 2 || rows.count(ti) > 0; };
    KeyReduceOptions o;
    o.tolerance = simplifyTolerance;
    o.loop = doc.loop;
    // The preview runs on a copy, again only when something it depends on changes.
    static std::string lastKey;
    static KeyReduceResult preview;
    std::string key = an->name + "|" + std::to_string(simplifyTolerance) + "|" + std::to_string(simplifyScope) + "|" + std::to_string(doc.loop);
    for (int ti : rows) key += "," + std::to_string(ti);
    size_t total = 0;
    for (auto& tl : an->timelines) total += tl.keys.size();
    key += "|" + std::to_string(total) + "|" + std::to_string(an->timelines.size());
    if (key != lastKey) {
        Animation copy = *an;
        preview = reduceKeys(copy, o, include);
        lastKey = key;
    }
    ImGui::Text(tr("Keys: %d -> %d"), preview.keysBefore, preview.keysAfter);
    ImGui::BeginDisabled(preview.keysAfter >= preview.keysBefore);
    if (ImGui::Button(tr("Simplify"))) {
        doc.checkpoint("Simplify keys");
        an = doc.currentAnimation();
        KeyReduceResult r = reduceKeys(*an, o, include);
        selKeys.clear();
        lastKey.clear();
        doc.updatePose();
        setStatus(std::string(tr("Simplified keys:")) + " " + std::to_string(r.keysBefore) + " -> " + std::to_string(r.keysAfter));
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr("Cancel"))) ImGui::CloseCurrentPopup();
}

// Shared by the toolbar, the context menu and Ctrl+C / Ctrl+V.
static void copySelectedKeys(Editor& ed, Animation* an) {
    ed.keyClipboard.clear();
    float t0 = 1e9f;
    for (auto& k : ed.selKeys) t0 = std::min(t0, an->timelines[k.timeline].keys[k.key].time);
    for (auto& k : ed.selKeys) {
        Timeline shell = an->timelines[k.timeline];
        shell.keys = {an->timelines[k.timeline].keys[k.key]};
        ed.keyClipboard.push_back({shell, {shell.keys[0].time - t0}});
    }
}

static void pasteKeys(Editor& ed, float fps) {
    ed.doc.checkpoint("Paste keys");
    Animation* an = ed.doc.currentAnimation();
    for (auto& [shell, rel] : ed.keyClipboard) {
        Timeline& tl = an->get(shell.type, shell.target, shell.skin, shell.attachment);
        float t = std::round((ed.doc.time + rel[0]) * fps) / fps;
        Key k = shell.keys[0];
        float shift = t - k.time;
        k.time = t;
        for (size_t b = 0; b < k.bezier.size(); b += 2) k.bezier[b] += shift;
        tl.setKey(t) = k;
    }
}

// The transform tool a bone property row stands for (clicking its name selects that tool).
static bool toolForTimeline(TimelineType t, Tool& tool) {
    switch (t) {
    case TimelineType::Rotate: tool = Tool::Rotate; return true;
    case TimelineType::Translate: case TimelineType::TranslateX: case TimelineType::TranslateY: tool = Tool::Translate; return true;
    case TimelineType::Scale: case TimelineType::ScaleX: case TimelineType::ScaleY: tool = Tool::Scale; return true;
    case TimelineType::Shear: case TimelineType::ShearX: case TimelineType::ShearY: tool = Tool::Shear; return true;
    default: return false;
    }
}

void Editor::dopesheetView() {
    minPanelSize(uiScale);
    ImGui::Begin(trWindow("Dopesheet"), &showDopesheet);
    if (doc.mode != Mode::Animate) {
        doc.adjust = false;
        ImGui::TextDisabled(tr("Switch to Animate mode (Ctrl+Tab or the SETUP label) to edit animations."));
        if (ImGui::Button(tr("Animate mode"))) doc.setMode(Mode::Animate);
        ImGui::End();
        return;
    }
    playbackBar();
    ImGui::Dummy(ImVec2(0, 2 * uiScale));
    Animation* an = doc.currentAnimation();
    if (!an) {
        ImGui::TextDisabled(tr("No animation. Create one to start keying."));
        if (ImGui::Button(tr("New animation"))) newAnimation();
        ImGui::End();
        return;
    }
    if (!dopeShowRows) { ImGui::End(); return; }
    // Adjust works on the selected keys.
    doc.adjust = dopeAdjust;
    doc.adjustKeys.clear();
    for (auto& k : selKeys) doc.adjustKeys.push_back({k.timeline, k.key});

    float fps = doc.data.fps;
    std::vector<int> rows = visibleTimelines();
    float labelW = 200 * uiScale, rowH = std::max(ImGui::GetTextLineHeight() + 2, dopeRowHeight * uiScale), rulerH = 22 * uiScale;
    ImVec2 origin = ImGui::GetCursorScreenPos();
    ImVec2 avail = ImGui::GetContentRegionAvail();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float canvasX = origin.x + labelW;
    float canvasW = avail.x - labelW;
    if (canvasW < 50) { ImGui::End(); return; }
    auto frameToX = [&](float f) { return canvasX + (f - tlScroll) * tlZoom; };
    auto xToFrame = [&](float x) { return (x - canvasX) / tlZoom + tlScroll; };

    // Background, ruler, loop range.
    dl->AddRectFilled(ImVec2(canvasX, origin.y), ImVec2(canvasX + canvasW, origin.y + avail.y), uiG(theme::hex(theme::kAppBg)));
    dl->AddRectFilled(ImVec2(canvasX, origin.y), ImVec2(canvasX + canvasW, origin.y + rulerH), uiG(theme::hex(theme::kPanel)));
    const auto [step, labelStep] = tickSteps(tlZoom, fps, gPrefs.fewerTicks != 0, uiScale);
    float durFrames = an->duration() * fps;
    for (int f = (int)std::max(0.0f, std::floor(tlScroll)); frameToX((float)f) < canvasX + canvasW; f++) {
        if (f % step) continue;
        float x = frameToX((float)f);
        bool major = f % labelStep == 0;
        dl->AddLine(ImVec2(x, origin.y + (major ? 6 : 14)), ImVec2(x, origin.y + rulerH), uiCol(theme::kTick));
        if (major) dl->AddText(ImVec2(x + 2, origin.y + 2), uiG(theme::hex(theme::kTextSecondary)), std::to_string(f).c_str());
        dl->AddLine(ImVec2(x, origin.y + rulerH), ImVec2(x, origin.y + avail.y), major ? uiG(theme::hex(theme::kBorder)) : uiG(theme::hex(theme::kPanel)));
    }
    // The audio track's waveform, faint behind the keys.
    if (const AudioSummary* wave = currentWaveform()) {
        const Document::AudioTrack* t = doc.audioTrack();
        const float top = origin.y + rulerH, bottom = origin.y + avail.y, mid = (top + bottom) / 2, amp = (bottom - top) * 0.42f;
        const ImU32 col = t->mute ? IM_COL32(150, 150, 150, 40) : theme::hex(theme::kAccentSoft, 70);
        for (float x = canvasX; x < canvasX + canvasW; x += 2) {
            const float s0 = xToFrame(x) / fps - t->offset, s1 = xToFrame(x + 2) / fps - t->offset;
            if (s1 < 0 || s0 > wave->duration) continue;
            const int a = std::max(0, (int)(s0 * wave->peaksPerSecond)), b = std::min((int)wave->peaks.size(), (int)(s1 * wave->peaksPerSecond) + 1);
            float pk = 0;
            for (int i = a; i < b; i++) pk = std::max(pk, wave->peaks[i]);
            if (pk > 0.002f) dl->AddRectFilled(ImVec2(x, mid - pk * amp), ImVec2(x + 2, mid + pk * amp), col);
        }
    }
    if (durFrames > 0) dl->AddRectFilled(ImVec2(frameToX(durFrames), origin.y + rulerH), ImVec2(canvasX + canvasW, origin.y + avail.y), (gLightUi ? IM_COL32(0, 0, 0, 22) : IM_COL32(0, 0, 0, 60)));
    if (doc.loopStart >= 0) dl->AddLine(ImVec2(frameToX(doc.loopStart * fps), origin.y), ImVec2(frameToX(doc.loopStart * fps), origin.y + avail.y), IM_COL32(80, 200, 80, 255), 2);
    if (doc.loopEnd >= 0) dl->AddLine(ImVec2(frameToX(doc.loopEnd * fps), origin.y), ImVec2(frameToX(doc.loopEnd * fps), origin.y + avail.y), IM_COL32(200, 80, 80, 255), 2);

    // Ruler scrubbing.
    ImGui::SetCursorScreenPos(ImVec2(canvasX, origin.y));
    ImGui::InvisibleButton("##ruler", ImVec2(canvasW, rulerH));
    if (ImGui::IsItemActive()) {
        // Dragging past either end of the ruler scrolls the view, faster the further out the pointer is.
        float mx = ImGui::GetMousePos().x;
        if (mx < canvasX + 8) tlScroll = std::max(0.0f, tlScroll - (4 + (canvasX + 8 - mx) * 0.15f) / tlZoom);
        else if (mx > canvasX + canvasW - 8) tlScroll += (4 + (mx - (canvasX + canvasW - 8)) * 0.15f) / tlZoom;
        doc.playing = false;
        doc.setTime(std::max(0.0f, std::round(xToFrame(mx))) / fps);
    }

    // Interaction state.
    enum { DragNone, DragMove, DragScale };
    static int dragMode = DragNone;
    static bool boxSel = false, boxAdditive = false, boxFromKey = false, dupKeys = false, panning = false, panMoved = false;
    static std::vector<KeyRef> boxRefs;
    static ImVec2 boxStart, panStart;
    static int boxButton = ImGuiMouseButton_Left;
    static double boxDone = -1; // when a selection box was finished: a click right after it does not undo the selection by accident
    auto justBoxed = [&] { return gPrefs.dopeBoxPause && !selKeys.empty() && ImGui::GetTime() - boxDone < 0.6; };
    static float dragStartFrame = 0, scalePivot = 0, scaleOld = 0;
    static std::vector<std::pair<KeyRef, float>> dragOrig;
    static std::vector<std::pair<int, Key>> dupOrig;
    ImGuiIO& io = ImGui::GetIO();
    bool canvasHovered = ImGui::IsMouseHoveringRect(ImVec2(canvasX, origin.y + rulerH), ImVec2(canvasX + canvasW - 12 * uiScale, origin.y + avail.y - 22 * uiScale)) && ImGui::IsWindowHovered(); // not over the scroll bars
    bool labelHovered = ImGui::IsMouseHoveringRect(ImVec2(origin.x, origin.y + rulerH), ImVec2(canvasX, origin.y + avail.y)) && ImGui::IsWindowHovered();
    float y = origin.y + rulerH - tlRowScroll;
    int hitTimeline = -1, hitKey = -1;
    std::string hitGroup;      // a key in an overview or bone row: all the keys of that group at that frame
    float hitGroupTime = 0;
    std::map<int, float> rowYOf; // where each timeline's keys are drawn (its own row, or its folded group's header)
    dl->PushClipRect(ImVec2(origin.x, origin.y + rulerH), ImVec2(origin.x + avail.x, origin.y + avail.y), true);

    // Group the timelines by bone or slot (types without a target group by type), with a folding header row each.
    auto groupKey = [&](const Timeline& tl) -> std::string {
        if (isBoneTimeline(tl.type)) return "b" + std::to_string(tl.target);
        if (isSlotTimeline(tl.type) || tl.type == TimelineType::Deform) return "s" + std::to_string(tl.target);
        if (isPhysicsTimeline(tl.type)) return "p" + std::to_string(tl.target);
        if (isSliderTimeline(tl.type)) return "l" + std::to_string(tl.target);
        return std::string("o") + timelineName(tl.type);
    };
    struct DRow { int kind; int ti; std::string key; }; // kind 0 overview, 1 group header, 2 property
    std::vector<DRow> layout;
    std::map<std::string, std::vector<int>> groupTimelines;
    std::string lastKey;
    layout.push_back({0, -1, "overview"});
    for (int ti : rows) {
        std::string key = groupKey(an->timelines[ti]);
        groupTimelines[key].push_back(ti);
        if (key != lastKey) { layout.push_back({1, -1, key}); lastKey = key; }
        if (!collapsedGroups.count(key)) layout.push_back({2, ti, key});
    }
    groupTimelines["overview"] = rows;
    auto groupTitle = [&](int ti, Icon& ic, ImU32& col) -> std::string {
        const Timeline& tl = an->timelines[ti];
        if (isBoneTimeline(tl.type)) {
            const Color& c = doc.data.bones[tl.target].color;
            ic = Icon::Bone;
            col = ImGui::ColorConvertFloat4ToU32(ImVec4(c.r, c.g, c.b, 1));
            return doc.data.bones[tl.target].name;
        }
        if (isSlotTimeline(tl.type) || tl.type == TimelineType::Deform) {
            ic = Icon::Slot;
            col = IM_COL32(120, 190, 240, 255);
            return doc.data.slots[tl.target].name;
        }
        if (isSliderTimeline(tl.type)) {
            ic = Icon::Adjust;
            col = IM_COL32(120, 190, 250, 255);
            return tl.target >= 0 && tl.target < (int)doc.data.sliders.size() ? doc.data.sliders[tl.target].name : std::string("slider");
        }
        if (isPhysicsTimeline(tl.type)) {
            ic = Icon::PhysicsCon;
            col = IM_COL32(120, 190, 250, 255);
            return tl.target >= 0 && tl.target < (int)doc.data.physics.size() ? doc.data.physics[tl.target].name : std::string("physics (global)");
        }
        ic = timelineIcon(tl.type);
        col = keyColor(tl.type);
        return timelineName(tl.type);
    };
    // The frames a header row shows keys at: every key when folded (and for the overview), else only frames where
    // several of its properties are keyed together. Each carries the colour of its key type, or white when types share the frame.
    struct HeaderKey { float time; ImU32 color; };
    auto headerKeys = [&](const std::string& key, bool all) {
        std::map<int, std::pair<int, std::set<int>>> at; // frame*1000 -> (count, types)
        for (int gt : groupTimelines[key])
            for (auto& k : an->timelines[gt].keys) {
                auto& e = at[(int)std::lround(k.time * fps * 1000)];
                e.first++;
                e.second.insert((int)an->timelines[gt].type);
            }
        std::vector<HeaderKey> out;
        for (auto& [f, e] : at) {
            if (!all && e.first < 2) continue;
            ImU32 col = IM_COL32(255, 255, 255, 255);
            if (e.second.size() == 1) col = keyColor((TimelineType)*e.second.begin());
            out.push_back({f / 1000.0f / fps, col});
        }
        return out;
    };
    auto keysAt = [&](const std::string& key, float t) {
        std::vector<KeyRef> out;
        for (int gt : groupTimelines[key]) {
            const Timeline& tl = an->timelines[gt];
            for (size_t k = 0; k < tl.keys.size(); k++) if (std::fabs(tl.keys[k].time - t) < 1e-4f) out.push_back({gt, (int)k});
        }
        return out;
    };

    // Row bands: bone / slot rows get a cool grey band, property rows a plain one, with a thin line between rows.
    // They are translucent so the frame grid shows through, and darker on the Light theme.
    const ImU32 bandGroup = gLightUi ? IM_COL32(60, 72, 100, 46) : IM_COL32(140, 150, 170, 40);
    const ImU32 bandProp = gLightUi ? IM_COL32(0, 0, 0, 14) : IM_COL32(255, 255, 255, 22);
    const ImU32 bandLine = gLightUi ? IM_COL32(0, 0, 0, 30) : IM_COL32(0, 0, 0, 80);
    auto rowBand = [&](float ry, ImU32 col) {
        dl->AddRectFilled(ImVec2(origin.x, ry), ImVec2(canvasX + canvasW, ry + rowH), col);
        dl->AddLine(ImVec2(origin.x, ry + rowH - 0.5f), ImVec2(canvasX + canvasW, ry + rowH - 0.5f), bandLine);
    };

    for (const DRow& e : layout) {
        if (e.kind == 1) rowBand(y, bandGroup);
        else if (e.kind != 0) rowBand(y, bandProp);
        if (e.kind == 0 || e.kind == 1) {
            bool overview = e.kind == 0;
            Icon gi = Icon::Animations;
            ImU32 gc = IM_COL32(120, 200, 255, 255);
            std::string title = an->name;
            if (!overview) title = groupTitle(groupTimelines[e.key].front(), gi, gc);
            bool closed = !overview && collapsedGroups.count(e.key) > 0;
            ImVec2 hmin(origin.x, y), hmax(origin.x + labelW, y + rowH);
            float is = rowH * 0.62f;
            bool over = ImGui::IsWindowHovered() && !canvasHovered && ImGui::IsMouseHoveringRect(hmin, hmax);
            if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                float mx = io.MousePos.x - origin.x;
                if (overview) doc.selection = {{SelType::Animation, doc.animation, ""}}; // clicking the name selects the animation
                else if (mx < 6 + is + 6) { if (closed) collapsedGroups.erase(e.key); else collapsedGroups.insert(e.key); } // the +/- icon folds
                else {
                    const Timeline& first = an->timelines[groupTimelines[e.key].front()];
                    Sel s = isBoneTimeline(first.type) ? Sel{SelType::Bone, first.target, ""}
                          : (isSlotTimeline(first.type) || first.type == TimelineType::Deform) ? Sel{SelType::Slot, first.target, ""} : Sel{};
                    if (s.type != SelType::None) doc.select(s, io.KeyCtrl);
                }
            }
            if (over && !overview && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { // right-click on the name folds the row
                if (closed) collapsedGroups.erase(e.key); else collapsedGroups.insert(e.key);
            }
            if (over) dl->AddRectFilled(hmin, hmax, uiG(IM_COL32(255, 255, 255, 10)));
            dl->AddLine(ImVec2(origin.x, y), ImVec2(origin.x + avail.x, y), uiG(theme::hex(theme::kDivider)));
            if (!overview) drawIcon(dl, closed ? Icon::GroupClosed : Icon::GroupOpen, ImVec2(origin.x + 6 + is / 2, y + rowH / 2), is * 0.8f, theme::hex(theme::kTextSecondary));
            drawIcon(dl, gi, ImVec2(origin.x + 6 + (overview ? 0 : is + 10) + is / 2, y + rowH / 2), is, gc);
            dl->AddText(ImVec2(origin.x + 6 + (overview ? is + 6 : is * 2 + 14), y + 3), uiTextColor(), title.c_str());
            // Keys: all of them for the overview and a folded row, only shared frames for an unfolded row.
            float cy = y + rowH / 2;
            for (const HeaderKey& hk : headerKeys(e.key, overview || closed)) {
                float x = frameToX(hk.time * fps);
                if (x < canvasX - 8 || x > canvasX + canvasW + 8) continue;
                bool sel = true;
                std::vector<KeyRef> at = keysAt(e.key, hk.time);
                for (auto& r : at) if (std::find(selKeys.begin(), selKeys.end(), r) == selKeys.end()) sel = false;
                float r = 4.5f;
                ImVec2 pts[4] = {ImVec2(x, cy - r), ImVec2(x + r, cy), ImVec2(x, cy + r), ImVec2(x - r, cy)};
                dl->AddConvexPolyFilled(pts, 4, sel && !at.empty() ? IM_COL32(255, 255, 255, 255) : hk.color);
                dl->AddPolyline(pts, 4, sel && !at.empty() ? uiCol(theme::kAccentSoft) : IM_COL32(0, 0, 0, 255), ImDrawFlags_Closed, sel ? 2.0f : 1.0f);
                if (canvasHovered && std::fabs(io.MousePos.x - x) <= r + 1 && std::fabs(io.MousePos.y - cy) <= r + 1) { hitGroup = e.key; hitGroupTime = hk.time; }
            }
            if (!overview && closed) for (int gt : groupTimelines[e.key]) rowYOf[gt] = y;
            y += rowH;
            continue;
        }
        int ti = e.ti;
        const Timeline& tl = an->timelines[ti];
        rowYOf[ti] = y;
        bool rowSel = false;
        for (auto& k : selKeys) if (k.timeline == ti) rowSel = true;
        ImVec2 lmin(origin.x, y), lmax(origin.x + labelW, y + rowH);
        bool over = ImGui::IsWindowHovered() && !canvasHovered && ImGui::IsMouseHoveringRect(lmin, lmax);
        if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { // the name selects the item, and for a bone property its tool
            Sel s = isBoneTimeline(tl.type) ? Sel{SelType::Bone, tl.target, ""}
                  : (isSlotTimeline(tl.type) || tl.type == TimelineType::Deform) ? Sel{SelType::Slot, tl.target, ""}
                  : tl.type == TimelineType::Ik ? Sel{SelType::Ik, tl.target, ""}
                  : tl.type == TimelineType::Transform ? Sel{SelType::Transform, tl.target, ""}
                  : isSliderTimeline(tl.type) ? Sel{SelType::Slider, tl.target, ""}
                  : isPhysicsTimeline(tl.type) && tl.target >= 0 ? Sel{SelType::Physics, tl.target, ""} : Sel{};
            if (s.type != SelType::None) doc.select(s, io.KeyCtrl);
            Tool tool;
            if (toolForTimeline(tl.type, tool)) doc.tool = tool;
        }
        if (over) dl->AddRectFilled(lmin, lmax, uiG(IM_COL32(255, 255, 255, 10)));
        if (rowSel) dl->AddRectFilled(lmin, lmax, theme::hex(theme::kSelectedBg, 110));
        float iconSize = rowH * 0.62f, indent = 6 + iconSize * 2 + 14;
        drawIcon(dl, timelineIcon(tl.type), ImVec2(origin.x + indent + iconSize / 2, y + rowH / 2), iconSize, keyColor(tl.type));
        std::string kind = tl.type == TimelineType::Deform ? "deform " + tl.attachment : tl.type == TimelineType::PhysicsMix ? std::string("mix") : std::string(timelineName(tl.type));
        dl->AddText(ImVec2(origin.x + indent + iconSize + 6, y + 3), uiDimTextColor(), kind.c_str());
        // Interpolation between keys: a thin line through the middle of the row in the channel's colour. A curved (bezier)
        // segment starts with a small hook drawn from its real easing shape; a stepped one ends with a small step mark; linear
        // segments and unchanged values are a plain line. Keys are thin vertical bars.
        int vc = timelineValueCount(tl.type);
        float cy = y + rowH / 2;
        float barH = rowH * 0.80f;
        const ImU32 kc = keyColor(tl.type);
        const ImU32 lineCol = (kc & 0x00FFFFFF) | (200u << 24);
        const float lineW = 1.3f;
        const float hookH = std::max(3.0f, rowH * 0.22f); // how far below the line a hook starts
        dl->PushClipRect(ImVec2(canvasX, y), ImVec2(canvasX + canvasW, y + rowH), true); // nothing over the names
        for (size_t k = 0; k + 1 < tl.keys.size() && vc > 0; k++) {
            const Key& ka = tl.keys[k];
            const Key& kb = tl.keys[k + 1];
            float x0 = frameToX(ka.time * fps), x1 = frameToX(kb.time * fps);
            if (x1 <= x0 || x1 < canvasX || x0 > canvasX + canvasW) continue;
            const float gap = 2.5f;                 // the line stops just short of the key bars
            float a = x0 + gap, b = x1 - gap;
            if (b <= a) continue;
            bool differs = false;
            for (int v = 0; v < vc; v++) if (std::fabs(ka.v[v] - kb.v[v]) > 1e-4f) differs = true;
            if (!differs || ka.curve == CurveType::Linear) { dl->AddLine(ImVec2(a, cy), ImVec2(b, cy), lineCol, lineW); continue; }
            const float hookW = std::min(12.0f, (b - a) * 0.4f);
            if (ka.curve == CurveType::Stepped) { // flat, then a small step just before the next key
                float sx = b - hookW * 0.5f;
                dl->AddLine(ImVec2(a, cy), ImVec2(sx, cy), lineCol, lineW);
                dl->AddLine(ImVec2(sx, cy), ImVec2(sx, cy - hookH), lineCol, lineW);
                dl->AddLine(ImVec2(sx, cy - hookH), ImVec2(b, cy - hookH), lineCol, lineW);
                continue;
            }
            // Bezier: the hook follows the segment's easing over its first few pixels, rising from below into the line.
            bool bez = (int)ka.bezier.size() >= 4 && std::fabs(kb.v[0] - ka.v[0]) > 1e-6f;
            const int n = 8;
            ImVec2 pts[n + 1];
            for (int q = 0; q <= n; q++) {
                float f = (float)q / n, e = f;
                if (bez) {
                    float tm = ka.time + (kb.time - ka.time) * f;
                    float val = bezierValue(tm, ka.time, ka.v[0], ka.bezier[0], ka.bezier[1], ka.bezier[2], ka.bezier[3], kb.time, kb.v[0]);
                    e = std::clamp((val - ka.v[0]) / (kb.v[0] - ka.v[0]), -0.25f, 1.25f);
                }
                pts[q] = ImVec2(a + hookW * f, cy + hookH * (1 - e));
            }
            dl->AddPolyline(pts, n + 1, lineCol, 0, lineW);
            dl->AddLine(ImVec2(a + hookW, cy), ImVec2(b, cy), lineCol, lineW);
        }
        for (size_t k = 0; k < tl.keys.size(); k++) {
            float x = frameToX(tl.keys[k].time * fps);
            if (x < canvasX - 8 || x > canvasX + canvasW + 8) continue;
            bool sel = std::find(selKeys.begin(), selKeys.end(), KeyRef{ti, (int)k}) != selKeys.end();
            float hw = sel ? 2.5f : 1.75f;
            ImVec2 kmin(x - hw, cy - barH * 0.5f), kmax(x + hw, cy + barH * 0.5f);
            if (sel) dl->AddRectFilled(ImVec2(kmin.x - 1, kmin.y - 1), ImVec2(kmax.x + 1, kmax.y + 1), uiCol(theme::kAccentSoft));
            dl->AddRectFilled(kmin, kmax, sel ? IM_COL32(255, 255, 255, 255) : keyColor(tl.type));
            if (canvasHovered && std::fabs(io.MousePos.x - x) <= 4 && std::fabs(io.MousePos.y - cy) <= barH * 0.5f) { hitTimeline = ti; hitKey = (int)k; }
        }
        dl->PopClipRect();
        y += rowH;
    }
    if (rows.empty())
        dl->AddText(ImVec2(origin.x + 8, y + 6), uiG(theme::hex(theme::kTextSecondary)),
                    !doc.currentAnimation()->timelines.empty() && !dopeFilters.empty() && !dopeFiltersOff && !dopeSync ? tr("No keys of the kinds chosen in the Filter.")
                    : doc.selection.empty() ? "No keys yet. Pose bones with Auto Key on, or press K/L to key." : "No keys for the selection.");

    // The box around the selected keys: its left and right edges scale their timing.
    float selMin = 1e9f, selMax = -1e9f, boxTop = 1e9f, boxBot = -1e9f;
    for (auto& k : selKeys) {
        if (k.timeline >= (int)an->timelines.size() || k.key >= (int)an->timelines[k.timeline].keys.size() || !rowYOf.count(k.timeline)) continue;
        float t = an->timelines[k.timeline].keys[k.key].time;
        selMin = std::min(selMin, t); selMax = std::max(selMax, t);
        boxTop = std::min(boxTop, rowYOf[k.timeline]); boxBot = std::max(boxBot, rowYOf[k.timeline] + rowH);
    }
    bool haveBox = selKeys.size() >= 2 && selMax - selMin > 1e-4f;
    ImVec2 leftH0, leftH1, rightH0, rightH1;
    int hoverEdge = 0; // 1 = left, 2 = right
    if (haveBox) {
        float x0 = frameToX(selMin * fps), x1 = frameToX(selMax * fps);
        leftH0 = ImVec2(x0 - 13, boxTop); leftH1 = ImVec2(x0 - 7, boxBot);
        rightH0 = ImVec2(x1 + 7, boxTop); rightH1 = ImVec2(x1 + 13, boxBot);
        auto inRect = [&](ImVec2 a, ImVec2 b) { return io.MousePos.x >= a.x && io.MousePos.x <= b.x && io.MousePos.y >= a.y && io.MousePos.y <= b.y; };
        if (canvasHovered && inRect(leftH0, leftH1)) hoverEdge = 1;
        else if (canvasHovered && inRect(rightH0, rightH1)) hoverEdge = 2;
        dl->AddRect(ImVec2(x0 - 7, boxTop), ImVec2(x1 + 7, boxBot), uiCol(theme::kAccentSoft, 110));
        dl->AddRectFilled(leftH0, leftH1, hoverEdge == 1 || (dragMode == DragScale && scalePivot > selMax - 1e-4f) ? uiCol(theme::kAccentSoft) : uiCol(theme::kAccentSoft, 150), 2);
        dl->AddRectFilled(rightH0, rightH1, hoverEdge == 2 || (dragMode == DragScale && scalePivot < selMin + 1e-4f) ? uiCol(theme::kAccentSoft) : uiCol(theme::kAccentSoft, 150), 2);
    }
    dl->PopClipRect();

    // Current time line; during playback the view follows it.
    // The view follows it while playing and whenever it is moved out of sight (stepping, key jumps, typing a frame).
    static float lastDopeTime = -1;
    float tx = frameToX(doc.time * fps);
    bool timeMoved = std::fabs(doc.time - lastDopeTime) > 1e-6f;
    lastDopeTime = doc.time;
    if ((doc.playing || timeMoved) && !ImGui::IsMouseDragging(ImGuiMouseButton_Left) && (tx > canvasX + canvasW - 20 || tx < canvasX + 2)) {
        tlScroll = std::max(0.0f, doc.time * fps - std::min(4.0f, canvasW / tlZoom * 0.25f));
        tx = frameToX(doc.time * fps);
    }
    dl->PushClipRect(ImVec2(canvasX, origin.y), ImVec2(canvasX + canvasW, origin.y + avail.y), true); // never drawn over the names
    dl->AddLine(ImVec2(tx, origin.y), ImVec2(tx, origin.y + avail.y), uiCol(theme::kAccentSoft), 2);
    dl->AddTriangleFilled(ImVec2(tx - 6, origin.y), ImVec2(tx + 6, origin.y), ImVec2(tx, origin.y + 8), uiCol(theme::kAccentSoft));
    dl->PopClipRect();

    // ---- Key interaction ----
    auto beginDrag = [&](bool duplicate) {
        dragStartFrame = xToFrame(io.MousePos.x);
        dragOrig.clear();
        dupOrig.clear();
        dupKeys = duplicate;
        if (dopeOffset) { // Offset: the selected keys and every later key in the visible timelines move together
            float from = 1e9f;
            for (auto& k : selKeys) from = std::min(from, an->timelines[k.timeline].keys[k.key].time);
            for (int ti2 : rows) {
                const Timeline& tl2 = an->timelines[ti2];
                for (size_t k = 0; k < tl2.keys.size(); k++)
                    if (tl2.keys[k].time >= from - 1e-4f) dragOrig.push_back({KeyRef{ti2, (int)k}, tl2.keys[k].time});
            }
        } else {
            for (auto& k : selKeys) dragOrig.push_back({k, an->timelines[k.timeline].keys[k.key].time});
        }
        if (duplicate) for (auto& k : selKeys) dupOrig.push_back({k.timeline, an->timelines[k.timeline].keys[k.key]});
        doc.beginEdit(duplicate ? "Duplicate keys" : "Move keys");
    };
    if (canvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        bool add = io.KeyCtrl || io.KeyShift;
        if (hoverEdge) { // scale the selected keys' timing about the opposite edge
            dragMode = DragScale;
            scalePivot = hoverEdge == 1 ? selMax : selMin;
            scaleOld = hoverEdge == 1 ? selMin : selMax;
            dragOrig.clear();
            for (auto& k : selKeys) dragOrig.push_back({k, an->timelines[k.timeline].keys[k.key].time});
            dupKeys = false;
            doc.beginEdit("Scale keys");
        } else if (hitKey >= 0 && doubleClicked()) { // double-click deletes a key
            doc.checkpoint("Delete key");
            an = doc.currentAnimation();
            Timeline& tl = an->timelines[hitTimeline];
            tl.keys.erase(tl.keys.begin() + hitKey);
            if (tl.keys.empty()) an->timelines.erase(an->timelines.begin() + hitTimeline);
            selKeys.clear();
        } else if (hitKey >= 0 || !hitGroup.empty()) {
            std::vector<KeyRef> refs = hitKey >= 0 ? std::vector<KeyRef>{{hitTimeline, hitKey}} : keysAt(hitGroup, hitGroupTime);
            float t = an->timelines[refs[0].timeline].keys[refs[0].key].time;
            bool already = true;
            for (auto& r : refs) if (std::find(selKeys.begin(), selKeys.end(), r) == selKeys.end()) already = false;
            if (io.KeyCtrl && !io.KeyShift) {
                // Ctrl on a key: a click toggles it, a drag starts a box that adds to the selection (decided on release).
                boxSel = true; boxFromKey = true; boxAdditive = true;
                boxRefs = refs;
                boxStart = io.MousePos;
            } else {
                if (io.KeyShift && !io.KeyCtrl) { for (auto& r : refs) if (std::find(selKeys.begin(), selKeys.end(), r) == selKeys.end()) selKeys.push_back(r); }
                else if (!already) selKeys = refs;
                if (gPrefs.dopeJumpKey) { doc.playing = false; doc.setTime(t); }
                dragMode = DragMove;
                beginDrag(io.KeyCtrl && io.KeyShift); // Ctrl+Shift at the start of a drag duplicates the keys
                (void)add;
            }
        } else if (!justBoxed()) {
            if (!add) selKeys.clear();
            boxSel = true; boxFromKey = false; boxAdditive = add;
            boxStart = io.MousePos;
        }
        boxButton = ImGuiMouseButton_Left;
    }
    if (!gPrefs.middlePans && canvasHovered && dragMode == DragNone && !boxSel && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) { // Settings > Behavior: it draws a box
        if (!io.KeyCtrl && !io.KeyShift) selKeys.clear();
        boxSel = true; boxFromKey = false; boxAdditive = io.KeyCtrl || io.KeyShift;
        boxButton = ImGuiMouseButton_Middle;
        boxStart = io.MousePos;
    }

    // Moving and scaling.
    if (dragMode != DragNone) {
        bool snap = !io.KeyShift;
        if (dragMode == DragMove) {
            float df = xToFrame(io.MousePos.x) - dragStartFrame;
            if (snap) df = std::round(df);
            float minT = 1e9f;
            for (auto& [k, t] : dragOrig) minT = std::min(minT, t);
            if (minT + df / fps < 0) df = -minT * fps;
            for (auto& [k, t] : dragOrig) {
                Key& key = an->timelines[k.timeline].keys[k.key];
                float nt = t + df / fps, shift = nt - key.time;
                key.time = nt;
                for (size_t b = 0; b < key.bezier.size(); b += 2) key.bezier[b] += shift;
            }
            if (std::fabs(df) > 1e-6f) doc.dirty = true;
        } else {
            float edge = xToFrame(io.MousePos.x) / fps;
            if (snap) edge = std::round(edge * fps) / fps;
            float den = scaleOld - scalePivot;
            float f = std::fabs(den) > 1e-6f ? (edge - scalePivot) / den : 1;
            for (auto& [k, t] : dragOrig) {
                Key& key = an->timelines[k.timeline].keys[k.key];
                float nt = scalePivot + (t - scalePivot) * f;
                if (snap) nt = std::round(nt * fps) / fps;
                nt = std::max(0.0f, nt);
                float shift = nt - key.time;
                key.time = nt;
                for (size_t b = 0; b < key.bezier.size(); b += 2) key.bezier[b] += shift;
            }
            doc.dirty = true;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            bool moved = false;
            for (auto& [k, t] : dragOrig) if (std::fabs(an->timelines[k.timeline].keys[k.key].time - t) > 1e-6f) moved = true;
            // Remember which keys were selected, by (timeline, time), to re-select them after the re-sort.
            std::vector<std::pair<int, float>> keep;
            for (auto& k : selKeys) keep.push_back({k.timeline, an->timelines[k.timeline].keys[k.key].time});
            std::set<int> touched;
            for (auto& [k, t] : dragOrig) touched.insert(k.timeline);
            if (dupKeys && moved) // the originals stay where they were
                for (auto& [ti, key] : dupOrig) an->timelines[ti].keys.push_back(key);
            for (int ti : touched) {
                Timeline& tl = an->timelines[ti];
                std::vector<bool> isMoved(tl.keys.size(), false);
                for (auto& [k, t] : dragOrig) if (k.timeline == ti && k.key < (int)isMoved.size()) isMoved[k.key] = true;
                std::vector<std::pair<Key, bool>> ks;
                for (size_t i = 0; i < tl.keys.size(); i++) ks.push_back({tl.keys[i], i < isMoved.size() ? isMoved[i] : false});
                std::stable_sort(ks.begin(), ks.end(), [](auto& a, auto& b) { return a.first.time < b.first.time; });
                std::vector<Key> out;
                for (auto& [k, m] : ks) {
                    if (!out.empty() && std::fabs(out.back().time - k.time) < 1e-4f) { if (m) out.back() = k; continue; }
                    out.push_back(k);
                }
                tl.keys = out;
            }
            selKeys.clear();
            for (auto& [ti, t] : keep) {
                const Timeline& tl = an->timelines[ti];
                for (size_t k = 0; k < tl.keys.size(); k++)
                    if (std::fabs(tl.keys[k].time - t) < 1e-4f) { KeyRef r{ti, (int)k}; if (std::find(selKeys.begin(), selKeys.end(), r) == selKeys.end()) selKeys.push_back(r); }
            }
            dragMode = DragNone;
            dupKeys = false;
            if (moved) doc.commitEdit(); else doc.cancelEdit();
        }
    }

    // Box selection: drag in empty space; Ctrl-drag also starts on a key; Ctrl adds more boxes.
    if (boxSel) {
        ImVec2 a = boxStart, b = io.MousePos;
        bool dragged = std::fabs(a.x - b.x) >= 4 || std::fabs(a.y - b.y) >= 4;
        if (dragged) dl->AddRect(ImVec2(std::min(a.x, b.x), std::min(a.y, b.y)), ImVec2(std::max(a.x, b.x), std::max(a.y, b.y)), uiCol(theme::kAccentSoft));
        if (!ImGui::IsMouseDown(boxButton)) {
            boxSel = false;
            if (dragged) boxDone = ImGui::GetTime();
            float x0 = std::min(a.x, b.x), x1 = std::max(a.x, b.x), y0 = std::min(a.y, b.y), y1 = std::max(a.y, b.y);
            if (boxFromKey && !dragged) { // a Ctrl-click: toggle that key (or all the keys under a header key)
                for (auto& r : boxRefs) {
                    auto it = std::find(selKeys.begin(), selKeys.end(), r);
                    if (it == selKeys.end()) selKeys.push_back(r); else selKeys.erase(it);
                }
            } else {
                float ry = origin.y + rulerH - tlRowScroll;
                for (const DRow& e : layout) {
                    if (e.kind == 2) {
                        const Timeline& tl = an->timelines[e.ti];
                        float cy = ry + rowH / 2;
                        for (size_t k = 0; k < tl.keys.size(); k++) {
                            float x = frameToX(tl.keys[k].time * fps);
                            if (x >= x0 && x <= x1 && cy >= y0 && cy <= y1 && std::find(selKeys.begin(), selKeys.end(), KeyRef{e.ti, (int)k}) == selKeys.end())
                                selKeys.push_back({e.ti, (int)k});
                        }
                    } else if (dragged) { // a box over a header or overview row takes the keys it stands for
                        float cy = ry + rowH / 2;
                        if (cy >= y0 && cy <= y1)
                            for (int gt : groupTimelines[e.key]) {
                                const Timeline& tl = an->timelines[gt];
                                for (size_t k = 0; k < tl.keys.size(); k++) {
                                    float x = frameToX(tl.keys[k].time * fps);
                                    if (x >= x0 && x <= x1 && std::find(selKeys.begin(), selKeys.end(), KeyRef{gt, (int)k}) == selKeys.end())
                                        selKeys.push_back({gt, (int)k});
                                }
                            }
                    }
                    ry += rowH;
                }
                if (!dragged && gPrefs.dopeJumpFrame && boxButton == ImGuiMouseButton_Left) { doc.playing = false; doc.setTime(std::max(0.0f, std::round(xToFrame(a.x))) / fps); }
            }
            boxFromKey = false;
        }
    }

    // Pan with a right-drag (frames and rows); a right-click that does not move opens the key menu.
    if (canvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        panning = true; panMoved = false; panStart = io.MousePos;
        if (hitKey >= 0 && std::find(selKeys.begin(), selKeys.end(), KeyRef{hitTimeline, hitKey}) == selKeys.end()) selKeys = {{hitTimeline, hitKey}};
    }
    if (panning) {
        if (std::fabs(io.MousePos.x - panStart.x) + std::fabs(io.MousePos.y - panStart.y) > 4) panMoved = true;
        if (panMoved) {
            tlScroll = std::max(0.0f, tlScroll - io.MouseDelta.x / tlZoom);
            tlRowScroll = std::max(0.0f, tlRowScroll - io.MouseDelta.y);
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            panning = false;
            if (!panMoved) ImGui::OpenPopup("##keyctx");
        }
    }
    if (MenuStyle roomy; ImGui::BeginPopup("##keyctx")) {
        bool any = !selKeys.empty();
        auto applyCurve = [&](CurveType t, float a, float b, bool flat) {
            doc.checkpoint("Curve");
            an = doc.currentAnimation();
            for (auto& k : selKeys) setCurve(an->timelines[k.timeline], k.key, t, a, b, flat);
        };
        if (ImGui::MenuItem(tr("Linear"), nullptr, false, any)) applyCurve(CurveType::Linear, 0, 0, false);
        if (ImGui::MenuItem(tr("Stepped"), nullptr, false, any)) applyCurve(CurveType::Stepped, 0, 0, false);
        if (ImGui::MenuItem(tr("Ease In-Out (Bezier)"), nullptr, false, any)) applyCurve(CurveType::Bezier, 1.0f / 3, 2.0f / 3, true);
        if (ImGui::MenuItem(tr("Ease Out"), nullptr, false, any)) applyCurve(CurveType::Bezier, 0.25f, 0.6f, false);
        if (ImGui::MenuItem(tr("Ease In"), nullptr, false, any)) applyCurve(CurveType::Bezier, 0.4f, 0.75f, false);
        if (ImGui::BeginMenu(tr("Ease presets"), any)) {
            for (const EasePreset& e : builtInEases())
                if (ImGui::MenuItem(tr(e.name.c_str()))) applyEaseToSelection(e);
            if (!userEases.empty()) ImGui::Separator();
            for (const EasePreset& e : userEases)
                if (ImGui::MenuItem(e.name.c_str())) applyEaseToSelection(e);
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem(tr("Copy"), "Ctrl+C", false, any)) copySelectedKeys(*this, an);
        if (ImGui::MenuItem(tr("Paste at current frame"), "Ctrl+V", false, !keyClipboard.empty())) pasteKeys(*this, fps);
        if (ImGui::MenuItem(tr("Delete"), "Del", false, any)) {
            doc.checkpoint("Delete keys");
            an = doc.currentAnimation();
            std::sort(selKeys.begin(), selKeys.end(), [](const KeyRef& a, const KeyRef& b) { return a.timeline != b.timeline ? a.timeline > b.timeline : a.key > b.key; });
            for (auto& k : selKeys) an->timelines[k.timeline].keys.erase(an->timelines[k.timeline].keys.begin() + k.key);
            an->timelines.erase(std::remove_if(an->timelines.begin(), an->timelines.end(), [](const Timeline& t) { return t.keys.empty(); }), an->timelines.end());
            selKeys.clear();
        }
        ImGui::EndPopup();
    }
    // Keyboard: Ctrl+C / Ctrl+V, Ctrl+A (the keys of the selected rows, then every key shown).
    if (ImGui::IsWindowFocused() && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C) && !selKeys.empty()) {
        copySelectedKeys(*this, an);
        setStatus(std::to_string(keyClipboard.size()) + " keys copied");
    }
    if (ImGui::IsWindowFocused() && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V) && !keyClipboard.empty()) {
        pasteKeys(*this, fps);
        selKeys.clear();
    }
    if (ImGui::IsWindowFocused()) dopesheetFocused = true; // so the global Ctrl+A (select all bones and slots) stays out of the way
    if (ImGui::IsWindowFocused() && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A)) {
        std::set<int> rowSet;
        for (auto& k : selKeys) rowSet.insert(k.timeline);
        auto selectRows = [&](const std::vector<int>& tls) {
            selKeys.clear();
            for (int ti : tls) for (size_t k = 0; k < an->timelines[ti].keys.size(); k++) selKeys.push_back({ti, (int)k});
        };
        size_t inRows = 0;
        for (int ti : rowSet) inRows += an->timelines[ti].keys.size();
        if (!rowSet.empty() && selKeys.size() < inRows) selectRows(std::vector<int>(rowSet.begin(), rowSet.end())); // all keys of the selected rows
        else selectRows(rows); // pressed again: every key shown
    }

    // Zoom (Ctrl+wheel) and scroll (wheel).
    bool overRuler = ImGui::IsWindowHovered() && io.MousePos.x >= canvasX && io.MousePos.x < canvasX + canvasW && io.MousePos.y >= origin.y && io.MousePos.y < origin.y + rulerH;
    if ((canvasHovered || overRuler) && io.MouseWheel != 0) // over the numbers it zooms the frames too; Shift+wheel: frames, wheel: rows
        timelineWheel(false, io.KeyCtrl || overRuler, !io.KeyShift, rowH * 2);
    if ((canvasHovered || overRuler) && io.MouseWheelH != 0) tlScroll -= io.MouseWheelH * 40 * uiScale / tlZoom; // a touchpad or a tilting wheel
    stepTimeline(false, canvasX);
    if (gPrefs.middlePans && canvasHovered && ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
        tlScroll -= io.MouseDelta.x / tlZoom;
        tlRowScroll = std::max(0.0f, tlRowScroll - io.MouseDelta.y);
    }
    tlScroll = std::max(0.0f, tlScroll);
    (void)labelHovered;
    // Keep selected keys valid after edits elsewhere.
    selKeys.erase(std::remove_if(selKeys.begin(), selKeys.end(), [&](const KeyRef& k) {
        return k.timeline >= (int)an->timelines.size() || k.key >= (int)an->timelines[k.timeline].keys.size(); }), selKeys.end());
    // Scroll bars: long animations scroll across frames, and long key lists scroll down the rows.
    const float hBarH = 22 * uiScale, vBarW = 12 * uiScale;
    float lastKeyFrame = 0;
    for (int ti : rows)
        for (auto& k : an->timelines[ti].keys) lastKeyFrame = std::max(lastKeyFrame, k.time * fps);
    float trackW = canvasW - vBarW;
    float totalFrames = std::max(durFrames, lastKeyFrame) + 30;
    float visFrames = trackW / tlZoom;
    float maxScroll = std::max(0.0f, totalFrames - visFrames);
    float thumbW = trackW * clampf(visFrames / totalFrames, 0.05f, 1.0f);
    float hy = origin.y + avail.y - hBarH;
    ImGui::SetCursorScreenPos(ImVec2(canvasX, hy));
    ImGui::InvisibleButton("##dsHBar", ImVec2(trackW, hBarH));
    static float grabX = 0;
    {
        float curX = canvasX + (maxScroll > 0 ? std::min(tlScroll / maxScroll, 1.0f) : 0) * (trackW - thumbW);
        if (ImGui::IsItemActivated()) grabX = (io.MousePos.x >= curX && io.MousePos.x <= curX + thumbW) ? io.MousePos.x - curX : thumbW / 2; // grab where you hold it
        if (ImGui::IsItemActive() && trackW - thumbW > 0) tlScroll = clampf((io.MousePos.x - grabX - canvasX) / (trackW - thumbW), 0, 1) * maxScroll;
    }
    float thumbX = canvasX + (maxScroll > 0 ? std::min(tlScroll / maxScroll, 1.0f) : 0) * (trackW - thumbW);
    {
        const float th = 7 * uiScale, ty = hy + (hBarH - th) / 2; // a slim bar
        bool lit = ImGui::IsItemActive() || ImGui::IsItemHovered();
        dl->AddRectFilled(ImVec2(canvasX, ty), ImVec2(canvasX + trackW, ty + th), uiG(theme::hex(theme::kField)), th / 2);
        dl->AddRectFilled(ImVec2(thumbX, ty), ImVec2(thumbX + thumbW, ty + th), uiG(theme::hex(lit ? theme::kStroke : theme::kBorder)), th / 2);
    }

    // Zoom in the bottom-left corner: H for the frames, V for the row height.
    {
        const float u = uiScale, by = hy;
        dl->AddRectFilled(ImVec2(origin.x, by), ImVec2(canvasX, by + hBarH), uiG(theme::hex(theme::kPanel)));
        auto slider = [&](const char* id, const char* name, float x, float w, float t, auto&& apply, const char* tip) {
            dl->AddText(ImVec2(x, by + (hBarH - ImGui::GetTextLineHeight()) / 2), uiDimTextColor(), name);
            float sx = x + 14 * u, sw = w - 14 * u, cy = by + hBarH / 2;
            ImGui::SetCursorScreenPos(ImVec2(sx, by));
            ImGui::InvisibleButton(id, ImVec2(sw, hBarH));
            if (ImGui::IsItemActive()) apply(clampf((io.MousePos.x - sx - 5 * u) / (sw - 10 * u), 0, 1));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
            float kx = sx + 5 * u + clampf(t, 0, 1) * (sw - 10 * u);
            dl->AddLine(ImVec2(sx + 5 * u, cy), ImVec2(sx + sw - 5 * u, cy), uiG(theme::hex(theme::kBorder)), 2 * u);
            dl->AddLine(ImVec2(sx + 5 * u, cy), ImVec2(kx, cy), theme::hex(theme::kSelectedBg), 2 * u);
            drawKnob(dl, ImVec2(kx, cy), 5 * u, ImGui::IsItemActive());
        };
        const float lo = 0, hi = std::log(80.0f);
        float sliderW = (labelW - 34 * u) / 2;
        slider("##dsZoomH", "H", origin.x + 6 * u, sliderW, (std::log(tlZoom) - lo) / (hi - lo), [&](float t) {
            float cf = tlScroll + canvasW / tlZoom * 0.5f;
            tlZoom = clampf(std::exp(lo + t * (hi - lo)), 1, 80);
            tlScroll = std::max(0.0f, cf - canvasW / tlZoom * 0.5f);
        }, "Zoom the frames (Ctrl+wheel)");
        slider("##dsZoomV", "V", origin.x + 6 * u + sliderW + 4 * u, sliderW, (dopeRowHeight - 14) / 46.0f, [&](float t) {
            dopeRowHeight = 14 + (int)std::round(t * 46);
        }, "Zoom the rows: their height");
        ImGui::SetCursorScreenPos(ImVec2(canvasX - 24 * u, by + 1));
        if (iconOnlyButton("##dsFit", Icon::Fit, false, hBarH - 2, "Fit the whole animation in view")) {
            tlScroll = 0;
            tlZoom = clampf((canvasW - 30 * u) / std::max(1.0f, durFrames + 2), 1, 80);
        }
    }

    float contentH = layout.size() * rowH;
    float visH = avail.y - rulerH - hBarH;
    float maxRow = std::max(0.0f, contentH - visH);
    if (tlRowScroll >= maxRow && glideRows.left > 0) glideRows.left = 0; // at the end
    tlRowScroll = clampf(tlRowScroll, 0, maxRow);
    float thumbH = visH * clampf(visH / std::max(contentH, 1.0f), 0.05f, 1.0f);
    float vy = origin.y + rulerH;
    float vx = canvasX + trackW;
    ImGui::SetCursorScreenPos(ImVec2(vx, vy));
    ImGui::InvisibleButton("##dsVBar", ImVec2(vBarW, visH));
    if (ImGui::IsItemActive() && visH - thumbH > 0) tlRowScroll = clampf((io.MousePos.y - vy - thumbH / 2) / (visH - thumbH), 0, 1) * maxRow;
    float thumbY = vy + (maxRow > 0 ? tlRowScroll / maxRow : 0) * (visH - thumbH);
    dl->AddRectFilled(ImVec2(vx, vy), ImVec2(vx + vBarW, vy + visH), uiG(theme::hex(theme::kField)));
    dl->AddRectFilled(ImVec2(vx + 2, thumbY), ImVec2(vx + vBarW - 2, thumbY + thumbH), uiG(theme::hex(theme::kBorder)), 4);

    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + avail.y - 1));
    ImGui::Dummy(ImVec2(1, 1));
    ImGui::End();
}

void Editor::graphView() {
    minPanelSize(uiScale);
    ImGui::Begin(trWindow("Graph"), &showGraph);
    Animation* an = doc.mode == Mode::Animate ? doc.currentAnimation() : nullptr;
    if (!an) {
        ImGui::TextDisabled(tr("The graph shows animation curves in Animate mode."));
        ImGui::End();
        return;
    }
    float fps = doc.data.fps;
    // Which timelines: those with selected keys, else visible ones (curve timelines only).
    std::vector<int> tls;
    for (auto& k : selKeys) if (std::find(tls.begin(), tls.end(), k.timeline) == tls.end()) tls.push_back(k.timeline);
    if (tls.empty()) tls = visibleTimelines();
    tls.erase(std::remove_if(tls.begin(), tls.end(), [&](int t) { return t >= (int)an->timelines.size() || timelineValueCount(an->timelines[t].type) == 0; }), tls.end());

    selKeys.erase(std::remove_if(selKeys.begin(), selKeys.end(), [&](const KeyRef& k) { // the dopesheet may not be open to do this
        return k.timeline >= (int)an->timelines.size() || k.key >= (int)an->timelines[k.timeline].keys.size(); }), selKeys.end());
    // Curve presets for selected keys.
    static std::vector<int> hiddenCh; // ti * 8 + channel
    auto isHidden = [&](int ti, int v) { return std::find(hiddenCh.begin(), hiddenCh.end(), ti * 8 + v) != hiddenCh.end(); };
    auto preset = [&](const char* id, Icon ic, const char* tip, CurveType t, float a, float b, bool flat) {
        ImGui::BeginDisabled(selKeys.empty());
        if (iconOnlyButton(id, ic, false, 24 * uiScale, tip)) {
            doc.checkpoint("Curve");
            an = doc.currentAnimation();
            for (auto& k : selKeys) setCurve(an->timelines[k.timeline], k.key, t, a, b, flat);
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0, 2 * uiScale);
    };
    preset("##glin", Icon::CurveLinear, "Linear curve for the selected keys", CurveType::Linear, 0, 0, false);
    preset("##gbez", Icon::CurveBezier, "Bezier curve for the selected keys", CurveType::Bezier, 1.0f / 3, 2.0f / 3, true);
    preset("##gstep", Icon::CurveStepped, "Stepped curve for the selected keys", CurveType::Stepped, 0, 0, false);
    ImGui::SameLine(0, 8 * uiScale);
    auto ease = [&](const char* l, float a, float b) {
        ImGui::BeginDisabled(selKeys.empty());
        if (ImGui::SmallButton(l)) {
            doc.checkpoint("Curve");
            an = doc.currentAnimation();
            for (auto& k : selKeys) setCurve(an->timelines[k.timeline], k.key, CurveType::Bezier, a, b, false);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
    };
    ease("Ease In", 0.4f, 0.75f);
    ease("Ease Out", 0.25f, 0.6f);
    ImGui::SameLine(0, 8 * uiScale);
    if (iconOnlyButton("##gframe", Icon::Fit, false, 24 * uiScale, "Frame: fit the whole animation in the view")) {
        tlScroll = 0;
        tlZoom = clampf((ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX()) * 0.6f / std::max(1.0f, an->duration() * fps), 1, 80);
    }
    ImGui::SameLine(0, 8 * uiScale);
    timelineZoomControls(*this, true);
    ImGui::NewLine();
    if (tls.empty()) { ImGui::TextDisabled(tr("No curve timelines for the selection.")); ImGui::End(); return; }

    // Channel list on the left: one row per curve with a visibility dot, as in Spine.
    const float listW = 150 * uiScale;
    ImGui::BeginChild("##glist", ImVec2(listW, 0), true);
    for (int ti : tls) {
        const Timeline& tl = an->timelines[ti];
        ImGui::TextUnformatted(timelineLabel(doc.data, tl).c_str());
        int vc = timelineValueCount(tl.type);
        static const char* names2[] = {"X", "Y"};
        static const char* names4[] = {"R", "G", "B", "A"};
        for (int v = 0; v < vc; v++) {
            ImGui::PushID(ti * 8 + v);
            bool hid = isHidden(ti, v);
            ImVec2 p = ImGui::GetCursorScreenPos();
            const float h = std::max(ImGui::GetTextLineHeight() + 2, dopeRowHeight * uiScale - ImGui::GetStyle().ItemSpacing.y) - 2; // Row height, as in the dopesheet
            ImGui::InvisibleButton("##vis", ImVec2(listW - 16, h + 2));
            if (ImGui::IsItemClicked()) {
                if (hid) hiddenCh.erase(std::find(hiddenCh.begin(), hiddenCh.end(), ti * 8 + v));
                else hiddenCh.push_back(ti * 8 + v);
            }
            ImU32 col = vc == 1 ? keyColor(tl.type) : IM_COL32(240, 90, 90, 255);
            static const ImU32 cc[7] = {IM_COL32(240, 90, 90, 255), IM_COL32(90, 220, 90, 255), IM_COL32(90, 150, 255, 255), IM_COL32(220, 220, 220, 255),
                                        IM_COL32(240, 170, 60, 255), IM_COL32(200, 120, 255, 255), IM_COL32(120, 230, 230, 255)};
            if (vc != 1) col = cc[v % 7];
            ImDrawList* ldl = ImGui::GetWindowDrawList();
            ImVec2 c(p.x + 8, p.y + h * 0.5f + 1);
            if (hid) ldl->AddCircle(c, 4, col); else ldl->AddCircleFilled(c, 4, col);
            const char* nm = vc == 2 ? names2[v] : vc == 4 ? names4[v] : "";
            ldl->AddText(ImVec2(p.x + 20, p.y + 1 + (h - ImGui::GetTextLineHeight()) / 2), hid ? theme::hex(theme::kTextDisabled) : uiTextColor(), nm[0] ? nm : "Value");
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::SameLine(0, 0);

    ImVec2 origin = ImGui::GetCursorScreenPos();
    ImVec2 size = ImGui::GetContentRegionAvail();
    if (size.x < 50 || size.y < 50) { ImGui::End(); return; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), uiG(theme::hex(theme::kAppBg)));
    // Value range across shown channels.
    float vmin = 1e30f, vmax = -1e30f, tmax = std::max(an->duration(), 1.0f / fps);
    for (int ti : tls) {
        const Timeline& tl = an->timelines[ti];
        int vc = timelineValueCount(tl.type);
        for (int s = 0; s <= 200; s++)
            for (int v = 0; v < vc; v++) {
                float val = timelineValue(tl, v, tmax * s / 200);
                vmin = std::min(vmin, val); vmax = std::max(vmax, val);
            }
        for (auto& k : tl.keys) for (size_t b = 1; b < k.bezier.size(); b += 2) { vmin = std::min(vmin, k.bezier[b]); vmax = std::max(vmax, k.bezier[b]); }
    }
    if (vmax - vmin < 1e-3f) { vmin -= 1; vmax += 1; }
    float pad = (vmax - vmin) * 0.1f;
    vmin -= pad; vmax += pad;
    static bool holdRange = false; // while keys are dragged the view stays as it was: refitting it under the mouse would change the values again
    static float heldMin = 0, heldMax = 1;
    if (holdRange) { vmin = heldMin; vmax = heldMax; }
    heldMin = vmin; heldMax = vmax;
    { // vertical zoom and pan of the value range
        float mid = (vmin + vmax) * 0.5f + graphPanY, half = (vmax - vmin) * 0.5f / graphZoomY;
        vmin = mid - half; vmax = mid + half;
    }
    auto X = [&](float t) { return origin.x + 10 + (t * fps - tlScroll) * tlZoom; };
    auto Y = [&](float v) { return origin.y + size.y - 10 - (v - vmin) / (vmax - vmin) * (size.y - 20); };
    auto Tinv = [&](float x) { return ((x - origin.x - 10) / tlZoom + tlScroll) / fps; };
    auto Vinv = [&](float y) { return vmin + (origin.y + size.y - 10 - y) / (size.y - 20) * (vmax - vmin); };
    dl->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
    if (vmin < 0 && vmax > 0) dl->AddLine(ImVec2(origin.x, Y(0)), ImVec2(origin.x + size.x, Y(0)), uiG(theme::hex(theme::kBorder)));
    dl->AddLine(ImVec2(X(doc.time), origin.y), ImVec2(X(doc.time), origin.y + size.y), uiCol(theme::kAccentSoft), 2);
    char lbl[32];
    // Value axis on the right: grid lines with labels.
    for (int g = 0; g <= 5; g++) {
        float val = vmin + (vmax - vmin) * g / 5;
        dl->AddLine(ImVec2(origin.x, Y(val)), ImVec2(origin.x + size.x, Y(val)), uiG(theme::hex(theme::kPanel)));
        std::snprintf(lbl, sizeof lbl, "%.1f", val);
        dl->AddText(ImVec2(origin.x + size.x - 48, Y(val) - 14), uiG(theme::hex(theme::kTextDisabled)), lbl);
    }
    // Frame ruler along the top.
    const int fStep = tickSteps(tlZoom, fps, gPrefs.fewerTicks != 0, uiScale).label;
    dl->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + 16), uiG(theme::hex(theme::kPanel)));
    for (int f = (int)(std::floor(tlScroll / fStep)) * fStep; X(f / fps) < origin.x + size.x; f += fStep) {
        if (f < 0) continue;
        float x = X(f / fps);
        dl->AddLine(ImVec2(x, origin.y + 10), ImVec2(x, origin.y + size.y), uiG(theme::hex(theme::kPanel)));
        std::snprintf(lbl, sizeof lbl, "%d", f);
        dl->AddText(ImVec2(x + 2, origin.y), uiG(theme::hex(theme::kTextSecondary)), lbl);
    }
    for (int ti : tls)
        for (auto& k : an->timelines[ti].keys) {
            float x = X(k.time);
            dl->AddTriangleFilled(ImVec2(x - 3, origin.y + 16), ImVec2(x + 3, origin.y + 16), ImVec2(x, origin.y + 11), IM_COL32(240, 150, 40, 255));
        }
    static const ImU32 chanCol[7] = {IM_COL32(240, 90, 90, 255), IM_COL32(90, 220, 90, 255), IM_COL32(90, 150, 255, 255), IM_COL32(220, 220, 220, 255),
                                     IM_COL32(240, 170, 60, 255), IM_COL32(200, 120, 255, 255), IM_COL32(120, 230, 230, 255)};
    ImGuiIO& io = ImGui::GetIO();
    static int dragTl = -1, dragKey = -1, dragHandle = -1, dragVal = -1; // handle 0/1 = bezier handles, 2 = key value
    static ImVec2 dragMouse;
    static float dragStartValue = 0;
    if (!graphDrag) dragTl = -1; // the graph was closed in the middle of a drag
    bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(origin, ImVec2(origin.x + size.x, origin.y + size.y));
    for (int ti : tls) {
        Timeline& tl = an->timelines[ti];
        int vc = timelineValueCount(tl.type);
        for (int v = 0; v < vc; v++) {
            if (isHidden(ti, v)) continue;
            ImU32 col = vc == 1 ? keyColor(tl.type) : chanCol[v % 7];
            float t0 = tl.keys.front().time, t1 = tl.keys.back().time;
            ImVec2 prev;
            int N = std::max(2, (int)((X(t1) - X(t0)) / 3));
            for (int s = 0; s <= N; s++) {
                float t = t0 + (t1 - t0) * s / N;
                ImVec2 p(X(t), Y(timelineValue(tl, v, t)));
                if (s) dl->AddLine(prev, p, col, 1.5f);
                prev = p;
            }
            for (size_t k = 0; k < tl.keys.size(); k++) {
                Key& key = tl.keys[k];
                ImVec2 kp(X(key.time), Y(key.v[v]));
                bool sel = std::find(selKeys.begin(), selKeys.end(), KeyRef{ti, (int)k}) != selKeys.end();
                if (key.curve == CurveType::Bezier && k + 1 < tl.keys.size() && (int)key.bezier.size() >= v * 4 + 4 && sel) {
                    ImVec2 h1(X(key.bezier[v * 4]), Y(key.bezier[v * 4 + 1])), h2(X(key.bezier[v * 4 + 2]), Y(key.bezier[v * 4 + 3]));
                    ImVec2 np(X(tl.keys[k + 1].time), Y(tl.keys[k + 1].v[v]));
                    dl->AddLine(kp, h1, IM_COL32(200, 200, 200, 160));
                    dl->AddLine(np, h2, IM_COL32(200, 200, 200, 160));
                    dl->AddCircleFilled(h1, 4, IM_COL32(255, 255, 255, 255));
                    dl->AddCircleFilled(h2, 4, IM_COL32(255, 255, 255, 255));
                    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && dragTl < 0) {
                        if (std::hypot(io.MousePos.x - h1.x, io.MousePos.y - h1.y) < 6) { dragTl = ti; dragKey = (int)k; dragHandle = 0; dragVal = v; doc.beginEdit("Edit curve"); }
                        else if (std::hypot(io.MousePos.x - h2.x, io.MousePos.y - h2.y) < 6) { dragTl = ti; dragKey = (int)k; dragHandle = 1; dragVal = v; doc.beginEdit("Edit curve"); }
                    }
                }
                dl->AddCircleFilled(kp, sel ? 5.0f : 4.0f, sel ? IM_COL32(255, 255, 255, 255) : col);
                if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && dragTl < 0 && std::hypot(io.MousePos.x - kp.x, io.MousePos.y - kp.y) < 6) {
                    KeyRef r{ti, (int)k};
                    if (!io.KeyCtrl) selKeys = {r};
                    else if (std::find(selKeys.begin(), selKeys.end(), r) == selKeys.end()) selKeys.push_back(r);
                    dragTl = ti; dragKey = (int)k; dragHandle = 2; dragVal = v;
                    dragMouse = io.MousePos;
                    dragStartValue = key.v[v];
                    if (gPrefs.graphJumpKey) { doc.playing = false; doc.setTime(key.time); }
                    doc.beginEdit("Edit key value");
                }
            }
        }
    }
    if (dragTl >= 0 && dragTl < (int)an->timelines.size()) {
        Timeline& tl = an->timelines[dragTl];
        if (dragKey < (int)tl.keys.size()) {
            Key& key = tl.keys[dragKey];
            float t = Tinv(io.MousePos.x), v = Vinv(io.MousePos.y);
            // A click selects; only a real drag changes the value, by the mouse's relative motion.
            bool movedEnough = std::fabs(io.MousePos.y - dragMouse.y) > 2;
            if (dragHandle == 2) { // its curve handles go along; back at the start it has its old value again
                const float to = movedEnough ? dragStartValue + (v - Vinv(dragMouse.y)) : dragStartValue;
                if (to != key.v[dragVal]) shiftKeyValue(tl, dragKey, dragVal, to - key.v[dragVal]);
            }
            else if (dragKey + 1 < (int)tl.keys.size()) {
                // Handles stay within the segment in time so the curve remains a function of time.
                float a = key.time, b = tl.keys[dragKey + 1].time;
                key.bezier[dragVal * 4 + dragHandle * 2] = clampf(t, a, b);
                key.bezier[dragVal * 4 + dragHandle * 2 + 1] = v;
            }
            if (dragHandle != 2 || movedEnough) doc.dirty = true;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            if (dragHandle == 2 && std::fabs(io.MousePos.y - dragMouse.y) <= 2) doc.cancelEdit(); else doc.commitEdit();
            dragTl = -1;
        }
    }
    // Empty space: a drag moves the selected keys up and down (Drag to edit) or draws a box round keys; a click lets go of them.
    {
        enum { None, Pressed, Box, Edit };
        static int empty = None, button = ImGuiMouseButton_Left;
        if (empty == Edit && !graphDrag) empty = None;
        if (empty != None && !ImGui::IsMouseDown(button) && !ImGui::IsMouseReleased(button)) empty = None; // the graph was closed in the middle of a drag
        static ImVec2 start;
        static double boxDone = -1;
        static std::vector<std::pair<int, Timeline>> before; // the curves as they were when the edit began
        const bool middle = !gPrefs.middlePans && ImGui::IsMouseClicked(ImGuiMouseButton_Middle), add = io.KeyCtrl || io.KeyShift;
        const bool boxed = gPrefs.graphBoxPause && !selKeys.empty() && ImGui::GetTime() - boxDone < 0.6;
        if (empty == None && hovered && dragTl < 0 && (middle || (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !boxed)) && io.MousePos.y > origin.y + 16 * uiScale) {
            empty = Pressed;
            button = middle ? ImGuiMouseButton_Middle : ImGuiMouseButton_Left;
            start = io.MousePos;
        }
        const bool down = ImGui::IsMouseDown(button);
        if (empty == Pressed && down && std::hypot(io.MousePos.x - start.x, io.MousePos.y - start.y) > 4) {
            empty = gPrefs.graphDragEdit && button == ImGuiMouseButton_Left && !add && !selKeys.empty() ? Edit : Box;
            if (empty == Edit) {
                before.clear();
                for (const KeyRef& k : selKeys)
                    if (std::none_of(before.begin(), before.end(), [&](const auto& b) { return b.first == k.timeline; })) before.push_back({k.timeline, an->timelines[k.timeline]});
                doc.beginEdit("Edit key value");
            }
        }
        if (empty == Edit) {
            const float by = Vinv(io.MousePos.y) - Vinv(start.y);
            for (const auto& [ti, old] : before) {
                if (ti >= (int)an->timelines.size() || an->timelines[ti].keys.size() != old.keys.size()) continue;
                Timeline& tl = an->timelines[ti];
                tl.keys = old.keys;
                for (const KeyRef& k : selKeys)
                    if (k.timeline == ti)
                        for (int v = 0; v < timelineValueCount(tl.type); v++)
                            if (!isHidden(ti, v)) shiftKeyValue(tl, k.key, v, by);
            }
            doc.dirty = true;
            if (!down) { by != 0 ? doc.commitEdit() : doc.cancelEdit(); before.clear(); }
        }
        const ImVec2 a(std::min(start.x, io.MousePos.x), std::min(start.y, io.MousePos.y)), b(std::max(start.x, io.MousePos.x), std::max(start.y, io.MousePos.y));
        if (empty == Box && down) dl->AddRect(a, b, uiCol(theme::kAccentSoft));
        if (empty == Box && !down) {
            if (!add) selKeys.clear();
            for (int ti : tls)
                for (int k = 0; k < (int)an->timelines[ti].keys.size(); k++)
                    for (int v = 0; v < timelineValueCount(an->timelines[ti].type); v++) {
                        const Key& key = an->timelines[ti].keys[k];
                        const ImVec2 p(X(key.time), Y(key.v[v]));
                        if (isHidden(ti, v) || p.x < a.x || p.x > b.x || p.y < a.y || p.y > b.y) continue;
                        if (std::find(selKeys.begin(), selKeys.end(), KeyRef{ti, k}) == selKeys.end()) selKeys.push_back({ti, k});
                    }
            boxDone = ImGui::GetTime();
        }
        if (empty == Pressed && !down) {
            if (!add) selKeys.clear();
            if (gPrefs.graphJumpFrame && button == ImGuiMouseButton_Left) { doc.playing = false; doc.setTime(std::max(0.0f, std::round(Tinv(io.MousePos.x) * fps)) / fps); }
        }
        if (!down) empty = None;
        holdRange = (dragTl >= 0 || empty == Edit) && ImGui::IsAnyMouseDown();
        graphDrag = dragTl >= 0 || empty == Edit ? 2 : 0;
    }
    if (hovered && io.MouseWheel != 0 && io.KeyCtrl) timelineWheel(true, true, false, 0); // about the pointer
    if (hovered && io.MouseWheel != 0 && io.KeyAlt) graphZoomY = clampf(graphZoomY * std::pow(1.2f, io.MouseWheel), 0.2f, 40);
    // Pan the frames: Shift+wheel, or drag with the middle button.
    if (hovered && io.MouseWheel != 0 && io.KeyShift && !io.KeyCtrl) timelineWheel(true, false, false, 0);
    if (hovered && io.MouseWheelH != 0) tlScroll = std::max(0.0f, tlScroll - io.MouseWheelH * 40 * uiScale / tlZoom);
    stepTimeline(true, origin.x + 10);
    if (gPrefs.middlePans && hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
        tlScroll = std::max(0.0f, tlScroll - io.MouseDelta.x / tlZoom);
        graphPanY += io.MouseDelta.y * (vmax - vmin) / std::max(1.0f, size.y - 20); // and the values
    }
    dl->PopClipRect();
    // The playhead: a marker on the ruler, and the ruler itself is draggable to move the current frame (as in the
    // dopesheet).
    {
        float px = X(doc.time);
        if (px >= origin.x && px <= origin.x + size.x) {
            dl->AddTriangleFilled(ImVec2(px - 6, origin.y), ImVec2(px + 6, origin.y), ImVec2(px, origin.y + 12), uiCol(theme::kAccentSoft));
            dl->AddLine(ImVec2(px, origin.y + 12), ImVec2(px, origin.y + 16), uiCol(theme::kAccentSoft), 2);
        }
        ImGui::SetCursorScreenPos(origin);
        ImGui::InvisibleButton("##gruler", ImVec2(size.x, 16 * uiScale));
        if (ImGui::IsItemActive()) {
            doc.playing = false;
            doc.setTime(std::max(0.0f, std::round((io.MousePos.x - origin.x - 10) / tlZoom + tlScroll)) / fps);
        }
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(size);
    ImGui::End();
}

void Editor::previewView(float dt) {
    minPanelSize(uiScale);
    ImGui::Begin(trWindow("Preview"), &showPreview);
    SkeletonData& d = doc.data;
    if (previewSk.needsRebuild(d)) { previewSk.build(d); previewState = AnimationState(&d); if (previewAnim >= (int)d.animations.size()) previewAnim = -1; if (previewAnim >= 0) previewState.setAnimation(0, previewAnim, previewLoop); }
    previewState.data = &d;
    {
    // Each name stands before its control, the pairs a little apart; they wrap when the panel is narrow.
    const float itemW = std::min(170 * uiScale, ImGui::GetContentRegionAvail().x), inner = ImGui::GetStyle().ItemInnerSpacing.x;
    auto field = [&](const char* name, float width, bool first = false) {
        if (!first) { ImGui::SameLine(0, 16 * uiScale); if (ImGui::GetContentRegionAvail().x < ImGui::CalcTextSize(name).x + inner + width) ImGui::NewLine(); }
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", name);
        ImGui::SameLine(0, inner);
        ImGui::SetNextItemWidth(std::min(width, ImGui::GetContentRegionAvail().x));
    };
    field(tr("Animation"), itemW, true);
    if (ImGui::BeginCombo("##previewanim", previewAnim >= 0 && previewAnim < (int)d.animations.size() ? d.animations[previewAnim].name.c_str() : "(setup pose)")) {
        for (size_t i = 0; i < d.animations.size(); i++)
            if (ImGui::Selectable(d.animations[i].name.c_str(), (int)i == previewAnim)) {
                previewAnim = (int)i;
                previewState.defaultMix = previewMix;
                previewState.setAnimation(0, previewAnim, previewLoop);
            }
        ImGui::EndCombo();
    }
    field(tr("Mix"), itemW); sliderFloat("##previewmix", &previewMix, 0, 1);
    if (sliderHovered()) ImGui::SetTooltip("%s", tr("Seconds to blend from one animation into the next"));
    field(tr("Speed"), itemW); sliderFloat("##previewspeed", &previewSpeed, 0.1f, 2);
    sameLineIfFits(ImGui::GetFrameHeight() + ImGui::CalcTextSize(tr("Loop")).x + 8 * uiScale); ImGui::Checkbox(tr("Loop"), &previewLoop);
    previewSk.skin = doc.skin;
    previewState.timeScale = previewSpeed;
    previewState.update(dt);
    previewSk.setToSetupPose();
    previewState.apply(previewSk);
    }
    const ImVec2 travel = previewTravel(); // Root Motion > Preview travel: the character walks on (RootMotionWindow.cpp)
    previewSk.x = travel.x;
    previewSk.y = travel.y;
    previewSk.update(dt * previewSpeed);
    previewSk.updateWorldTransform(Physics::Update);
    ImVec2 size = ImGui::GetContentRegionAvail();
    if (size.x > 10 && size.y > 10) {
        gfx.ensureTarget(previewRT, (int)size.x, (int)size.y);
        float x0, y0, x1, y1;
        Skeleton setup(d);
        setup.updateWorldTransform(Physics::None);
        if (!setup.bounds(x0, y0, x1, y1)) { x0 = y0 = -100; x1 = y1 = 100; }
        float z = std::min(size.x / std::max(1.0f, x1 - x0), size.y / std::max(1.0f, y1 - y0)) * 0.8f;
        RenderOptions opt = renderOptions();
        opt.slotVisible = nullptr;
        const float pcx = (x0 + x1) / 2 + travel.x + previewCam.x, pcy = (y0 + y1) / 2 + travel.y + previewCam.y, pz = z * previewCam.zoom;
        gfx.begin(previewRT, pcx, pcy, pz, opt);
        gfx.drawSkeleton(previewSk, [this](const Attachment& a, int seq) { return doc.imagePathFor(a, seq); }, opt);
        gfx.end();
        ImGui::Image((ImTextureID)previewRT.srv, size);
        const ImVec2 imgAt = ImGui::GetItemRectMin();
        drawTravelGround(imgAt, size, pcx, pcy, pz);
        previewPanZoom(previewCam, imgAt, size, z);
    }
    ImGui::End();
}

} // namespace osteon
