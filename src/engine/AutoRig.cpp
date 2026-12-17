#include "AutoRig.h"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace osteon {

namespace {

enum class Role { None, Detail, HeadChild, Head, Torso };

std::vector<std::string> tokens(const std::string& name) {
    std::vector<std::string> out;
    std::string cur;
    for (unsigned char c : name) {
        if (std::isalpha(c)) cur += (char)std::tolower(c);
        else if (!cur.empty()) { out.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// A token matches a keyword when equal (or a plural of it); keywords of 4+ letters also match inside joined words
// ("lefteye" does not, "righteyebrow" does, "rightshoulder" does for "shoulder").
bool matches(const std::vector<std::string>& toks, std::initializer_list<const char*> keys) {
    for (auto& t : toks)
        for (const char* k : keys) {
            std::string kw = k;
            if (t == kw || t == kw + "s" || t == kw + "es") return true;
            if (kw.size() >= 4 && t.find(kw) != std::string::npos) return true;
        }
    return false;
}

Role roleOf(const std::string& name) {
    auto t = tokens(name);
    if (matches(t, {"eye", "pupil", "iris", "brow", "eyebrow", "mouth", "lip", "nose", "teeth", "tooth", "blush", "lash",
                    "eyelash", "freckle", "mustache", "moustache", "glasses", "cheek", "tongue"}))
        return Role::Detail;
    if (matches(t, {"hair", "ear", "hat", "horn", "helmet", "ponytail", "bang", "fringe", "braid", "antenna"})) return Role::HeadChild;
    if (matches(t, {"head", "face", "skull"})) return Role::Head;
    if (matches(t, {"torso", "body", "chest", "trunk", "belly", "shirt", "coat", "jacket", "spine", "abdomen"})) return Role::Torso;
    return Role::None;
}

struct Box {
    float x0, y0, x1, y1;
    float w() const { return std::max(0.0f, x1 - x0); }
    float h() const { return std::max(0.0f, y1 - y0); }
    float area() const { return std::max(w() * h(), 1e-6f); }
    Vec2 center() const { return {(x0 + x1) / 2, (y0 + y1) / 2}; }
    Box grow(float m) const { return {x0 - m, y0 - m, x1 + m, y1 + m}; }
    bool contains(Vec2 p) const { return p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1; }
    Vec2 clamp(Vec2 p) const { return {std::clamp(p.x, x0, x1), std::clamp(p.y, y0, y1)}; }
};

Box intersect(const Box& a, const Box& b) { return {std::max(a.x0, b.x0), std::max(a.y0, b.y0), std::min(a.x1, b.x1), std::min(a.y1, b.y1)}; }
bool overlaps(const Box& a, const Box& b) { return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1; }

float gap(const Box& a, const Box& b) {
    float dx = std::max({0.0f, a.x0 - b.x1, b.x0 - a.x1});
    float dy = std::max({0.0f, a.y0 - b.y1, b.y0 - a.y1});
    return std::sqrt(dx * dx + dy * dy);
}

std::string boneName(const std::string& layer, const char* fallback) {
    size_t b = layer.find_first_not_of(" \t"), e = layer.find_last_not_of(" \t");
    return b == std::string::npos ? fallback : layer.substr(b, e - b + 1);
}

} // namespace

AutoRigPlan planAutoRig(const std::vector<AutoRigPart>& parts, const AutoRigOptions& opt) {
    AutoRigPlan plan;
    const int n = (int)parts.size();
    if (n == 0) { plan.error = "There are no image parts to rig"; return plan; }
    std::vector<Box> box(n);
    Box all{1e30f, 1e30f, -1e30f, -1e30f};
    for (int i = 0; i < n; i++) {
        const auto& p = parts[i];
        box[i] = {std::min(p.x0, p.x1), std::min(p.y0, p.y1), std::max(p.x0, p.x1), std::max(p.y0, p.y1)};
        all = {std::min(all.x0, box[i].x0), std::min(all.y0, box[i].y0), std::max(all.x1, box[i].x1), std::max(all.y1, box[i].y1)};
    }
    const float m = opt.margin * std::max({all.h(), all.w(), 1.0f});
    std::vector<Role> role(n);
    for (int i = 0; i < n; i++) role[i] = roleOf(parts[i].name);

    // The torso: named, else the biggest part near the middle, else the biggest part that is not a face detail.
    int torso = -1;
    for (int i = 0; i < n; i++)
        if (role[i] == Role::Torso && (torso < 0 || box[i].area() > box[torso].area())) torso = i;
    if (torso < 0) {
        const float cx = all.center().x;
        for (int i = 0; i < n; i++)
            if (role[i] == Role::None && std::fabs(box[i].center().x - cx) <= 0.2f * all.w() + 1e-3f &&
                (torso < 0 || box[i].area() > box[torso].area()))
                torso = i;
    }
    if (torso < 0)
        for (int i = 0; i < n; i++)
            if (role[i] != Role::Detail && (torso < 0 || box[i].area() > box[torso].area())) torso = i;
    if (torso < 0) torso = 0;
    plan.torso = torso;

    // Parts without a bone of their own: face details (by name) and small parts lying inside a bigger one.
    std::vector<int> container(n, -1);
    for (int i = 0; i < n; i++) {
        if (i == torso) continue;
        if (role[i] == Role::Detail) {
            const Vec2 c = box[i].center();
            int best = -1;
            for (int j = 0; j < n; j++)
                if (j != i && role[j] != Role::Detail && box[j].grow(m).contains(c) && (best < 0 || box[j].area() < box[best].area())) best = j;
            if (best < 0) // nothing under it: the nearest part
                for (int j = 0; j < n; j++)
                    if (j != i && role[j] != Role::Detail && (best < 0 || gap(box[i], box[j]) < gap(box[i], box[best]))) best = j;
            container[i] = best >= 0 ? best : torso;
        } else if (role[i] == Role::None) {
            int best = -1;
            for (int j = 0; j < n; j++) {
                if (j == i || role[j] == Role::Detail || !(box[i].area() < 0.35f * box[j].area())) continue;
                if (intersect(box[i], box[j]).area() >= 0.85f * box[i].area() && (best < 0 || box[j].area() < box[best].area())) best = j;
            }
            container[i] = best;
        }
    }
    int head = -1;
    for (int i = 0; i < n; i++)
        if (role[i] == Role::Head && container[i] < 0 && (head < 0 || box[i].area() > box[head].area())) head = i;

    // Join the parts outward from the torso.
    std::vector<int> parent(n, -1), order;
    std::vector<bool> joined(n, false);
    std::vector<Vec2> joint(n);
    joined[torso] = true;
    auto structural = [&](int i) { return container[i] < 0; };
    for (;;) {
        int bu = -1, ba = -1;
        float bestScore = 0, bestGap = 1e30f;
        bool anyLeft = false;
        for (int u = 0; u < n; u++) {
            if (joined[u] || !structural(u)) continue;
            anyLeft = true;
            const bool toHead = role[u] == Role::HeadChild && head >= 0 && u != head;
            if (toHead && !joined[head]) continue; // waits for the head
            for (int a = 0; a < n; a++) {
                if (!joined[a] || (toHead && a != head)) continue;
                Box c = intersect(box[u].grow(m), box[a].grow(m));
                float score = (c.w() > 0 && c.h() > 0) ? c.w() * c.h() / std::min(box[u].area(), box[a].area()) : 0;
                if (toHead) score += 1e6f;
                float g = gap(box[u], box[a]);
                if (score > bestScore || (score == bestScore && bestScore == 0 && g < bestGap)) {
                    bestScore = score; bestGap = g; bu = u; ba = a;
                }
            }
        }
        if (bu < 0) {
            if (!anyLeft) break;
            // Only head children wait, and the head never joined: let them join anything.
            for (int i = 0; i < n; i++)
                if (role[i] == Role::HeadChild) role[i] = Role::None;
            head = -1;
            continue;
        }
        Box c = intersect(box[bu].grow(m), box[ba].grow(m));
        joint[bu] = (c.w() > 0 && c.h() > 0) ? box[bu].clamp(c.center()) : box[bu].clamp(box[ba].center());
        parent[bu] = ba;
        joined[bu] = true;
        order.push_back(bu);
    }

    // Bones: hips and torso, then one per joined part.
    const Box& tb = box[torso];
    const Vec2 hipsAt{tb.center().x, tb.y0};
    plan.bones.push_back({"hips", -1, hipsAt, {hipsAt.x, hipsAt.y + std::max(1.0f, 0.25f * tb.h())}});
    plan.bones.push_back({role[torso] == Role::Torso ? boneName(parts[torso].name, "torso") : "torso", 0, hipsAt,
                          {hipsAt.x, std::max(tb.y1, hipsAt.y + 1)}});
    plan.partBone.assign(n, -1);
    plan.partBone[torso] = 1;
    for (int u : order) {
        const Box& b = box[u];
        const Vec2 j = joint[u];
        int pb = plan.partBone[parent[u]];
        if (parent[u] == torso) pb = j.y < tb.y0 + 0.35f * tb.h() ? 0 : 1;
        // The bone runs from the joint to the farthest edge of the part, along the joint's row or column.
        const Vec2 ends[4] = {{b.x0, j.y}, {b.x1, j.y}, {j.x, b.y0}, {j.x, b.y1}};
        Vec2 e = ends[0];
        for (const Vec2& c : ends)
            if ((c - j).len() > (e - j).len()) e = c;
        if ((e - j).len() < 1) e = {j.x, j.y + 1};
        plan.partBone[u] = (int)plan.bones.size();
        plan.bones.push_back({boneName(parts[u].name, "bone"), pb, j, e});
    }
    for (int i = 0; i < n; i++) { // parts riding on another part's bone
        int c = i, guard = 0;
        while (container[c] >= 0 && guard++ < n) c = container[c];
        if (plan.partBone[i] < 0) plan.partBone[i] = plan.partBone[c] >= 0 ? plan.partBone[c] : 1;
    }
    plan.partParent = parent;

    // IK on two-part limbs: legs hang from the hips, arms from the torso (chains holding the head or its hair are not arms).
    for (int p : order) {
        if (parent[p] != torso) continue;
        int child = -1, kids = 0;
        for (int c : order)
            if (parent[c] == p) { child = c; kids++; }
        if (kids != 1) continue;
        const int pb = plan.partBone[p], cb = plan.partBone[child];
        const bool fromHips = plan.bones[pb].parent == 0;
        bool headChain = false;
        for (int c : {p, child}) headChain |= c == head || role[c] == Role::Head || role[c] == Role::HeadChild;
        for (int c : order) // the head hanging further down this chain
            for (int q = c; q >= 0 && q != torso; q = parent[q])
                if (q == p && (c == head || role[c] == Role::Head)) headChain = true;
        if (headChain) continue;
        if (fromHips ? !opt.legIk : !opt.armIk) continue;
        plan.ik.push_back({plan.bones[pb].name + " ik", pb, cb, plan.bones[cb].end});
    }
    return plan;
}

} // namespace osteon
