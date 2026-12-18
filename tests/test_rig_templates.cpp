// Rig templates and the weight heat map colours.
#include "Test.h"
#include "Mirror.h"
#include "RigTemplates.h"
#include <algorithm>
#include <set>

using namespace osteon;

TEST(rig_templates_are_well_formed) {
    const auto& list = rigTemplates();
    CHECK(list.size() == 3);
    for (const RigTemplate& t : list) {
        std::set<std::string> names;
        for (size_t i = 0; i < t.bones.size(); i++) {
            const auto& b = t.bones[i];
            CHECK(b.parent < (int)i);                       // parents first
            CHECK(names.insert(b.name).second);             // unique names
            CHECK((b.end - b.start).len() > 0.01f);         // every bone has a length
            CHECK(b.start.y >= -1e-4f && b.end.y <= 1.0001f);
            // A child starts where its parent ends, or on its parent's line (side bones on a chest).
            if (b.parent >= 0) {
                const auto& p = t.bones[b.parent];
                const Vec2 d = p.end - p.start;
                const float u = std::clamp(((b.start - p.start).x * d.x + (b.start - p.start).y * d.y) / (d.x * d.x + d.y * d.y), 0.0f, 1.0f);
                const Vec2 on = {p.start.x + d.x * u, p.start.y + d.y * u};
                if ((b.start - on).len() > 0.12f) test::fail(__FILE__, __LINE__, t.name + ": " + b.name + " starts far from its parent");
            }
            // Every side bone has a partner the mirror tools can find.
            if (!mirrorName(b.name).empty() && std::find_if(t.bones.begin(), t.bones.end(), [&](const RigTemplateBone& o) { return o.name == mirrorName(b.name); }) == t.bones.end())
                test::fail(__FILE__, __LINE__, t.name + ": no partner " + mirrorName(b.name) + " for " + b.name);
        }
        for (const auto& k : t.ik) {
            CHECK(k.upper >= 0 && k.lower >= 0 && k.lower < (int)t.bones.size());
            if (k.lower >= 0 && k.lower < (int)t.bones.size()) CHECK(t.bones[k.lower].parent == k.upper);
        }
    }
    // The biped is symmetric across x = 0.
    const RigTemplate& biped = list[0];
    for (const auto& b : biped.bones) {
        auto it = std::find_if(biped.bones.begin(), biped.bones.end(), [&](const RigTemplateBone& o) { return o.name == mirrorName(b.name); });
        if (mirrorName(b.name).empty() || it == biped.bones.end()) continue;
        CHECK_NEAR(it->start.x, -b.start.x, 1e-5); CHECK_NEAR(it->end.y, b.end.y, 1e-5);
    }
    auto placed = placeRigTemplate(biped, {100, 50}, 400);
    CHECK_NEAR(placed[0].start.x, 100, 1e-4); CHECK_NEAR(placed[0].start.y, 50 + 0.5f * 400, 1e-3);
}

TEST(weight_heat_colors_and_vertex_weights) {
    auto r = [](uint32_t c) { return (int)(c & 255); };
    auto g = [](uint32_t c) { return (int)(c >> 8 & 255); };
    auto b = [](uint32_t c) { return (int)(c >> 16 & 255); };
    CHECK(b(weightHeatColor(0)) > 200 && r(weightHeatColor(0)) < 40);    // none: blue
    CHECK(g(weightHeatColor(0.5f)) > 200 && b(weightHeatColor(0.5f)) < 60); // half: green
    CHECK(r(weightHeatColor(1)) > 230 && g(weightHeatColor(1)) < 60);    // full: red
    CHECK(weightHeatColor(-3) == weightHeatColor(0) && weightHeatColor(9) == weightHeatColor(1));
    CHECK((weightHeatColor(1, 0.5f) >> 24) == 128);
    // Two vertices: the first 75% bone 2 + 25% bone 5, the second 100% bone 5.
    Attachment m;
    m.type = AttachmentType::Mesh;
    m.worldVerticesLength = 4;
    m.bones = {2, 2, 5, 1, 5};
    m.vertices = {0, 0, 0.75f, 0, 0, 0.25f, 0, 0, 1};
    auto w = vertexWeightsFor(m, {5}, 0);
    CHECK(w.size() == 2); CHECK_NEAR(w[0], 0.25f, 1e-6); CHECK_NEAR(w[1], 1, 1e-6);
    w = vertexWeightsFor(m, {2, 5}, 0);
    CHECK_NEAR(w[0], 1, 1e-6);
    Attachment u;
    u.type = AttachmentType::Mesh;
    u.worldVerticesLength = 6;
    u.vertices.resize(6);
    CHECK(vertexWeightsFor(u, {3}, 3) == std::vector<float>(3, 1.0f));
    CHECK(vertexWeightsFor(u, {4}, 3) == std::vector<float>(3, 0.0f));
}
