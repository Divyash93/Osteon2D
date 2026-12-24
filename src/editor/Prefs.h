// The choices of the Settings dialog that only change how the editor looks and feels. Nothing here is saved in a project
// or reaches an exported file. `each` lists them once: loading, saving and their limits all follow from it.
#pragma once
#include <algorithm>
#include <cmath>
#include <map>
#include <ostream>
#include <string>

namespace osteon {

struct Prefs {
    // User interface
    int fontSize = 1;        // 0 small, 1 medium, 2 large
    int fewerTicks = 1;      // ruler steps of 1, 2, 5, 10...; off: steps that divide a second evenly
    int toolbarAnimate = 1, toolbarSetup = 1; // the tool panels' place: 0 left, 1 centre, 2 right
    int toolbarLabels = 0;   // 0 automatic, 1 always, 2 never
    int treeColors = 1;
    // Viewport
    int background = 0;      // 0 checkers, 1 one colour, 2 gradient
    int checkerSize = 50;    // world units
    int backfaceCulling = 0;
    int boneScale = 100;     // percent
    int breadcrumbs = 20;    // parents named above the tool panels
    int highlight = 1, highlightSmooth = 1;
    int missingImages = 1;
    int msaa = 0;            // samples: 0, 2, 4 or 8
    int pixelGrid = 0;
    int smoothing = 10;      // 0 nearest .. 10 linear
    int anisotropic = 1, keepEdges = 0;
    // Behavior
    int curveLastChosen = 0; // new keys take the curve last given to a key
    int deleteConfirm = 0;
    int doubleClick = 1;
    int uiAnimations = 1;
    int middlePans = 1;      // off: the middle button draws a selection box
    int panMomentum = 1;
    int smoothScroll = 1;
    int tooltips = 1;
    int zoomToMouse = 1;
    // Dopesheet, Graph
    int dopeBoxPause = 0, dopeJumpFrame = 1, dopeJumpKey = 1;
    int graphBoxPause = 0, graphDragEdit = 1, graphJumpFrame = 0, graphJumpKey = 1;

    template <class F> void each(F&& f) { // name in settings.txt, value, lowest, highest
        f("fontSize", fontSize, 0, 2); f("fewerTicks", fewerTicks, 0, 1);
        f("toolbarAnimate", toolbarAnimate, 0, 2); f("toolbarSetup", toolbarSetup, 0, 2); f("toolbarLabels", toolbarLabels, 0, 2);
        f("treeColors", treeColors, 0, 1);
        f("background", background, 0, 2); f("checkerSize", checkerSize, 5, 200); f("backfaceCulling", backfaceCulling, 0, 1);
        f("boneScale", boneScale, 25, 300); f("breadcrumbs", breadcrumbs, 0, 20);
        f("highlight", highlight, 0, 1); f("highlightSmooth", highlightSmooth, 0, 1); f("missingImages", missingImages, 0, 1);
        f("msaa", msaa, 0, 8); f("pixelGrid", pixelGrid, 0, 1); f("smoothing", smoothing, 0, 10);
        f("anisotropic", anisotropic, 0, 1); f("keepEdges", keepEdges, 0, 1);
        f("curveLastChosen", curveLastChosen, 0, 1); f("deleteConfirm", deleteConfirm, 0, 1); f("doubleClick", doubleClick, 0, 1);
        f("uiAnimations", uiAnimations, 0, 1); f("middlePans", middlePans, 0, 1); f("panMomentum", panMomentum, 0, 1);
        f("smoothScroll", smoothScroll, 0, 1); f("tooltips", tooltips, 0, 1); f("zoomToMouse", zoomToMouse, 0, 1);
        f("dopeBoxPause", dopeBoxPause, 0, 1); f("dopeJumpFrame", dopeJumpFrame, 0, 1); f("dopeJumpKey", dopeJumpKey, 0, 1);
        f("graphBoxPause", graphBoxPause, 0, 1); f("graphDragEdit", graphDragEdit, 0, 1);
        f("graphJumpFrame", graphJumpFrame, 0, 1); f("graphJumpKey", graphJumpKey, 0, 1);
    }

    void load(const std::map<std::string, std::string>& kv) { // unknown or damaged values keep what is there
        each([&](const char* key, int& v, int lo, int hi) {
            auto it = kv.find(key);
            if (it == kv.end()) return;
            try { v = std::clamp(std::stoi(it->second), lo, hi); } catch (...) {}
        });
        if (msaa != 2 && msaa != 4 && msaa != 8) msaa = 0;
    }
    void save(std::ostream& o) const {
        Prefs copy = *this;
        copy.each([&](const char* key, int& v, int, int) { o << key << ' ' << v << '\n'; });
    }
};

inline Prefs gPrefs;

/** The steps of a frame ruler: a line every `minor` frames, a number every `label`. */
struct TickSteps { int minor = 1, label = 10; };

/** fewer: steps of 1, 2, 5, 10, 20... Otherwise steps that divide a second (fps) evenly, then whole seconds. */
inline TickSteps tickSteps(float pixelsPerFrame, float fps, bool fewer, float uiScale = 1) {
    const int second = std::max(1, (int)std::lround(fps));
    auto next = [&](int s) { // the step after s
        if (fewer) {
            int unit = 1;
            while (unit * 10 <= s) unit *= 10;
            const int lead = s / unit;
            return lead < 2 ? unit * 2 : lead < 5 ? unit * 5 : unit * 10;
        }
        if (s >= second) return s * 2;
        for (s++; second % s; s++) {}
        return s;
    };
    const float px = std::max(0.01f, pixelsPerFrame) / std::max(0.1f, uiScale);
    TickSteps t{1, 1};
    while (t.minor * px < (fewer ? 8.0f : 6.0f) && t.minor < 1 << 20) t.minor = next(t.minor);
    t.label = t.minor;
    while ((t.label * px < (fewer ? 72.0f : 36.0f) || t.label % t.minor) && t.label < 1 << 24) t.label = next(t.label);
    return t;
}

} // namespace osteon
