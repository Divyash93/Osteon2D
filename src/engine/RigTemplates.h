// Rig templates: ready-made skeletons (biped, quadruped, bird) to start a character from, scaled to the art.
#pragma once
#include "MathUtil.h"
#include "Model.h"
#include <cstdint>
#include <string>
#include <vector>

namespace osteon {

struct RigTemplateBone {
    std::string name;
    int parent = -1;      // index in RigTemplate::bones; -1 = under the skeleton's root
    Vec2 start, end;      // in template units: the character is 1 tall, feet at y = 0, centred on x = 0
};

struct RigTemplateIk {
    std::string name;
    int upper = -1, lower = -1; // two-bone chain; the target goes at the lower bone's end
    bool arm = false;           // an arm (else a leg): the options switch the two groups on and off
    int bendDirection = 1;
};

struct RigTemplate {
    std::string name, description;
    std::vector<RigTemplateBone> bones; // parents before children; names use _l / _r for the two sides
    std::vector<RigTemplateIk> ik;
};

/** Biped (front view), Quadruped (side view, facing right) and Bird (side view, facing right). */
const std::vector<RigTemplate>& rigTemplates();

/** The template's bones in world units: `height` tall with its feet centred on `base`. */
std::vector<RigTemplateBone> placeRigTemplate(const RigTemplate& t, Vec2 base, float height);

/** Heat colour for a weight 0..1: blue (none) - cyan - green - yellow - red (full), as RGBA packed like ImGui (A<<24|B<<16|G<<8|R). */
uint32_t weightHeatColor(float weight, float alpha = 1);

/** Each vertex's total weight for the given bones (unweighted attachments: 1 for vertices of `slotBone` when it is
 *  among them, else 0). */
std::vector<float> vertexWeightsFor(const Attachment& a, const std::vector<int>& bones, int slotBone);

} // namespace osteon
