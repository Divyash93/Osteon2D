#pragma once
// The dopesheet's Filter: which kinds of rows are shown.
#include "Document.h"
#include <initializer_list>
#include <set>

namespace osteon {

enum DopeFilter {
    FilterRotate, FilterCurrentTool, FilterTranslate, FilterTranslateX, FilterTranslateY, FilterScale, FilterScaleX, FilterScaleY,
    FilterShear, FilterShearX, FilterShearY, FilterInherit, FilterRgba, FilterRgb, FilterAlpha, FilterAttachment, FilterIk,
    FilterDeform, FilterTransform, FilterSequence, FilterPath, FilterEvents, FilterPhysics, FilterDrawOrder, FilterSlider, FilterCount
};

/** Whether a row of this type passes the lit filters (none lit = every row). A row with both axes, or with colour and
 *  alpha together, passes for either of its parts. "Current tool" stands for the property of the active tool; a tool
 *  without one (Pose, Weights, Create) stands for all four. */
inline bool timelineFilterAllows(const std::set<int>& lit, TimelineType type, Tool tool) {
    if (lit.empty()) return true;
    auto any = [&](std::initializer_list<int> fs) { for (int f : fs) if (lit.count(f)) return true; return false; };
    auto transform = [&](Tool own, std::initializer_list<int> fs) {
        const bool plain = tool != Tool::Rotate && tool != Tool::Translate && tool != Tool::Scale && tool != Tool::Shear;
        return any(fs) || (lit.count(FilterCurrentTool) && (plain || tool == own));
    };
    switch (type) {
    case TimelineType::Rotate: return transform(Tool::Rotate, {FilterRotate});
    case TimelineType::Translate: return transform(Tool::Translate, {FilterTranslate, FilterTranslateX, FilterTranslateY});
    case TimelineType::TranslateX: return transform(Tool::Translate, {FilterTranslate, FilterTranslateX});
    case TimelineType::TranslateY: return transform(Tool::Translate, {FilterTranslate, FilterTranslateY});
    case TimelineType::Scale: return transform(Tool::Scale, {FilterScale, FilterScaleX, FilterScaleY});
    case TimelineType::ScaleX: return transform(Tool::Scale, {FilterScale, FilterScaleX});
    case TimelineType::ScaleY: return transform(Tool::Scale, {FilterScale, FilterScaleY});
    case TimelineType::Shear: return transform(Tool::Shear, {FilterShear, FilterShearX, FilterShearY});
    case TimelineType::ShearX: return transform(Tool::Shear, {FilterShear, FilterShearX});
    case TimelineType::ShearY: return transform(Tool::Shear, {FilterShear, FilterShearY});
    case TimelineType::Inherit: return any({FilterInherit});
    case TimelineType::Attachment: return any({FilterAttachment});
    case TimelineType::RGBA: case TimelineType::RGBA2: return any({FilterRgba, FilterRgb, FilterAlpha});
    case TimelineType::RGB: case TimelineType::RGB2: return any({FilterRgba, FilterRgb});
    case TimelineType::Alpha: return any({FilterRgba, FilterAlpha});
    case TimelineType::Deform: return any({FilterDeform});
    case TimelineType::Sequence: return any({FilterSequence});
    case TimelineType::DrawOrder: return any({FilterDrawOrder});
    case TimelineType::Event: return any({FilterEvents});
    case TimelineType::Ik: return any({FilterIk});
    case TimelineType::Transform: return any({FilterTransform});
    case TimelineType::Path: case TimelineType::PathMix: return any({FilterPath});
    case TimelineType::PhysicsInertia: case TimelineType::PhysicsStrength: case TimelineType::PhysicsDamping: case TimelineType::PhysicsMass:
    case TimelineType::PhysicsWind: case TimelineType::PhysicsGravity: case TimelineType::PhysicsMix: case TimelineType::PhysicsReset: return any({FilterPhysics});
    case TimelineType::SliderTime: case TimelineType::SliderMix: return any({FilterSlider});
    }
    return true;
}

} // namespace osteon
