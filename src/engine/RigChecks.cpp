#include "RigChecks.h"
#include <algorithm>
#include <functional>

namespace osteon {

namespace {

/** A constraint's place in the graph: the bones whose world transform it changes, and the bones it reads. */
struct Node {
    std::string name;
    std::vector<char> moves;
    std::vector<int> reads;
};

bool animatesBone(TimelineType t) { return t <= TimelineType::Inherit; }

} // namespace

std::vector<std::vector<std::string>> findConstraintLoops(const SkeletonData& d) {
    const int boneCount = (int)d.bones.size();
    std::vector<Node> nodes;
    auto add = [&](const std::string& name, const std::vector<int>& bones, std::vector<int> reads) {
        Node n;
        n.name = name;
        n.moves.assign(d.bones.size(), 0);
        for (int b : bones) if (b >= 0 && b < boneCount) n.moves[b] = 1;
        for (int i = 0; i < boneCount; i++) // children move along; parents come first
            if (d.bones[i].parent >= 0 && n.moves[d.bones[i].parent]) n.moves[i] = 1;
        for (int b : reads) if (b >= 0 && b < boneCount) n.reads.push_back(b);
        nodes.push_back(std::move(n));
    };
    for (const auto& c : d.ik) add(c.name, c.bones, {c.target});
    for (const auto& c : d.transforms) add(c.name, c.bones, {c.target});
    for (const auto& c : d.paths) {
        std::vector<int> reads;
        if (c.target >= 0 && c.target < (int)d.slots.size()) {
            reads.push_back(d.slots[c.target].bone);
            for (const Skin& s : d.skins)
                if (auto it = s.attachments.find(c.target); it != s.attachments.end())
                    for (const auto& [n, a] : it->second)
                        if (a.type == AttachmentType::Path) // a weighted path follows its bones: [count, bone, ...] per vertex
                            for (size_t i = 0; i < a.bones.size(); i += (size_t)std::max(0, a.bones[i]) + 1)
                                for (int k = 1; k <= a.bones[i] && i + k < a.bones.size(); k++) reads.push_back(a.bones[i + k]);
        }
        add(c.name, c.bones, reads);
    }
    for (const auto& c : d.sliders) {
        if (c.bone < 0) continue;
        std::vector<int> bones;
        const int an = d.findAnimation(c.animation);
        if (an >= 0)
            for (const Timeline& t : d.animations[an].timelines)
                if (animatesBone(t.type)) bones.push_back(t.target);
        add(c.name, bones, {c.bone});
    }
    // An edge a -> b: b reads a bone that a moves. Every group of nodes that can all reach each other is a circle.
    const int n = (int)nodes.size();
    std::vector<std::vector<int>> next(n);
    for (int a = 0; a < n; a++)
        for (int b = 0; b < n; b++)
            if (std::any_of(nodes[b].reads.begin(), nodes[b].reads.end(), [&](int r) { return nodes[a].moves[r] != 0; })) next[a].push_back(b);
    std::vector<int> index(n, -1), low(n, 0), stack;
    std::vector<char> onStack(n, 0);
    std::vector<std::vector<std::string>> out;
    int counter = 0;
    std::function<void(int)> visit = [&](int v) { // Tarjan's strongly connected components
        index[v] = low[v] = counter++;
        stack.push_back(v);
        onStack[v] = 1;
        for (int w : next[v]) {
            if (index[w] < 0) { visit(w); low[v] = std::min(low[v], low[w]); }
            else if (onStack[w]) low[v] = std::min(low[v], index[w]);
        }
        if (low[v] != index[v]) return;
        std::vector<int> group;
        int w;
        do { w = stack.back(); stack.pop_back(); onStack[w] = 0; group.push_back(w); } while (w != v);
        if (group.size() == 1 && std::find(next[v].begin(), next[v].end(), v) == next[v].end()) return;
        std::sort(group.begin(), group.end());
        std::vector<std::string> names;
        for (int g : group) names.push_back(nodes[g].name);
        out.push_back(std::move(names));
    };
    for (int v = 0; v < n; v++) if (index[v] < 0) visit(v);
    return out;
}

std::vector<std::string> missingInGameRuntimes(const SkeletonData& d) {
    std::vector<std::string> out;
    auto list = [](const std::vector<std::string>& names) {
        std::string s;
        for (size_t i = 0; i < names.size() && i < 3; i++) s += (i ? ", " : "") + names[i];
        return names.size() > 3 ? s + ", ..." : s;
    };
    auto report = [&](const char* what, const std::vector<std::string>& names, const char* effect) {
        if (!names.empty()) out.push_back(std::string(what) + " do not play in games yet (" + list(names) + "): " + effect);
    };
    std::vector<std::string> names;
    for (const auto& c : d.paths) names.push_back(c.name);
    report("Path constraints", names, "their bones keep the pose of the keys");
    names.clear();
    for (const auto& c : d.sliders) names.push_back(c.name);
    report("Slider constraints", names, "their animation is not applied");
    names.clear();
    for (const auto& c : d.transforms) if (c.mapped) names.push_back(c.name);
    report("Property links of transform constraints", names, "each property is copied to the same property instead");
    return out;
}

} // namespace osteon
