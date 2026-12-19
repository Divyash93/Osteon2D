// Hitboxes and hurtboxes (Edit > Add Hitbox / Add Hurtbox, the bone's New menu, the box's Properties).
#include "App.h"
#include "HitboxOps.h"
#include "Icons.h"
#include <algorithm>
#include <cmath>

namespace osteon {

// The bone a new box goes on: the selected bone, else the bone of the selected slot or attachment.
static int boxTargetBone(const Document& doc) {
    for (const Sel& s : doc.selection) {
        if (s.type == SelType::Bone && s.index >= 0 && s.index < (int)doc.data.bones.size()) return s.index;
        if ((s.type == SelType::Slot || s.type == SelType::Attachment) && s.index >= 0 && s.index < (int)doc.data.slots.size())
            return doc.data.slots[s.index].bone;
    }
    return -1;
}

void Editor::addBox(int bone, BoxKind kind) {
    if (addBoxOnBone(doc, bone, kind) < 0) return;
    if (!showBoxes) { showBoxes = true; saveSettingsFile(); } // a new box must be seen
}

void Editor::hitboxMenuItems() {
    const int bone = boxTargetBone(doc);
    if (iconMenuItem(Icon::BoundingBox, tr("Add Hitbox"), nullptr, false, bone >= 0)) addBox(bone, BoxKind::Hit);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", bone >= 0 ? tr("A red box that deals damage, on the selected bone") : tr("Select a bone first"));
    if (iconMenuItem(Icon::BoundingBox, tr("Add Hurtbox"), nullptr, false, bone >= 0)) addBox(bone, BoxKind::Hurt);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", bone >= 0 ? tr("A blue box that takes damage, on the selected bone") : tr("Select a bone first"));
}

void Editor::hitboxProperties(int si, Attachment& a) {
    if (a.type != AttachmentType::BoundingBox || si < 0 || si >= (int)doc.data.slots.size()) return;
    const float u = uiScale;
    const BoxKind kind = boxKindOf(a.name, doc.data.slots[si].name);
    ImGui::Spacing();
    ImGui::SeparatorText(tr("Hitbox"));
    if (kind == BoxKind::None) {
        ImGui::TextWrapped("%s", tr("Start the name with hit_, hurt_ or push_ to make this box a hitbox, hurtbox or pushbox."));
        return;
    }
    {   // The kind, in its colour.
        Color c = boxKindColor(kind);
        ImVec2 p = ImGui::GetCursorScreenPos();
        float h = ImGui::GetTextLineHeight();
        ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + h, p.y + h), IM_COL32((int)(c.r * 255), (int)(c.g * 255), (int)(c.b * 255), 255), 3 * u);
        ImGui::Dummy(ImVec2(h, h));
        ImGui::SameLine();
        ImGui::TextUnformatted(tr(boxKindLabel(kind)));
        Color ac = a.color;
        bool sameColor = std::fabs(ac.r - c.r) < 0.01f && std::fabs(ac.g - c.g) < 0.01f && std::fabs(ac.b - c.b) < 0.01f;
        if (!sameColor) {
            ImGui::SameLine();
            if (ImGui::SmallButton(tr("Use kind color"))) { doc.checkpoint("Box color"); a.color = c; }
        }
    }
    if (doc.mode == Mode::Setup) {
        bool shown = doc.data.slots[si].attachment == a.name;
        if (ImGui::Checkbox(tr("Shown in setup pose"), &shown)) {
            doc.checkpoint("Box setup visibility");
            doc.data.slots[si].attachment = shown ? a.name : std::string();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Off: the box is only active where an animation keys it on"));
        return;
    }
    // Animate mode: Active frames.
    if (!doc.currentAnimation()) { ImGui::TextDisabled("%s", tr("Choose an animation to set the active frames.")); return; }
    if (boxFramesSlot != si || boxFramesAtt != a.name || boxFramesAnim != doc.animation) {
        boxFramesSlot = si; boxFramesAtt = a.name; boxFramesAnim = doc.animation;
        if (!boxActiveFrames(doc, si, a.name, boxFrames[0], boxFrames[1])) {
            const float fps = doc.data.fps > 0 ? doc.data.fps : 30;
            boxFrames[0] = (int)std::lround(doc.time * fps);
            boxFrames[1] = boxFrames[0] + 2;
        }
    }
    ImGui::SetNextItemWidth(120 * u);
    if (ImGui::InputInt2(tr("Active frames"), boxFrames)) {
        boxFrames[0] = std::max(0, boxFrames[0]);
        boxFrames[1] = std::max(boxFrames[0], boxFrames[1]);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("First and last frame on which the box is active in this animation"));
    if (ImGui::Button(tr("Set active frames"))) {
        setBoxActiveFrames(doc, si, a.name, boxFrames[0], boxFrames[1]);
        boxFramesSlot = -1; // read back what was keyed
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", tr("Keys the box on at the first frame and off after the last frame (one undo step)"));
    ImGui::SameLine();
    if (ImGui::Button(tr("From playhead"))) {
        const float fps = doc.data.fps > 0 ? doc.data.fps : 30;
        int len = boxFrames[1] - boxFrames[0];
        boxFrames[0] = (int)std::lround(doc.time * fps);
        boxFrames[1] = boxFrames[0] + std::max(0, len);
    }
}

} // namespace osteon
