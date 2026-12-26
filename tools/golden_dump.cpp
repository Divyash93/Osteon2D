// Dumps reference poses from the C++ engine so the Unity (C#) and Godot (GDScript) runtimes can be checked against it.
//   osteon_golden <skeleton.json|.osteon> <scenario>...
// Scenarios:   apply:<animation>:<time>[:<skin>]        applyAnimation at a time (non looping), setup pose first
//              state:<animA>:<animB>:<t1>:<t2>[:<skin>] play A for t1, switch to B (default crossfade), advance t2
//              script:<file.json>                       plays the list of scenarios in the file (see runScript)
// Output is one JSON document on stdout: bone world matrices, draw order, slot colours and world vertices.
#include "../src/engine/Animation.h"
#include "../src/engine/SkeletonJson.h"
#include "../src/engine/Ragdoll.h"
#include "../src/engine/StateMachine.h"
#include "json.hpp"
#include <cstdio>
#include <fstream>
#include <sstream>

using namespace osteon;

static std::vector<std::string> split(const std::string& s, char c) {
    std::vector<std::string> out;
    std::string cur;
    for (char ch : s) { if (ch == c) { out.push_back(cur); cur.clear(); } else cur += ch; }
    out.push_back(cur);
    return out;
}

static void dumpPose(const Skeleton& sk, const char* name) {
    std::printf("{\"name\":\"%s\",\"bones\":[", name);
    for (size_t i = 0; i < sk.bones.size(); i++) {
        const Bone& b = sk.bones[i];
        std::printf("%s[%.9g,%.9g,%.9g,%.9g,%.9g,%.9g]", i ? "," : "", b.a, b.b, b.c, b.d, b.worldX, b.worldY);
    }
    std::printf("],\"drawOrder\":[");
    for (size_t i = 0; i < sk.drawOrder.size(); i++) std::printf("%s%d", i ? "," : "", sk.drawOrder[i]);
    std::printf("],\"slots\":[");
    bool first = true;
    for (int si : sk.drawOrder) {
        const Slot& s = sk.slots[si];
        const Attachment* a = sk.attachmentFor(s);
        std::printf("%s{\"i\":%d,\"color\":[%.9g,%.9g,%.9g,%.9g]", first ? "" : ",", si, s.color.r, s.color.g, s.color.b, s.color.a);
        first = false;
        std::vector<float> v;
        if (a && (a->type == AttachmentType::Region || a->type == AttachmentType::Mesh || a->type == AttachmentType::LinkedMesh) &&
            sk.bones[s.bone].active && sk.worldVertices(s, *a, v)) {
            std::printf(",\"att\":\"%s\",\"verts\":[", a->name.c_str());
            for (size_t k = 0; k < v.size(); k++) std::printf("%s%.9g", k ? "," : "", v[k]);
            std::printf("]");
        }
        std::printf("}");
    }
    std::printf("]}");
}

// A scenario is {"name", "skin"?, "mix"?, "machine"?, "steps": [[op, ...], ...]}. The steps are copied to the output, so a
// runtime's test needs nothing but the output. Each "sample" step adds a frame: the pose, the events since the last one
// and the state machine's state. Physics runs with the clock.
// "ragdoll" (its settings, or "auto") and "colliders" put a ragdoll between the animation and the bones; the "rag..." steps
// drive it. The output holds the settings that were used.
static void runScript(const SkeletonData& data, const std::string& file) {
    std::ifstream f(file, std::ios::binary);
    nlohmann::json list = nlohmann::json::parse(f);
    bool firstScenario = true;
    for (auto& j : list) {
        Skeleton sk(data);
        Ragdoll rag;
        const bool hasRagdoll = j.contains("ragdoll");
        if (hasRagdoll) {
            RagdollData settings;
            std::string err;
            const bool ok = j["ragdoll"].is_string() ? autoRagdoll(data, settings, err) : readRagdoll(j["ragdoll"].dump(), settings, err);
            if (!ok) { std::fprintf(stderr, "%s\n", err.c_str()); std::exit(1); }
            if (j.contains("strength")) for (auto& b : settings.bodies) b.strength = j["strength"];
            if (j.contains("bounce")) for (auto& b : settings.bodies) b.bounce = j["bounce"];
            j["ragdoll"] = nlohmann::json::parse(writeRagdoll(settings));
            rag.configure(data, settings);
            for (const auto& c : j.value("colliders", nlohmann::json::array())) {
                RagdollCollider r;
                const std::string type = c["type"];
                r.type = type == "box" ? RagdollCollider::Type::Box : type == "circle" ? RagdollCollider::Type::Circle : RagdollCollider::Type::Ground;
                r.x = c.value("x", 0.0f); r.y = c.value("y", 0.0f); r.nx = c.value("nx", 0.0f); r.ny = c.value("ny", 1.0f);
                r.w = c.value("w", 0.0f); r.h = c.value("h", 0.0f); r.angle = c.value("angle", 0.0f);
                rag.colliders.push_back(r);
            }
        }
        if (j.contains("skin")) { sk.skin = std::max(0, data.findSkin(j["skin"].get<std::string>())); sk.updateCacheOrder(); }
        AnimationState st(&data);
        if (j.contains("mix")) st.defaultMix = j["mix"];
        StateMachine machine;
        StateMachineRunner runner(&machine);
        const bool hasMachine = j.contains("machine");
        if (hasMachine) {
            std::string err;
            if (!readStateMachine(j["machine"].dump(), machine, err)) { std::fprintf(stderr, "%s\n", err.c_str()); std::exit(1); }
            runner.reset();
        }
        std::string fired;
        st.onEvent = [&](int track, const FiredEvent& e) {
            fired += (fired.empty() ? "" : ",") + std::string("\"") + std::to_string(track) + ":" + (e.event >= 0 ? data.events[e.event].name : "?") + "\"";
        };
        auto anim = [&](const nlohmann::json& n) { return n.is_null() ? -1 : data.findAnimation(n.get<std::string>()); };
        std::printf("%s{\"name\":%s,\"script\":%s,\"frames\":[", firstScenario ? "" : ",", j["name"].dump().c_str(), j.dump().c_str());
        firstScenario = false;
        bool firstFrame = true;
        for (const auto& s : j["steps"]) {
            const std::string op = s[0];
            if (op == "play") st.setAnimation(s[1], anim(s[2]), s[3]);
            else if (op == "queue") st.addAnimation(s[1], anim(s[2]), s[3], s[4]);
            else if (op == "empty") st.setEmpty(s[1], s[2]);
            else if (op == "speed") st.tracks[s[1].get<int>()]->timeScale = s[2];
            else if (op == "alpha") st.tracks[s[1].get<int>()]->alpha = s[2];
            else if (op == "additive") st.setTrackAdditive(s[1], s[2]);
            else if (op == "mask") st.setTrackMask(s[1], boneMask(data, s[2].get<std::vector<std::string>>()));
            else if (op == "blend") {
                std::vector<AnimationState::Entry::BlendClip> clips;
                for (const auto& c : s[2]) clips.push_back({anim(c[0]), c[1]});
                st.setBlend(s[1], clips, s[3], s[4]);
            } else if (op == "blendValue") st.setBlendValue(*st.tracks[s[1].get<int>()], s[2]);
            else if (op == "bool") runner.setBool(s[1], s[2]);
            else if (op == "float") runner.setFloat(s[1], s[2]);
            else if (op == "trigger") runner.fireTrigger(s[1]);
            else if (op == "update") {
                for (int i = 0; i < s[2].get<int>(); i++) {
                    if (hasMachine) runner.update(s[1], st); else st.update(s[1]);
                    sk.update(s[1]);
                    sk.setToSetupPose();
                    st.apply(sk);
                    if (hasRagdoll) rag.update(sk, s[1]);
                    sk.updateWorldTransform(Physics::Update);
                }
            } else if (op == "place") { sk.x = s[1]; sk.y = s[2]; sk.scaleX = s[3]; sk.scaleY = s[4]; }
            else if (op == "ragStart") rag.start(sk, s[1], s[2]);
            else if (op == "ragPart") rag.startPart(sk, s[1]);
            else if (op == "ragHit") rag.hit(sk, s[1], s[2], s[3]);
            else if (op == "ragGetUp") rag.getUp(s[1]);
            else if (op == "ragStop") rag.stop(s[1]);
            else if (op == "ragPush") rag.push(rag.bodyFor(s[1].get<std::string>()), s[2], s[3]);
            else if (op == "ragPushAt") rag.pushAt(rag.bodyFor(s[1].get<std::string>()), s[2], s[3], s[4], s[5]);
            else if (op == "ragGrab") rag.grab(rag.bodyFor(s[1].get<std::string>()), s[2], s[3]);
            else if (op == "ragMoveGrab") rag.moveGrab(s[1], s[2]);
            else if (op == "ragRelease") rag.release();
            else if (op == "ragStrength") rag.strength = s[1];
            else if (op == "ragGravity") { rag.gravityScale = s[1]; rag.gravityX = s[2]; rag.gravityY = s[3]; }
            else if (op == "ragTranslate") {
                rag.translate(s[1], s[2]);
            } else if (op == "sample") {
                if (!firstFrame) std::printf(",");
                firstFrame = false;
                std::printf("{\"state\":%s,\"events\":[%s],\"pose\":", nlohmann::json(runner.currentState()).dump().c_str(), fired.c_str());
                fired.clear();
                dumpPose(sk, "");
                if (hasRagdoll) std::printf(",\"ragdoll\":[%d,%d,%d,%d]", rag.active(), rag.full(), rag.resting(), rag.bodyAt(sk.x + 20, sk.y + 60, 40));
                std::printf("}");
            } else { std::fprintf(stderr, "bad step %s\n", op.c_str()); std::exit(1); }
        }
        std::printf("]}");
    }
}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: osteon_golden <skeleton.json> <scenario>...\n"); return 2; }
    std::ifstream f(argv[1], std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    SkeletonData data;
    JsonResult r = readSkeletonJson(ss.str(), data);
    if (!r.ok) { std::fprintf(stderr, "load failed: %s\n", r.error.c_str()); return 1; }
    std::printf("{\"bones\":%zu,\"slots\":%zu,\"samples\":[", data.bones.size(), data.slots.size());
    for (int i = 2; i < argc; i++) {
        auto p = split(argv[i], ':');
        Skeleton sk(data);
        std::string label = argv[i];
        if (i > 2) std::printf(",");
        if (p[0] == "script") { runScript(data, label.substr(7)); continue; }
        if (p[0] == "apply" && p.size() >= 3) {
            if (p.size() > 3) sk.skin = std::max(0, data.findSkin(p[3]));
            sk.updateCacheOrder();
            sk.setToSetupPose();
            int ai = data.findAnimation(p[1]);
            if (ai < 0) { std::fprintf(stderr, "no animation %s\n", p[1].c_str()); return 1; }
            applyAnimation(data.animations[ai], sk, -1, (float)std::atof(p[2].c_str()), false, nullptr, 1, MixBlend::Setup);
            sk.updateWorldTransform(Physics::Pose);
        } else if (p[0] == "state" && p.size() >= 5) {
            if (p.size() > 5) sk.skin = std::max(0, data.findSkin(p[5]));
            sk.updateCacheOrder();
            AnimationState st(&data);
            st.setAnimation(0, data.findAnimation(p[1]), true);
            st.update((float)std::atof(p[3].c_str()));
            sk.setToSetupPose();
            st.apply(sk);
            st.setAnimation(0, data.findAnimation(p[2]), true);
            st.update((float)std::atof(p[4].c_str()));
            sk.setToSetupPose();
            st.apply(sk);
            sk.updateWorldTransform(Physics::Pose);
        } else {
            std::fprintf(stderr, "bad scenario %s\n", argv[i]);
            return 1;
        }
        dumpPose(sk, label.c_str());
    }
    std::printf("]}\n");
    return 0;
}
