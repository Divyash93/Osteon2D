// Root motion (Window > Root Motion): see how far an animation travels, make it play in place for a game, and
// preview the travel in the Preview view.
#include "Icons.h"
#include "App.h"
#include "RootMotion.h"
#include <algorithm>
#include <cmath>

namespace osteon {

namespace {

constexpr float kMoves = 0.01f; // less travel than this over a loop counts as in place

std::vector<int> animationsToChange(const Document& doc) {
    std::vector<int> out;
    for (const Sel& s : doc.selection)
        if (s.type == SelType::Animation && s.index >= 0 && s.index < (int)doc.data.animations.size()) out.push_back(s.index);
    if (doc.animation >= 0 && std::find(out.begin(), out.end(), doc.animation) == out.end()) out.insert(out.begin(), doc.animation);
    return out;
}

} // namespace

void Editor::rootMotionWindow() {
    ImGui::SetNextWindowSize(ImVec2(400 * uiScale, 0), ImGuiCond_FirstUseEver);
    minPanelSize(uiScale);
    if (!ImGui::Begin(trWindow("Root Motion"), &showRootMotion, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX()); // every text below wraps too
    ImGui::TextDisabled("%s", tr("For games: a walk or run that moves forward can play in place, and the game moves the character by the same amount."));
    const int ai = doc.animation;
    auto finish = [] { ImGui::PopTextWrapPos(); ImGui::End(); };
    if (ai < 0 || ai >= (int)doc.data.animations.size()) {
        ImGui::TextDisabled("%s", tr("Choose an animation first (Animate mode)."));
        finish();
        return;
    }
    const Animation& an = doc.data.animations[ai];
    Document::RootMotionSetting& s = doc.rootMotion[an.name];
    const Document::Extras before = doc.extras(); // after the line above made the entry
    const int bone = doc.rootMotionBone(ai);
    bool ch = false;
    ImGui::Text("%s %s", tr("Animation:"), an.name.c_str());

    // The bone: the default (first child of the root that moves) or any bone with translate keys.
    const int def = defaultRootMotionBone(doc.data, an);
    std::string label = bone >= 0 ? doc.data.bones[bone].name : std::string(tr("(none)"));
    if (s.bone.empty()) label += std::string(" ") + tr("(default)");
    ImGui::SetNextItemWidth(std::min(200 * uiScale, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(tr("Bone")).x - ImGui::GetStyle().ItemInnerSpacing.x));
    if (ImGui::BeginCombo(tr("Bone"), label.c_str())) {
        std::string defLabel = std::string(tr("Default")) + (def >= 0 ? ": " + doc.data.bones[def].name : std::string());
        if (ImGui::Selectable(defLabel.c_str(), s.bone.empty())) { s.bone.clear(); ch = true; }
        ImGui::Separator();
        for (int b = 0; b < (int)doc.data.bones.size(); b++) {
            const bool keyed = hasTranslateKeys(an, b);
            if (!keyed && b != 0) continue; // only bones that move (and the root)
            if (ImGui::Selectable(doc.data.bones[b].name.c_str(), !s.bone.empty() && b == bone)) { s.bone = doc.data.bones[b].name; ch = true; }
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("The bone that carries the whole body, usually hips or root. If the feet IK targets hang from the root, pick root."));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Axes"));
    ImGui::SameLine(); ch |= ImGui::Checkbox("X", &s.x);
    ImGui::SameLine(); ch |= ImGui::Checkbox("Y", &s.y);
    int mode = s.allMotion ? 1 : 0;
    if (ImGui::RadioButton(tr("Linear (keep bob)"), mode == 0)) { s.allMotion = false; ch = true; }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Takes out only the steady travel from start to end. The bob and the push of each step stay."));
    sameLineIfFits(ImGui::GetFrameHeight() + ImGui::CalcTextSize(tr("All motion")).x + 8 * uiScale);
    if (ImGui::RadioButton(tr("All motion"), mode == 1)) { s.allMotion = true; ch = true; }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Takes out every bit of motion on the chosen axes: the bone holds still there."));
    if (ch) extrasEdited("Root motion", before);

    // What it travels now.
    ImGui::Separator();
    const float duration = an.duration();
    float dx = 0, dy = 0;
    if (bone >= 0) rootMotionDistance(an, bone, duration, {s.x, s.y}, dx, dy);
    for (float* v : {&dx, &dy}) if (std::fabs(*v) < 0.05f) *v = 0; // never "-0.0"
    const float dist = std::sqrt(dx * dx + dy * dy);
    const bool inPlace = dist < kMoves;
    ImGui::Text("%s  X %.1f   Y %.1f", tr("Distance per loop:"), dx, dy);
    ImGui::Text("%s %.1f %s  (%.2f s)", tr("Speed:"), duration > 0 ? dist / duration : 0.0f, tr("units/second"), duration);
    if (inPlace && !s.removed.empty()) {
        float rx, ry;
        s.removed.sample(s.removed.duration, rx, ry);
        const float rd = std::sqrt(rx * rx + ry * ry);
        ImGui::TextColored(uiNote(ImVec4(0.5f, 0.9f, 0.5f, 1)), "%s %.1f (%.1f %s)", tr("In place. Travel taken out per loop:"), rd,
                           s.removed.duration > 0 ? rd / s.removed.duration : 0.0f, tr("units/second"));
    } else if (inPlace) ImGui::TextDisabled("%s", tr("This animation already plays in place."));

    const std::vector<int> targets = animationsToChange(doc);
    std::string makeLabel = tr("Make In Place");
    if (targets.size() > 1) makeLabel += " (" + std::to_string(targets.size()) + " " + tr("animations") + ")";
    ImGui::BeginDisabled(bone < 0 || (!s.x && !s.y));
    if (ImGui::Button(makeLabel.c_str())) {
        const int n = doc.makeRootMotionInPlace(targets);
        selKeys.clear();
        setStatus(n > 0 ? std::string(tr("In place:")) + " " + (n == 1 ? doc.data.animations[ai].name : std::to_string(n) + " " + tr("animations")) : std::string(tr("Nothing to take out: no travel on those axes.")));
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Takes the travel out of the bone's keys (this animation and the other selected animations). One undo step."));
    sameLineIfFits(ImGui::CalcTextSize(tr("Restore Travel")).x + 2 * ImGui::GetStyle().FramePadding.x);
    ImGui::BeginDisabled(!inPlace || s.removed.empty());
    if (ImGui::Button(tr("Restore Travel")) && doc.restoreRootMotion(ai)) { selKeys.clear(); setStatus(tr("Travel restored")); }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Puts back the travel Make In Place took out."));

    ImGui::Separator();
    if (ImGui::Checkbox(tr("Preview travel"), &rootMotionPreview) && rootMotionPreview) {
        // Play this animation in the Preview view, looping, so the character walks across the ground.
        showPreview = true;
        previewLoop = true;
        previewAnim = ai;
        previewState.setAnimation(0, ai, true);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("The Preview view moves the character forward by its travel over several loops, over a ground line with marks: feet that slide show up at once."));
    finish();
}

ImVec2 Editor::previewTravel() {
    if (!rootMotionPreview || previewState.tracks.empty() || !previewState.tracks[0]) return {0, 0};
    const AnimationState::Entry& e = *previewState.tracks[0];
    if (e.animation < 0 || e.animation >= (int)doc.data.animations.size()) return {0, 0};
    const Animation& an = doc.data.animations[e.animation];
    const float duration = an.duration();
    auto it = doc.rootMotion.find(an.name);
    const Document::RootMotionSetting s = it != doc.rootMotion.end() ? it->second : Document::RootMotionSetting();
    const int bone = doc.rootMotionBone(e.animation);
    const float t = e.loop ? e.trackTime : std::min(e.trackTime, duration);
    float dx = 0, dy = 0;
    if (bone >= 0) rootMotionDistance(an, bone, duration, {s.x, s.y}, dx, dy);
    if (std::sqrt(dx * dx + dy * dy) >= kMoves) {
        // It travels by itself: the bone moves inside each loop; add the loops already played.
        if (!e.loop || duration <= 0) return {0, 0};
        const float loops = std::floor(t / duration);
        return {loops * dx, loops * dy};
    }
    if (s.removed.empty()) return {0, 0};
    float x, y;
    if (e.loop) s.removed.position(t, x, y);
    else s.removed.sample(t, x, y);
    return {x, y};
}

void Editor::drawTravelGround(ImVec2 origin, ImVec2 size, float camX, float camY, float zoom) {
    if (!rootMotionPreview || zoom <= 0) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float groundY = origin.y + size.y * 0.5f + camY * zoom; // world y = 0
    if (groundY < origin.y || groundY > origin.y + size.y) return;
    const ImU32 col = IM_COL32(230, 200, 120, 200);
    dl->AddLine(ImVec2(origin.x, groundY), ImVec2(origin.x + size.x, groundY), col, 1.5f * uiScale);
    // Marks fixed on the ground, about every 40 pixels, at a round world distance.
    float step = 1;
    for (int k = 0; step * zoom < 40 * uiScale && step < 1e7f; k++) step *= k % 3 == 1 ? 2.5f : 2.0f; // 1, 2, 5, 10, 20, 50...
    const float left = camX - size.x * 0.5f / zoom, right = camX + size.x * 0.5f / zoom;
    for (float w = std::floor(left / step) * step; w <= right; w += step) {
        const float sx = origin.x + size.x * 0.5f + (w - camX) * zoom;
        const bool big = std::fmod(std::fabs(std::round(w / step)), 5.0f) < 0.5f;
        dl->AddLine(ImVec2(sx, groundY), ImVec2(sx, groundY + (big ? 10 : 5) * uiScale), col, 1.0f);
    }
}

} // namespace osteon
