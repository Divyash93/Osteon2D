// Rig templates (Edit > Rig Template) and bone mirroring (Edit > Mirror Bones).
#include "App.h"
#include "Icons.h"
#include <algorithm>
#include <cmath>

namespace osteon {

void Editor::rigTemplateDialog() {
    const float u = uiScale;
    ImGui::SetNextWindowSize(ImVec2(520 * u, 0), ImGuiCond_Always);
    if (!beginDialog(trWindow("Rig Template"), &showRigTemplate, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    const auto& list = rigTemplates();
    rigTemplateIx = std::clamp(rigTemplateIx, 0, (int)list.size() - 1);
    ImGui::TextWrapped("%s", tr("A ready-made skeleton to start from. Put it over your art, then move the joints to fit and bind the images."));
    ImGui::Spacing();
    // Left: the choices. Right: a picture of the chosen skeleton.
    ImGui::BeginGroup();
    for (int i = 0; i < (int)list.size(); i++)
        ImGui::RadioButton(tr(list[i].name.c_str()), &rigTemplateIx, i);
    ImGui::Spacing();
    ImGui::Checkbox(tr("IK on legs"), &rigLegIk);
    const bool hasArms = std::any_of(list[rigTemplateIx].ik.begin(), list[rigTemplateIx].ik.end(), [](const RigTemplateIk& k) { return k.arm; });
    ImGui::BeginDisabled(!hasArms);
    ImGui::Checkbox(tr("IK on arms"), &rigArmIk);
    ImGui::EndDisabled();
    Vec2 artBase;
    float artHeight = 0;
    const bool hasArt = doc.artExtent(artBase, artHeight);
    ImGui::BeginDisabled(!hasArt);
    bool fit = rigFitArt && hasArt;
    if (ImGui::Checkbox(tr("Fit to the art"), &fit)) rigFitArt = fit;
    ImGui::EndDisabled();
    if (!fit) {
        ImGui::SetNextItemWidth(120 * u);
        ImGui::DragFloat(tr("Height"), &rigHeight, 1, 10, 10000, "%.0f");
        rigHeight = std::clamp(rigHeight, 10.0f, 10000.0f);
    }
    ImGui::EndGroup();
    ImGui::SameLine(0, 20 * u);
    const RigTemplate& t = list[rigTemplateIx];
    const ImVec2 size(240 * u, 200 * u), p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), theme::hex(theme::kField), theme::kRoundM * u);
    float minX = 0, maxX = 0;
    for (auto& b : t.bones) { minX = std::min({minX, b.start.x, b.end.x}); maxX = std::max({maxX, b.start.x, b.end.x}); }
    const float scale = std::min((size.y - 24 * u), (size.x - 24 * u) / std::max(0.1f, maxX - minX));
    auto at = [&](Vec2 v) { return ImVec2(p.x + size.x / 2 + (v.x - (minX + maxX) / 2) * scale, p.y + size.y - 12 * u - v.y * scale); };
    for (auto& b : t.bones) {
        const std::string side = mirrorName(b.name);
        const ImU32 col = side.empty() ? IM_COL32(200, 200, 200, 255) : (b.name.back() == 'l' ? IM_COL32(97, 158, 255, 255) : IM_COL32(255, 122, 107, 255));
        dl->AddLine(at(b.start), at(b.end), col, 3 * u);
        dl->AddCircleFilled(at(b.start), 3 * u, col);
    }
    ImGui::Spacing();
    ImGui::TextWrapped("%s", tr(t.description.c_str()));
    ImGui::TextDisabled(tr("%d bones; blue is the left side, red the right."), (int)t.bones.size());
    ImGui::Spacing();
    if (ImGui::Button(tr("Add Skeleton"), ImVec2(140 * u, 0))) {
        if (doc.mode != Mode::Setup) doc.setMode(Mode::Setup);
        Vec2 base = fit ? artBase : Vec2{0, 0};
        float height = fit ? artHeight : rigHeight;
        const int n = doc.addRigTemplate(rigTemplateIx, base, height, rigLegIk, rigArmIk && hasArms);
        previewState = AnimationState(&doc.data);
        setStatus(std::to_string(n) + " " + tr("bones added. Ctrl+Z undoes the whole skeleton."));
        showRigTemplate = false;
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Cancel"), ImVec2(120 * u, 0))) showRigTemplate = false;
    ImGui::End();
}

void Editor::mirrorBonesDialog() {
    const float u = uiScale;
    ImGui::SetNextWindowSize(ImVec2(440 * u, 0), ImGuiCond_Always);
    if (!beginDialog(trWindow("Mirror Bones"), &showMirrorBones, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    std::vector<int> bones = doc.selectedBones();
    bones.erase(std::remove(bones.begin(), bones.end(), 0), bones.end()); // never the root
    ImGui::TextWrapped("%s", tr("Copies the selected bones and their children to the other side, mirrored: arm_l becomes arm_r, left becomes right, front becomes back."));
    ImGui::Spacing();
    if (doc.mode != Mode::Setup) ImGui::TextColored(uiNote(ImVec4(1, 0.7f, 0.3f, 1)), "%s", tr("Bones are mirrored in Setup mode."));
    if (bones.empty()) ImGui::TextDisabled("%s", tr("Select the bones of one side first (for example the upper arm)."));
    else {
        std::string names;
        for (size_t i = 0; i < bones.size() && i < 4; i++) names += (i ? ", " : "") + doc.data.bones[bones[i]].name;
        if (bones.size() > 4) names += "...";
        ImGui::Text("%s %s", tr("Selected:"), names.c_str());
    }
    ImGui::Spacing();
    ImGui::TextUnformatted(tr("Mirror line"));
    ImGui::RadioButton(tr("Through the parent bone (the body's centre)"), &mirrorBonesOpt.axis, 0);
    ImGui::RadioButton(tr("Through x = 0"), &mirrorBonesOpt.axis, 1);
    ImGui::Checkbox(tr("Also copy their slots and images, flipped"), &mirrorBonesOpt.slots);
    ImGui::Checkbox(tr("Update bones that already exist on the other side"), &mirrorBonesOpt.updateExisting);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("With arm_r already there, it is moved to mirror arm_l instead of making a second one."));
    ImGui::Spacing();
    ImGui::BeginDisabled(bones.empty());
    if (ImGui::Button(tr("Mirror"), ImVec2(120 * u, 0))) {
        if (doc.mode != Mode::Setup) doc.setMode(Mode::Setup);
        const auto r = doc.mirrorBones(bones, mirrorBonesOpt);
        previewState = AnimationState(&doc.data);
        setStatus(std::string(tr("Mirrored:")) + " " + std::to_string(r.created) + " " + tr("new bones") + ", " + std::to_string(r.updated) + " " +
                  tr("updated") + ", " + std::to_string(r.slots) + " " + tr("slots"));
        showMirrorBones = false;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr("Cancel"), ImVec2(120 * u, 0))) showMirrorBones = false;
    ImGui::End();
}

} // namespace osteon
