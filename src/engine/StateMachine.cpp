// Animation state machines: model helpers, JSON, mix tables, the transition blend pose and the runner.
#include "StateMachine.h"
#include "json.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace osteon {

namespace {
constexpr size_t kMaxStates = 4096, kMaxParams = 4096, kMaxTransitions = 16384, kMaxConditions = 256, kMaxBlendClips = 64;
constexpr float kMaxMix = 60, kMaxSpeed = 100;
} // namespace

int StateMachine::findState(const std::string& name) const {
    for (size_t i = 0; i < states.size(); i++)
        if (states[i].name == name) return (int)i;
    return -1;
}

int StateMachine::findParam(const std::string& name) const {
    for (size_t i = 0; i < params.size(); i++)
        if (params[i].name == name) return (int)i;
    return -1;
}

int StateMachine::entryState() const {
    if (states.empty()) return -1;
    const int e = findState(entry);
    return e >= 0 ? e : 0;
}

void StateMachine::renameState(std::string from, std::string to) {
    if (from == to) return;
    for (SmState& s : states) if (s.name == from) s.name = to;
    for (SmTransition& t : transitions) {
        if (!t.anyState && t.from == from) t.from = to;
        if (t.to == from) t.to = to;
    }
    if (entry == from) entry = to;
}

void StateMachine::renameParam(std::string from, std::string to) {
    if (from == to) return;
    for (SmParam& p : params) if (p.name == from) p.name = to;
    for (SmState& s : states) if (s.blendParam == from) s.blendParam = to;
    for (SmTransition& t : transitions)
        for (SmCondition& c : t.conditions) if (c.param == from) c.param = to;
}

void StateMachine::renameAnimation(std::string from, std::string to) {
    for (SmState& s : states) {
        if (s.animation == from) s.animation = to;
        for (SmState::Clip& c : s.blend) if (c.animation == from) c.animation = to;
    }
}

void StateMachine::removeState(int index) {
    if (index < 0 || index >= (int)states.size()) return;
    const std::string name = states[index].name;
    states.erase(states.begin() + index);
    transitions.erase(std::remove_if(transitions.begin(), transitions.end(),
                                     [&](const SmTransition& t) { return t.to == name || (!t.anyState && t.from == name); }),
                      transitions.end());
    if (entry == name) entry = states.empty() ? std::string() : states[0].name;
}

void StateMachine::removeParam(int index) {
    if (index < 0 || index >= (int)params.size()) return;
    const std::string name = params[index].name;
    params.erase(params.begin() + index);
    for (SmState& s : states) if (s.blendParam == name) s.blendParam.clear();
    for (SmTransition& t : transitions)
        t.conditions.erase(std::remove_if(t.conditions.begin(), t.conditions.end(), [&](const SmCondition& c) { return c.param == name; }),
                           t.conditions.end());
}

std::string StateMachine::uniqueStateName(const std::string& base) const {
    if (findState(base) < 0) return base;
    for (int i = 2;; i++) {
        std::string n = base + " " + std::to_string(i);
        if (findState(n) < 0) return n;
    }
}

std::string StateMachine::uniqueParamName(const std::string& base) const {
    if (findParam(base) < 0) return base;
    for (int i = 2;; i++) {
        std::string n = base + std::to_string(i);
        if (findParam(n) < 0) return n;
    }
}

bool smOpValid(SmParamType t, SmOp op) {
    switch (t) {
    case SmParamType::Bool: return op == SmOp::IsTrue || op == SmOp::IsFalse;
    case SmParamType::Trigger: return op == SmOp::Triggered;
    case SmParamType::Float: return op == SmOp::Greater || op == SmOp::Less;
    case SmParamType::Int: return op == SmOp::Greater || op == SmOp::Less || op == SmOp::Equal || op == SmOp::NotEqual;
    }
    return false;
}

SmOp smDefaultOp(SmParamType t) {
    switch (t) {
    case SmParamType::Bool: return SmOp::IsTrue;
    case SmParamType::Trigger: return SmOp::Triggered;
    default: return SmOp::Greater;
    }
}

const char* smOpName(SmOp op) {
    switch (op) {
    case SmOp::IsTrue: return "true";
    case SmOp::IsFalse: return "false";
    case SmOp::Triggered: return "triggered";
    case SmOp::Greater: return ">";
    case SmOp::Less: return "<";
    case SmOp::Equal: return "==";
    case SmOp::NotEqual: return "!=";
    }
    return "?";
}

const char* smParamTypeName(SmParamType t) {
    switch (t) {
    case SmParamType::Bool: return "bool";
    case SmParamType::Trigger: return "trigger";
    case SmParamType::Float: return "float";
    case SmParamType::Int: return "int";
    }
    return "?";
}

bool validateStateMachine(const StateMachine& m, std::string& error) {
    if (m.states.size() > kMaxStates || m.params.size() > kMaxParams || m.transitions.size() > kMaxTransitions) {
        error = "The state machine is too big";
        return false;
    }
    std::set<std::string> names;
    for (const SmState& s : m.states) {
        if (s.name.empty()) { error = "A state has no name"; return false; }
        if (s.blend.size() > kMaxBlendClips) { error = "State \"" + s.name + "\" blends too many animations"; return false; }
        for (const SmState::Clip& c : s.blend)
            if (!std::isfinite(c.at)) { error = "State \"" + s.name + "\" has a bad number"; return false; }
        if (!s.blendParam.empty()) {
            const int p = m.findParam(s.blendParam);
            if (p < 0) { error = "State \"" + s.name + "\" blends by the unknown parameter \"" + s.blendParam + "\""; return false; }
            if (m.params[p].type != SmParamType::Float && m.params[p].type != SmParamType::Int) { error = "State \"" + s.name + "\" must blend by a float or int parameter"; return false; }
        }
        if (!names.insert(s.name).second) { error = "Two states are named \"" + s.name + "\""; return false; }
        if (!std::isfinite(s.speed) || !std::isfinite(s.x) || !std::isfinite(s.y)) { error = "State \"" + s.name + "\" has a bad number"; return false; }
    }
    names.clear();
    for (const SmParam& p : m.params) {
        if (p.name.empty()) { error = "A parameter has no name"; return false; }
        if (!names.insert(p.name).second) { error = "Two parameters are named \"" + p.name + "\""; return false; }
        if (!std::isfinite(p.def)) { error = "Parameter \"" + p.name + "\" has a bad default"; return false; }
    }
    if (!m.entry.empty() && m.findState(m.entry) < 0) { error = "The entry state \"" + m.entry + "\" does not exist"; return false; }
    if (!std::isfinite(m.anyX) || !std::isfinite(m.anyY)) { error = "Bad Any State position"; return false; }
    for (const SmTransition& t : m.transitions) {
        if (!t.anyState && m.findState(t.from) < 0) { error = "A transition starts at the unknown state \"" + t.from + "\""; return false; }
        if (m.findState(t.to) < 0) { error = "A transition goes to the unknown state \"" + t.to + "\""; return false; }
        if (!std::isfinite(t.exitTime) || !std::isfinite(t.mix) || t.mix < 0) { error = "A transition has a bad number"; return false; }
        if (t.conditions.size() > kMaxConditions) { error = "A transition has too many conditions"; return false; }
        for (const SmCondition& c : t.conditions) {
            const int p = m.findParam(c.param);
            if (p < 0) { error = "A condition tests the unknown parameter \"" + c.param + "\""; return false; }
            if (!smOpValid(m.params[p].type, c.op)) { error = "A condition on \"" + c.param + "\" uses a test that does not fit its type"; return false; }
            if (!std::isfinite(c.value)) { error = "A condition has a bad number"; return false; }
        }
    }
    return true;
}

std::string writeStateMachine(const StateMachine& m, bool pretty, bool mixTable) {
    nlohmann::json j;
    j["osteonStateMachine"] = 1;
    j["entry"] = m.entry;
    j["anyStatePosition"] = {m.anyX, m.anyY};
    j["parameters"] = nlohmann::json::array();
    for (const SmParam& p : m.params) j["parameters"].push_back({{"name", p.name}, {"type", smParamTypeName(p.type)}, {"default", p.def}});
    j["states"] = nlohmann::json::array();
    for (const SmState& s : m.states) {
        nlohmann::json js = {{"name", s.name}, {"animation", s.animation}, {"loop", s.loop}, {"speed", s.speed}, {"x", s.x}, {"y", s.y}};
        if (s.isBlend()) {
            js["blendParameter"] = s.blendParam;
            for (const SmState::Clip& c : s.blend) js["blend"].push_back({{"animation", c.animation}, {"at", c.at}});
        }
        j["states"].push_back(js);
    }
    j["transitions"] = nlohmann::json::array();
    for (const SmTransition& t : m.transitions) {
        nlohmann::json jt;
        if (t.anyState) jt["anyState"] = true;
        else jt["from"] = t.from;
        jt["to"] = t.to;
        jt["conditions"] = nlohmann::json::array();
        for (const SmCondition& c : t.conditions) {
            nlohmann::json jc = {{"param", c.param}, {"op", smOpName(c.op)}};
            if (c.op != SmOp::IsTrue && c.op != SmOp::IsFalse && c.op != SmOp::Triggered) jc["value"] = c.value;
            jt["conditions"].push_back(jc);
        }
        if (t.hasExitTime) jt["exitTime"] = t.exitTime;
        jt["mix"] = t.mix;
        if (t.interruptible) jt["interruptible"] = true;
        j["transitions"].push_back(jt);
    }
    if (mixTable) {
        j["mixes"] = nlohmann::json::array();
        for (const auto& [pair, mix] : stateMachineMixTable(m)) j["mixes"].push_back({{"from", pair.first}, {"to", pair.second}, {"mix", mix}});
    }
    return j.dump(pretty ? 2 : -1);
}

void repairStateMachine(StateMachine& m) {
    std::set<std::string> used, lost;
    auto note = [&](const std::string& name) { (m.findState(name) < 0 ? lost : used).insert(name); };
    if (!m.entry.empty()) note(m.entry);
    for (const SmTransition& t : m.transitions) {
        if (!t.anyState) note(t.from);
        note(t.to);
    }
    if (!lost.empty()) {
        std::vector<std::string> loose;
        for (const SmState& s : m.states) if (!used.count(s.name)) loose.push_back(s.name);
        if (lost.size() == 1 && loose.size() == 1) m.renameState(*lost.begin(), loose[0]);
        m.transitions.erase(std::remove_if(m.transitions.begin(), m.transitions.end(),
                                           [&](const SmTransition& t) { return m.findState(t.to) < 0 || (!t.anyState && m.findState(t.from) < 0); }),
                            m.transitions.end());
        if (m.findState(m.entry) < 0) m.entry = m.states.empty() ? std::string() : m.states[0].name;
    }
    for (SmState& s : m.states) {
        const int p = m.findParam(s.blendParam);
        if (p < 0 || (m.params[p].type != SmParamType::Float && m.params[p].type != SmParamType::Int)) s.blendParam.clear();
    }
    for (const SmTransition& t : m.transitions)
        for (const SmCondition& c : t.conditions) {
            if (c.param.empty() || m.findParam(c.param) >= 0) continue;
            SmParam p;
            p.name = c.param;
            p.type = c.op == SmOp::Triggered ? SmParamType::Trigger : c.op == SmOp::IsTrue || c.op == SmOp::IsFalse ? SmParamType::Bool : SmParamType::Float;
            m.params.push_back(p);
        }
}

bool readStateMachine(const std::string& text, StateMachine& out, std::string& error, bool repair) {
    using nlohmann::json;
    try {
        const json j = json::parse(text);
        if (!j.is_object()) throw std::runtime_error("Not a state machine");
        auto bad = [](const std::string& what) { throw std::runtime_error(what); };
        auto str = [&](const json& o, const char* k, bool required) -> std::string {
            if (!o.contains(k)) { if (required) bad(std::string("Missing \"") + k + "\""); return {}; }
            if (!o[k].is_string()) bad(std::string("\"") + k + "\" must be text");
            return o[k].get<std::string>();
        };
        auto num = [&](const json& o, const char* k, float def) -> float {
            if (!o.contains(k)) return def;
            if (!o[k].is_number()) bad(std::string("\"") + k + "\" must be a number");
            const double v = o[k].get<double>();
            if (!std::isfinite(v) || std::fabs(v) > 1e9) bad(std::string("\"") + k + "\" is out of range");
            return (float)v;
        };
        auto flag = [&](const json& o, const char* k, bool def) -> bool {
            if (!o.contains(k)) return def;
            if (!o[k].is_boolean()) bad(std::string("\"") + k + "\" must be true or false");
            return o[k].get<bool>();
        };
        auto list = [&](const json& o, const char* k) -> const json& {
            static const json empty = json::array();
            if (!o.contains(k)) return empty;
            if (!o[k].is_array()) bad(std::string("\"") + k + "\" must be a list");
            return o[k];
        };
        if (j.contains("osteonStateMachine") && (!j["osteonStateMachine"].is_number_integer() || j["osteonStateMachine"].get<int>() > 1))
            bad("Made by a newer Osteon");
        StateMachine m;
        m.entry = str(j, "entry", false);
        if (j.contains("anyStatePosition")) {
            const json& p = j["anyStatePosition"];
            if (!p.is_array() || p.size() != 2 || !p[0].is_number() || !p[1].is_number()) bad("Bad Any State position");
            m.anyX = p[0].get<float>();
            m.anyY = p[1].get<float>();
        }
        for (const json& jp : list(j, "parameters")) {
            if (!jp.is_object()) bad("A parameter must be an object");
            SmParam p;
            p.name = str(jp, "name", true);
            const std::string type = str(jp, "type", true);
            if (type == "bool") p.type = SmParamType::Bool;
            else if (type == "trigger") p.type = SmParamType::Trigger;
            else if (type == "float") p.type = SmParamType::Float;
            else if (type == "int") p.type = SmParamType::Int;
            else bad("Unknown parameter type \"" + type + "\"");
            p.def = num(jp, "default", 0);
            if (p.type == SmParamType::Bool) p.def = p.def != 0 ? 1.0f : 0.0f;
            if (p.type == SmParamType::Trigger) p.def = 0;
            if (p.type == SmParamType::Int) p.def = std::round(p.def);
            m.params.push_back(p);
            if (m.params.size() > kMaxParams) bad("Too many parameters");
        }
        for (const json& js : list(j, "states")) {
            if (!js.is_object()) bad("A state must be an object");
            SmState s;
            s.name = str(js, "name", true);
            s.animation = str(js, "animation", false);
            s.loop = flag(js, "loop", true);
            s.speed = std::clamp(num(js, "speed", 1), 0.0f, kMaxSpeed);
            for (const json& jc : list(js, "blend")) {
                if (!jc.is_object()) bad("A blend clip must be an object");
                s.blend.push_back({str(jc, "animation", true), num(jc, "at", 0)});
                if (s.blend.size() > kMaxBlendClips) bad("Too many blended animations");
            }
            if (s.isBlend()) s.blendParam = str(js, "blendParameter", false);
            s.x = num(js, "x", 0);
            s.y = num(js, "y", 0);
            m.states.push_back(s);
            if (m.states.size() > kMaxStates) bad("Too many states");
        }
        for (const json& jt : list(j, "transitions")) {
            if (!jt.is_object()) bad("A transition must be an object");
            SmTransition t;
            t.anyState = flag(jt, "anyState", false);
            if (!t.anyState) t.from = str(jt, "from", true);
            t.to = str(jt, "to", true);
            for (const json& jc : list(jt, "conditions")) {
                if (!jc.is_object()) bad("A condition must be an object");
                SmCondition c;
                c.param = str(jc, "param", true);
                const std::string op = str(jc, "op", true);
                static const SmOp ops[] = {SmOp::IsTrue, SmOp::IsFalse, SmOp::Triggered, SmOp::Greater, SmOp::Less, SmOp::Equal, SmOp::NotEqual};
                bool known = false;
                for (SmOp o : ops)
                    if (op == smOpName(o)) { c.op = o; known = true; }
                if (!known) bad("Unknown condition test \"" + op + "\"");
                c.value = num(jc, "value", 0);
                t.conditions.push_back(c);
            }
            t.hasExitTime = jt.contains("exitTime");
            t.exitTime = std::clamp(num(jt, "exitTime", 1), 0.0f, 1.0f);
            t.mix = num(jt, "mix", 0.2f);
            if (t.mix < 0) bad("A transition has a negative mix");
            t.mix = std::min(t.mix, kMaxMix);
            t.interruptible = flag(jt, "interruptible", false);
            m.transitions.push_back(std::move(t));
            if (m.transitions.size() > kMaxTransitions) bad("Too many transitions");
        }
        if (repair) repairStateMachine(m);
        if (!validateStateMachine(m, error)) return false;
        out = std::move(m);
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

std::map<std::pair<std::string, std::string>, float> stateMachineMixTable(const StateMachine& m) {
    std::map<std::pair<std::string, std::string>, float> table;
    for (const SmTransition& t : m.transitions) {
        const int to = m.findState(t.to);
        if (to < 0 || m.states[to].animation.empty()) continue;
        const std::string& toAnim = m.states[to].animation;
        for (size_t i = 0; i < m.states.size(); i++) {
            if ((int)i == to && t.anyState) continue;
            if (!t.anyState && m.states[i].name != t.from) continue;
            if (m.states[i].animation.empty()) continue;
            table.emplace(std::make_pair(m.states[i].animation, toAnim), t.mix);
        }
    }
    return table;
}

int applyMixTable(const StateMachine& m, AnimationState& st) {
    if (!st.data) return 0;
    int n = 0;
    for (const auto& [pair, mix] : stateMachineMixTable(m)) {
        const int a = st.data->findAnimation(pair.first), b = st.data->findAnimation(pair.second);
        if (a < 0 || b < 0) continue;
        st.mixes[{a, b}] = mix;
        n++;
    }
    return n;
}

static void poseStates(const SkeletonData& d, Skeleton& sk, const SmState& from, float fromValue, float fromTime, const SmState& to, float toValue, float mix, float t) {
    AnimationState st(&d);
    auto a = playState(st, from, fromValue);
    a->trackTime = a->lastTime = std::max(0.0f, fromTime + t * from.speed);
    auto b = playState(st, to, toValue);
    b->from = a;
    b->trackTime = b->lastTime = std::max(0.0f, t * to.speed);
    b->mixDuration = std::max(0.0f, mix);
    b->mixTime = std::max(0.0f, t);
    if (b->mixTime >= b->mixDuration) b->from.reset();
    sk.setToSetupPose();
    st.apply(sk);
}

void poseTransition(const SkeletonData& d, Skeleton& sk, int fromAnim, bool fromLoop, float fromTime, float fromSpeed,
                    int toAnim, bool toLoop, float toSpeed, float mix, float t) {
    if (fromAnim >= (int)d.animations.size()) fromAnim = -1;
    if (toAnim >= (int)d.animations.size()) toAnim = -1;
    SmState from, to;
    if (fromAnim >= 0) from.animation = d.animations[fromAnim].name;
    if (toAnim >= 0) to.animation = d.animations[toAnim].name;
    from.loop = fromLoop; from.speed = fromSpeed;
    to.loop = toLoop; to.speed = toSpeed;
    poseStates(d, sk, from, 0, fromTime, to, 0, mix, t);
}

void poseTransition(const SkeletonData& d, Skeleton& sk, const StateMachine& m, int fromState, float fromTime, int toState, float mix, float t) {
    auto state = [&](int i) { return i >= 0 && i < (int)m.states.size() ? m.states[i] : SmState(); };
    const SmState from = state(fromState), to = state(toState);
    poseStates(d, sk, from, paramDefault(m, from.blendParam), fromTime, to, paramDefault(m, to.blendParam), mix, t);
}

float paramDefault(const StateMachine& m, const std::string& name) {
    const int p = m.findParam(name);
    return p >= 0 ? m.params[p].def : 0;
}

float stateDuration(const SkeletonData& d, const StateMachine& m, int state) {
    if (state < 0 || state >= (int)m.states.size()) return 0;
    AnimationState st(&d);
    return st.entryDuration(*playState(st, m.states[state], paramDefault(m, m.states[state].blendParam)));
}

std::shared_ptr<AnimationState::Entry> playState(AnimationState& st, const SmState& s, float value) {
    auto find = [&](const std::string& name) { return st.data ? st.data->findAnimation(name) : -1; };
    if (!s.isBlend()) return st.setAnimation(0, find(s.animation), s.loop);
    std::vector<AnimationState::Entry::BlendClip> clips;
    for (const SmState::Clip& c : s.blend) clips.push_back({find(c.animation), c.at});
    return st.setBlend(0, std::move(clips), value, s.loop);
}

float StateMachineRunner::value(const std::string& name) const {
    if (auto it = values.find(name); it != values.end()) return it->second;
    if (machine) {
        const int p = machine->findParam(name);
        if (p >= 0 && machine->params[p].type != SmParamType::Trigger) return machine->params[p].def;
    }
    return 0;
}

void StateMachineRunner::reset() {
    values.clear();
    current.clear();
    previous.clear();
    transition = -1;
    transitionFrom.clear();
    transitionTo.clear();
    progress = -1;
    time = 0;
    phase = 0;
    prevPhase = -1;
    taken = 0;
    started = false;
}

int StateMachineRunner::activeTransition() const {
    if (!machine || transition < 0 || transition >= (int)machine->transitions.size()) return -1;
    const SmTransition& t = machine->transitions[transition];
    if (t.to != transitionTo || (t.anyState ? std::string("\x01") : t.from) != transitionFrom) return -1;
    return transition;
}

bool StateMachineRunner::conditionsPass(const SmTransition& t) const {
    for (const SmCondition& c : t.conditions) {
        const int p = machine->findParam(c.param);
        if (p < 0 || !smOpValid(machine->params[p].type, c.op)) return false;
        const float v = value(c.param);
        bool ok = false;
        switch (c.op) {
        case SmOp::IsTrue: case SmOp::Triggered: ok = v != 0; break;
        case SmOp::IsFalse: ok = v == 0; break;
        case SmOp::Greater: ok = v > c.value; break;
        case SmOp::Less: ok = v < c.value; break;
        case SmOp::Equal: ok = std::lround(v) == std::lround(c.value); break;
        case SmOp::NotEqual: ok = std::lround(v) != std::lround(c.value); break;
        }
        if (!ok) return false;
    }
    return true;
}

bool StateMachineRunner::exitTimeReached(const SmTransition& t, const SmState& s) const {
    if (phase < 0) return true;
    if (!s.loop) return phase >= t.exitTime;
    // Looping: each pass through the exit fraction counts (0.75 is reached at 0.75, 1.75, 2.75 ...).
    if (phase < t.exitTime) return false; // an exit time of 1 is the end of the first pass, not its start
    return std::floor(phase - t.exitTime) > std::floor(prevPhase - t.exitTime);
}

void StateMachineRunner::enter(int stateIndex, int transitionIndex, AnimationState& st) {
    const SmState& s = machine->states[stateIndex];
    auto e = playState(st, s, value(s.blendParam));
    e->timeScale = s.speed;
    e->mixDuration = transitionIndex >= 0 ? std::max(0.0f, machine->transitions[transitionIndex].mix) : 0;
    if (e->mixDuration <= 0) e->from.reset();
    if (e->from) {
        const SmTransition& t = machine->transitions[transitionIndex];
        transition = transitionIndex;
        transitionTo = t.to;
        transitionFrom = t.anyState ? std::string("\x01") : t.from;
        progress = 0;
    } else {
        transition = -1;
        progress = -1;
    }
    previous = current;
    current = s.name;
    time = 0;
    phase = 0;
    prevPhase = -1e-6f; // just before the start, so an exit time of 0 counts on the first update
    if (transitionIndex >= 0) taken++;
}

void StateMachineRunner::update(float delta, AnimationState& st) {
    if (!machine) return;
    const StateMachine& m = *machine;
    int cur = m.findState(current);
    const bool trackLost = st.tracks.empty() || !st.tracks[0];
    if (!started || cur < 0 || trackLost) {
        const int e = started && cur >= 0 ? cur : m.entryState(); // a lost track restarts the current state
        if (e < 0) { current.clear(); started = false; return; }
        enter(e, -1, st);
        started = true;
        cur = e;
    } else {
        if (m.states[cur].isBlend()) st.setBlendValue(*st.tracks[0], value(m.states[cur].blendParam));
        prevPhase = phase < 0 ? 0 : phase;
    }
    st.update(delta);
    const auto& e = st.tracks[0];
    time = e->trackTime;
    const float length = st.entryDuration(*e);
    phase = length > 0 ? time / length : -1;
    if (transition >= 0) {
        if (e->from && e->mixDuration > 0) progress = std::clamp(e->mixTime / e->mixDuration, 0.0f, 1.0f);
        else { transition = -1; progress = -1; }
    }
    if (transition >= 0) {
        const int at = activeTransition();
        if (at < 0 || !m.transitions[at].interruptible) return; // the crossfade finishes first
    }
    const SmState& s = m.states[cur];
    for (int pass = 0; pass < 2; pass++) // Any State transitions first, then the current state's, each in list order
        for (int i = 0; i < (int)m.transitions.size(); i++) {
            const SmTransition& t = m.transitions[i];
            if (pass == 0 ? !t.anyState : (t.anyState || t.from != current)) continue;
            const int to = m.findState(t.to);
            if (to < 0 || (t.anyState && to == cur)) continue;
            if (t.hasExitTime && !exitTimeReached(t, s)) continue;
            if (!conditionsPass(t)) continue;
            for (const SmCondition& c : t.conditions)
                if (c.op == SmOp::Triggered) values[c.param] = 0; // a trigger is used up by the transition it fires
            enter(to, i, st);
            return;
        }
}

} // namespace osteon
