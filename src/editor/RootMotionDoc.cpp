// Root motion document operations (Animate > Root Motion) and their project data.
#include "RootMotionDoc.h"
#include <cmath>

namespace osteon {

namespace {

nlohmann::json curveToJson(const Timeline& tl) {
    nlohmann::json keys = nlohmann::json::array();
    for (const Key& k : tl.keys) {
        nlohmann::json jk = {{"t", k.time}, {"v", k.v[0]}};
        if (k.curve == CurveType::Stepped) jk["c"] = "stepped";
        else if (k.curve == CurveType::Bezier && k.bezier.size() >= 4) jk["c"] = {k.bezier[0], k.bezier[1], k.bezier[2], k.bezier[3]};
        keys.push_back(jk);
    }
    return keys;
}

Timeline curveFromJson(const nlohmann::json& j, TimelineType type) {
    Timeline tl;
    tl.type = type;
    if (!j.is_array()) return tl;
    float last = -1;
    for (const auto& jk : j) {
        if (!jk.is_object() || !jk.contains("t") || !jk["t"].is_number() || !jk.contains("v") || !jk["v"].is_number()) continue;
        Key k;
        k.time = jk["t"].get<float>();
        k.v[0] = jk["v"].get<float>();
        if (!std::isfinite(k.time) || !std::isfinite(k.v[0]) || k.time < last) continue; // keys stay sorted
        if (jk.contains("c")) {
            const auto& c = jk["c"];
            if (c.is_string() && c.get<std::string>() == "stepped") k.curve = CurveType::Stepped;
            else if (c.is_array() && c.size() == 4 && c[0].is_number() && c[1].is_number() && c[2].is_number() && c[3].is_number()) {
                k.curve = CurveType::Bezier;
                for (int i = 0; i < 4; i++) k.bezier.push_back(c[i].get<float>());
            }
        }
        last = k.time;
        tl.keys.push_back(k);
    }
    return tl;
}

} // namespace

nlohmann::json rootMotionToJson(const std::map<std::string, Document::RootMotionSetting>& settings) {
    nlohmann::json out = nlohmann::json::array();
    for (const auto& [anim, s] : settings) {
        nlohmann::json j = {{"animation", anim}, {"bone", s.bone}, {"x", s.x}, {"y", s.y}, {"mode", s.allMotion ? "all" : "linear"}};
        if (!s.removed.empty()) {
            j["removed"] = {{"duration", s.removed.duration}, {"mode", s.removed.mode == RootMotionMode::All ? "all" : "linear"},
                            {"x", curveToJson(s.removed.x)}, {"y", curveToJson(s.removed.y)}};
        }
        out.push_back(j);
    }
    return out;
}

std::map<std::string, Document::RootMotionSetting> rootMotionFromJson(const nlohmann::json& j) {
    std::map<std::string, Document::RootMotionSetting> out;
    if (!j.is_array()) return out;
    auto text = [](const nlohmann::json& o, const char* k) { return o.contains(k) && o[k].is_string() ? o[k].get<std::string>() : std::string(); };
    auto flag = [](const nlohmann::json& o, const char* k, bool def) { return o.contains(k) && o[k].is_boolean() ? o[k].get<bool>() : def; };
    for (const auto& e : j) {
        if (!e.is_object() || text(e, "animation").empty()) continue;
        Document::RootMotionSetting s;
        s.bone = text(e, "bone");
        s.x = flag(e, "x", true);
        s.y = flag(e, "y", false);
        s.allMotion = text(e, "mode") == "all";
        if (e.contains("removed") && e["removed"].is_object()) {
            const auto& r = e["removed"];
            s.removed.duration = r.contains("duration") && r["duration"].is_number() ? r["duration"].get<float>() : 0.0f;
            if (!std::isfinite(s.removed.duration) || s.removed.duration < 0) s.removed.duration = 0;
            s.removed.mode = text(r, "mode") == "all" ? RootMotionMode::All : RootMotionMode::Linear;
            if (r.contains("x")) s.removed.x = curveFromJson(r["x"], TimelineType::TranslateX);
            if (r.contains("y")) s.removed.y = curveFromJson(r["y"], TimelineType::TranslateY);
            s.removed.axes = {!s.removed.x.keys.empty(), !s.removed.y.keys.empty()};
        }
        out[text(e, "animation")] = s;
    }
    return out;
}

int Document::rootMotionBone(int anim) const {
    if (anim < 0 || anim >= (int)data.animations.size()) return -1;
    auto it = rootMotion.find(data.animations[anim].name);
    if (it != rootMotion.end() && !it->second.bone.empty()) {
        const int b = data.findBone(it->second.bone);
        if (b >= 0) return b;
    }
    return defaultRootMotionBone(data, data.animations[anim]);
}

int Document::makeRootMotionInPlace(const std::vector<int>& anims) {
    struct Change { int anim; Animation result; RootMotionCurve removed; };
    std::vector<Change> changes;
    for (int a : anims) {
        if (a < 0 || a >= (int)data.animations.size()) continue;
        const Animation& an = data.animations[a];
        const int bone = rootMotionBone(a);
        const RootMotionSetting s = rootMotion.count(an.name) ? rootMotion.at(an.name) : RootMotionSetting();
        RootMotionCurve removed;
        Animation result = extractRootMotion(an, bone, an.duration(), {s.x, s.y}, s.allMotion ? RootMotionMode::All : RootMotionMode::Linear, removed);
        if (!removed.empty()) changes.push_back({a, std::move(result), std::move(removed)});
    }
    if (changes.empty()) return 0;
    checkpoint(changes.size() == 1 ? "Make in place" : "Make animations in place");
    for (Change& c : changes) {
        RootMotionSetting& s = rootMotion[data.animations[c.anim].name];
        if (s.bone.empty()) s.bone = data.bones[c.removed.bone].name; // Restore Travel puts it back on the same bone
        s.removed = std::move(c.removed);
        data.animations[c.anim] = std::move(c.result);
    }
    dirty = true;
    updatePose();
    return (int)changes.size();
}

bool Document::restoreRootMotion(int anim) {
    if (anim < 0 || anim >= (int)data.animations.size()) return false;
    auto it = rootMotion.find(data.animations[anim].name);
    if (it == rootMotion.end() || it->second.removed.empty()) return false;
    RootMotionCurve c = it->second.removed;
    c.bone = rootMotionBone(anim);
    if (c.bone < 0) return false;
    Animation result = bakeRootMotion(data.animations[anim], c);
    checkpoint("Restore travel");
    data.animations[anim] = std::move(result);
    dirty = true;
    updatePose();
    return true;
}

} // namespace osteon
