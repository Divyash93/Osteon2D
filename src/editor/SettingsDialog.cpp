// The Settings dialog, laid out like Spine's: a page list on the left, rows of title + description + control on the right,
// Credits / Defaults / Save / Cancel along the bottom. Edits are made on a copy and applied by Save.
#include "App.h"
#include "Icons.h"
#include "Util.h"
#include <map>
#include <sstream>

namespace osteon {

namespace {

struct Draft {
    bool light = false;
    int language = 0; // Lang
    bool autosave = true;
    int autosaveSeconds = 30;
    bool audio = true;
    bool splash = true, home = true, updates = true;
    int historyKeep = 10;
    int defaultFps = 30;
    int dopeRow = 23;
    int treeIndent = 14;
    int gizmoSize = 2;
    int uiPercent = 100;
    Color bgA{0.318f, 0.318f, 0.318f, 1}, bgB{0.337f, 0.337f, 0.337f, 1};
    bool axes = true, imageNames = false, rulers = false;
    bool selBones = true, selImages = true, selOthers = true;
    bool ghosting = false;
    int ghostFrames = 3, ghostStep = 2;
    float ghostAlpha = 0.35f;
    bool ghostAtKeys = false;
    int ghostSides = 0;
    Color ghostBefore{0.55f, 0.75f, 1, 1}, ghostAfter{1, 0.65f, 0.55f, 1};
    int panelOpacity = 80;
    int toolPanelSize = 2;
    bool autoKeyDefault = false;
    bool startHints = true;
    int newKeyCurve = 0;
    bool watchLayered = true;
    ImVec4 meshDot{1.0f, 1.0f, 1.0f, 0.90f}, meshVertex{1.0f, 0.78f, 0.16f, 1.0f};
    Color boneColor{0x98 / 255.0f, 0x98 / 255.0f, 0x98 / 255.0f, 1};
};

enum Page { kFiles, kGeneral, kInterface, kViewport, kDopesheet, kPageCount };

const ImVec4 kTeal(0.53f, 0.82f, 0.86f, 1);

// True while the canvas colours are still one of the two themes' defaults (so a theme change may swap them).
bool isThemeDefaultBg(const Color& a, const Color& b) {
    auto isNear = [](const Color& c, float r, float g, float bl) { return std::fabs(c.r - r) < 0.003f && std::fabs(c.g - g) < 0.003f && std::fabs(c.b - bl) < 0.003f; };
    return (isNear(a, 0.318f, 0.318f, 0.318f) && isNear(b, 0.337f, 0.337f, 0.337f)) || (isNear(a, 0.74f, 0.74f, 0.74f) && isNear(b, 0.79f, 0.79f, 0.79f));
}

} // namespace

// ---- persistence (settings.txt: key value per line) ----

void Editor::loadSettingsFile() {
    std::string text;
    if (!readTextFile(joinPath(appDataDir(), "settings.txt"), text)) return;
    std::map<std::string, std::string> kv;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        size_t sp = line.find(' ');
        if (sp != std::string::npos) kv[line.substr(0, sp)] = line.substr(sp + 1);
    }
    auto num = [&](const char* key, float def) { auto it = kv.find(key); if (it == kv.end()) return def; try { return std::stof(it->second); } catch (...) { return def; } };
    auto flag = [&](const char* key, bool def) { return num(key, def ? 1.0f : 0.0f) != 0; };
    if (auto it = kv.find("language"); it != kv.end()) {
        std::string code = it->second;
        while (!code.empty() && (code.back() == '\r' || code.back() == ' ')) code.pop_back();
        setLanguage(langFromCode(code));
    }
    autosaveEnabled = flag("autosave", autosaveEnabled);
    autosaveSeconds = std::max(5, std::min(600, (int)num("autosaveSeconds", (float)autosaveSeconds)));
    audioEnabled = flag("audio", audioEnabled);
    splash.enabled = flag("splash", splash.enabled);
    homeOnStart = flag("home", homeOnStart);
    checkUpdates = flag("updates", checkUpdates);
    showStartHints = flag("startHints", showStartHints);
    Document::newKeyCurve = (CurveType)std::max(0, std::min(2, (int)num("newKeyCurve", (float)Document::newKeyCurve)));
    historyKeep = std::max(0, std::min(50, (int)num("historyKeep", (float)historyKeep)));
    Document::defaultFps = std::max(1, std::min(240, (int)num("defaultFps", (float)Document::defaultFps)));
    dopeRowHeight = std::max(14, std::min(60, (int)num("dopeRow", (float)dopeRowHeight)));
    treeIndent = std::max(4, std::min(40, (int)num("treeIndent", (float)treeIndent)));
    gizmoSize = std::max(1, std::min(4, (int)num("gizmoSize", (float)gizmoSize)));
    uiPercent = std::max(75, std::min(150, (int)num("uiPercent", (float)uiPercent)));
    meshSoft = flag("meshSoft", meshSoft);
    meshSoftRadius = std::max(2.0f, std::min(150.0f, num("meshSoftRadius", meshSoftRadius)));
    showAxes = flag("axes", showAxes); showImageNames = flag("imageNames", showImageNames); showRulers = flag("rulers", showRulers);
    selectBones = flag("selBones", selectBones); selectImages = flag("selImages", selectImages); selectOthers = flag("selOthers", selectOthers);
    ghosting = flag("ghosting", ghosting);
    ghostFrames = std::max(1, std::min(8, (int)num("ghostFrames", (float)ghostFrames)));
    ghostStep = std::max(1, std::min(10, (int)num("ghostStep", (float)ghostStep)));
    ghostAlpha = std::max(0.05f, std::min(1.0f, num("ghostAlpha", ghostAlpha)));
    ghostAtKeys = flag("ghostAtKeys", ghostAtKeys);
    ghostSides = std::max(0, std::min(2, (int)num("ghostSides", (float)ghostSides)));
    if (kv.count("ghostBr")) ghostBefore = Color(num("ghostBr", ghostBefore.r), num("ghostBg", ghostBefore.g), num("ghostBb", ghostBefore.b), 1);
    if (kv.count("ghostAr")) ghostAfter = Color(num("ghostAr", ghostAfter.r), num("ghostAg", ghostAfter.g), num("ghostAb", ghostAfter.b), 1);
    toolPanelSize = std::max(1, std::min(3, (int)num("toolPanelSize", (float)toolPanelSize)));
    panelOpacity = std::max(20, std::min(100, (int)num("panelOpacity", (float)panelOpacity)));
    autoKeyDefault = num("autoKeyDefault", autoKeyDefault ? 1.f : 0.f) != 0;
    watchLayered = flag("watchLayered", watchLayered);
    if (kv.count("boneR")) boneDefaultColor = Color(num("boneR", boneDefaultColor.r), num("boneG", boneDefaultColor.g), num("boneB", boneDefaultColor.b), 1);
    lineBonesAll = flag("lineBones", lineBonesAll);
    showBoxes = flag("showBoxes", showBoxes);
    if (kv.count("bgAr")) bgA = Color(num("bgAr", bgA.r), num("bgAg", bgA.g), num("bgAb", bgA.b), 1);
    if (kv.count("bgBr")) bgB = Color(num("bgBr", bgB.r), num("bgBg", bgB.g), num("bgBb", bgB.b), 1);
}

void Editor::saveSettingsFile() const {
    std::ostringstream o;
    o << "language " << langInfo(language()).code << "\nautosave " << autosaveEnabled << "\nautosaveSeconds " << autosaveSeconds << "\naudio " << audioEnabled << "\nsplash " << splash.enabled << "\nhome " << homeOnStart << "\nupdates " << checkUpdates << "\nhistoryKeep " << historyKeep << "\ndefaultFps " << Document::defaultFps
      << "\ndopeRow " << dopeRowHeight << "\ntreeIndent " << treeIndent << "\ngizmoSize " << gizmoSize << "\naxes " << showAxes << "\nimageNames " << showImageNames << "\nrulers " << showRulers
      << "\nselBones " << selectBones << "\nselImages " << selectImages << "\nselOthers " << selectOthers << "\nghosting " << ghosting
      << "\nghostFrames " << ghostFrames << "\nghostStep " << ghostStep << "\nghostAlpha " << ghostAlpha << "\nghostAtKeys " << ghostAtKeys << "\nghostSides " << ghostSides
      << "\nghostBr " << ghostBefore.r << "\nghostBg " << ghostBefore.g << "\nghostBb " << ghostBefore.b << "\nghostAr " << ghostAfter.r << "\nghostAg " << ghostAfter.g << "\nghostAb " << ghostAfter.b << "\npanelOpacity " << panelOpacity << "\nautoKeyDefault " << (autoKeyDefault ? 1 : 0)
      << "\nbgAr " << bgA.r << "\nbgAg " << bgA.g << "\nbgAb " << bgA.b << "\nbgBr " << bgB.r << "\nbgBg " << bgB.g << "\nbgBb " << bgB.b
      << "\nboneR " << boneDefaultColor.r << "\nboneG " << boneDefaultColor.g << "\nboneB " << boneDefaultColor.b << "\nlineBones " << lineBonesAll << "\nshowBoxes " << showBoxes << "\nwatchLayered " << watchLayered
      << "\nstartHints " << showStartHints << "\nnewKeyCurve " << (int)Document::newKeyCurve << "\nuiPercent " << uiPercent << "\ntoolPanelSize " << toolPanelSize << "\nmeshSoft " << meshSoft << "\nmeshSoftRadius " << meshSoftRadius << "\n";
    writeTextFile(joinPath(appDataDir(), "settings.txt"), o.str());
}

void Editor::syncUiScale() {
    const float want = displayScale * uiPercent / 100.0f;
    if (std::fabs(want - uiScale) < 1e-4f) return;
    uiScale = want;
    applyUiTheme(uiScale, gLightUi);
    applyTreeIndent();
}

void Editor::applyTreeIndent() { ImGui::GetStyle().IndentSpacing = treeIndent * uiScale; }

// ---- the dialog ----

void Editor::settingsDialog() {
    // The window grows and shrinks with the UI scale, but always fits the screen so Save stays in reach.
    const ImVec2 room(ImGui::GetMainViewport()->WorkSize.x * 0.92f, ImGui::GetMainViewport()->WorkSize.y * 0.85f);
    static float sizedFor = 0;
    ImGui::SetNextWindowSize(ImVec2(std::min(820 * uiScale, room.x), std::min(620 * uiScale, room.y)), sizedFor != 0 && sizedFor != uiScale ? ImGuiCond_Always : ImGuiCond_FirstUseEver);
    sizedFor = uiScale;
    ImGui::SetNextWindowSizeConstraints(ImVec2(std::min(700 * uiScale, room.x), std::min(460 * uiScale, room.y)), ImVec2(1e9f, 1e9f));
    if (!ImGui::Begin(trWindow("Settings"), &showSettings, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) { ImGui::End(); return; }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Settings"));
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 30 * uiScale);
    if (iconOnlyButton("##setclose", Icon::Delete, false, 24 * uiScale, "Close")) showSettings = false;
    ImGui::Separator();
    static Draft d;
    static bool open = false;
    static int page = kInterface;
    if (!open) { // a fresh copy of the current settings each time the dialog opens
        open = true;
        d.light = gLightUi; d.language = (int)language(); d.autosave = autosaveEnabled; d.autosaveSeconds = autosaveSeconds; d.audio = audioEnabled; d.splash = splash.enabled; d.home = homeOnStart; d.updates = checkUpdates; d.historyKeep = historyKeep;
        d.defaultFps = Document::defaultFps; d.dopeRow = dopeRowHeight; d.treeIndent = treeIndent; d.gizmoSize = gizmoSize; d.uiPercent = uiPercent; d.bgA = bgA; d.bgB = bgB;
        d.axes = showAxes; d.imageNames = showImageNames; d.rulers = showRulers;
        d.selBones = selectBones; d.selImages = selectImages; d.selOthers = selectOthers;
        d.ghosting = ghosting; d.ghostFrames = ghostFrames; d.ghostStep = ghostStep; d.ghostAlpha = ghostAlpha; d.ghostAtKeys = ghostAtKeys; d.ghostSides = ghostSides; d.ghostBefore = ghostBefore; d.ghostAfter = ghostAfter; d.panelOpacity = panelOpacity; d.toolPanelSize = toolPanelSize; d.autoKeyDefault = autoKeyDefault; d.watchLayered = watchLayered; d.startHints = showStartHints; d.newKeyCurve = (int)Document::newKeyCurve; d.meshDot = meshDotColor; d.boneColor = boneDefaultColor; d.meshVertex = meshSelColor;
    }
    const float u = uiScale;

    // ---- page list ----
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * u, 14 * u));
    ImGui::BeginChild("##setpages", ImVec2(170 * u, -40 * u), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    auto group = [&](const char* title) { ImGui::Dummy(ImVec2(0, 3 * u)); ImGui::TextUnformatted(title); };
    auto entry = [&](const char* title, int p, float indent) {
        ImGui::Indent(indent * u);
        if (ImGui::Selectable(title, page == p)) page = p;
        ImGui::Unindent(indent * u);
    };
    group(tr("Application"));
    entry(tr("Files"), kFiles, 12); entry(tr("General"), kGeneral, 12); entry(tr("User interface"), kInterface, 12);
    entry(tr("Viewport"), kViewport, 0);
    group(tr("Behavior"));
    entry(tr("Dopesheet"), kDopesheet, 12);
    ImGui::EndChild();
    ImGui::SameLine();

    // ---- rows ----
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28 * u, 16 * u));
    ImGui::BeginChild("##setrows", ImVec2(0, -40 * u), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();
    static const char* titles[] = {"Files", "General", "User interface", "Viewport", "Dopesheet"};
    ImGui::TextColored(kTeal, "%s", tr(titles[page]));
    ImGui::Separator();
    const float controlX = std::max(180.0f * u, ImGui::GetContentRegionAvail().x - 228 * u);
    auto row = [&](const char* title, const char* desc, auto control) {
        ImGui::Dummy(ImVec2(0, 3 * u));
        ImVec2 top = ImGui::GetCursorScreenPos();
        ImGui::TextUnformatted(title);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::vec(theme::hex(theme::kTextSecondary)));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + controlX - 16 * u);
        ImGui::TextWrapped("%s", desc);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        ImVec2 after = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(ImVec2(top.x + controlX, top.y));
        ImGui::SetNextItemWidth(190 * u);
        control();
        if (ImGui::GetCursorScreenPos().y < after.y) ImGui::SetCursorScreenPos(after);
        ImGui::Dummy(ImVec2(0, 2 * u));
    };
    auto check = [&](const char* id, bool& v) { ImGui::Checkbox(id, &v); };

    switch (page) {
    case kFiles:
        row(tr("Auto-save"), tr("Keeps a recovery copy of unsaved work. If Osteon closes unexpectedly it offers to restore it the next time it starts."), [&] { check("##autosave", d.autosave); });
        row(tr("Auto-save interval"), tr("Seconds between recovery copies while there are unsaved changes."), [&] { ImGui::BeginDisabled(!d.autosave); sliderInt("##autosecs", &d.autosaveSeconds, 5, 600, "%d"); ImGui::EndDisabled(); });
        row(tr("Settings folder"), tr("Where Osteon keeps its settings, layouts, recovery copies and crash reports."), [&] { if (ImGui::Button(tr("Open folder"), ImVec2(190 * u, 0))) openInExplorer(appDataDir()); });
        row(tr("Live reload of imported images"), tr("When a PSD, Aseprite or Krita file you imported is saved again, Osteon reads it and updates the images: changed layers, their size and place, and new layers. Turn it off to reload only from File > Reload Linked Images."), [&] { check("##watchlayered", d.watchLayered); });
        row(tr("Project history"), tr("How many saved versions of each project to keep. Every save stores a copy of the project file, and File > Project History can bring an older one back. Only the project file is copied, not the images. 0 turns it off."), [&] { sliderInt("##historykeep", &d.historyKeep, 0, 50, "%d"); });
        break;
    case kGeneral:
        row(tr("Play event audio"), tr("Play an event's audio file when the playhead passes its key during playback in Animate mode."), [&] { check("##audio", d.audio); });
        row(tr("Splash screen"), tr("Show the Osteon splash screen when the program starts. It closes by itself, or when you click or press a key."), [&] { check("##splash", d.splash); });
        row(tr("Home window"), tr("Open the Home window after the splash, with your recent projects and links to the guide, the source and the docs. You can also open it from Help > Home."), [&] { check("##home", d.home); });
        row(tr("Start hints"), tr("In an empty project, show how to add images and bones."), [&] { check("##starthints", d.startHints); });
        row(tr("Check for updates"), tr("When Osteon starts, ask GitHub whether a newer version has been released. Only the version number is read; nothing about you or your projects is sent."), [&] { check("##updates", d.updates); });
        row(tr("Window layout"), tr("Puts every panel back where it started for the current mode."), [&] { if (ImGui::Button(tr("Reset layout"), ImVec2(190 * u, 0))) resetLayout = resetToolbarPanels = true; });
        break;
    case kInterface:
        row(tr("Theme"), tr("The colour scheme of the user interface. The canvas checkerboard follows it unless you change it in Viewport."), [&] {
            static const char* themes[] = {"Dark", "Light"};
            int t = d.light ? 1 : 0;
            if (ImGui::BeginCombo("##theme", tr(themes[t]))) {
                for (int i = 0; i < 2; i++) if (ImGui::Selectable(tr(themes[i]), t == i)) d.light = i == 1;
                ImGui::EndCombo();
            }
        });
        row(tr("UI scale"), tr("The size of text, buttons and panels. 100% follows the display scale set in Windows."), [&] {
            if (ImGui::BeginCombo("##uiscale", (std::to_string(d.uiPercent) + "%").c_str())) {
                for (int p : {75, 90, 100, 110, 125, 150})
                    if (ImGui::Selectable((std::to_string(p) + "%").c_str(), d.uiPercent == p)) d.uiPercent = p;
                ImGui::EndCombo();
            }
        });
        row(tr("Language"), tr("The language of menus, panels and this dialog. Text that is not translated yet stays in English. Hindi, Chinese and Japanese are drawn with Windows system fonts; Hindi is shown without text shaping."), [&] {
            if (ImGui::BeginCombo("##lang", langInfo((Lang)d.language).native)) {
                for (int i = 0; i < (int)Lang::Count; i++) {
                    std::string label = std::string(langInfo((Lang)i).native) + "###lang" + std::to_string(i);
                    if (ImGui::Selectable(label.c_str(), d.language == i)) d.language = i;
                }
                ImGui::EndCombo();
            }
        });
        row(tr("Default timeline FPS"), tr("The timeline frames per second to use for new projects."), [&] { sliderInt("##fps", &d.defaultFps, 1, 120, "%d"); });
        row(tr("Auto Key on by default"), tr("Whether Auto Key is on when a project is created or opened. Off by default; you can still switch it on or off any time from the timeline."), [&] { check("##autokeydef", d.autoKeyDefault); });
        row(tr("Tool panel size"), tr("The size of the tool panels at the bottom of the viewport (Pose, Rotate, Local...): 1 small, 2 medium, 3 large. 2 is the default."), [&] { sliderInt("##toolpanelsize", &d.toolPanelSize, 1, 3, "%d"); });
        row(tr("Panel opacity"), tr("How opaque the floating toolbar at the bottom of the viewport is, in percent."), [&] { sliderInt("##panelop", &d.panelOpacity, 20, 100, "%d%%"); });
        row(tr("Mesh dots"), tr("The colour of a mesh's dots in the viewport."), [&] { ImGui::ColorEdit4("##meshdot", &d.meshDot.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf); });
        row(tr("Mesh vertices"), tr("The colour of the selected vertices while editing a mesh."), [&] { ImGui::ColorEdit4("##meshvtx", &d.meshVertex.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf); });
        row(tr("Bone color"), tr("The colour bones are drawn with when they still have the default grey. A bone given its own colour in its properties keeps it. This only changes the display, not exported files."), [&] {
            float c[3] = {d.boneColor.r, d.boneColor.g, d.boneColor.b};
            if (ImGui::ColorEdit3("##bonecolor", c, ImGuiColorEditFlags_NoInputs)) d.boneColor = Color(c[0], c[1], c[2], 1);
            ImGui::SameLine();
            if (ImGui::SmallButton(tr("Reset##bonecolor"))) d.boneColor = Color(0x98 / 255.0f, 0x98 / 255.0f, 0x98 / 255.0f, 1);
        });
        row(tr("Transform control size"), tr("The size of the transform controls (gizmos) in the viewport, from 1 (smallest) to 4 (largest). 2 is the default."), [&] { sliderInt("##gizmosize", &d.gizmoSize, 1, 4, "%d"); });
        row(tr("Tree indentation"), tr("The amount in pixels to indent nodes in the tree view hierarchy."), [&] { sliderInt("##indent", &d.treeIndent, 4, 40, "%d"); });
        break;
    case kViewport:
        row(tr("Background A"), tr("The first colour of the viewport checkerboard."), [&] { float c[3] = {d.bgA.r, d.bgA.g, d.bgA.b}; if (ImGui::ColorEdit3("##bga", c, ImGuiColorEditFlags_NoInputs)) d.bgA = Color(c[0], c[1], c[2], 1); });
        row(tr("Background B"), tr("The second colour of the viewport checkerboard."), [&] { float c[3] = {d.bgB.r, d.bgB.g, d.bgB.b}; if (ImGui::ColorEdit3("##bgb", c, ImGuiColorEditFlags_NoInputs)) d.bgB = Color(c[0], c[1], c[2], 1); });
        row(tr("Show axes"), tr("Draw the world axes through the origin."), [&] { check("##axes", d.axes); });
        row(tr("Rulers"), tr("Show rulers along the viewport edges (Views > Rulers)."), [&] { check("##rulers", d.rulers); });
        row(tr("Image names"), tr("Always draw the names of images in the viewport."), [&] { check("##imgnames", d.imageNames); });
        row(tr("Selectable bones"), tr("Bones can be picked by clicking them in the viewport."), [&] { check("##selb", d.selBones); });
        row(tr("Selectable images"), tr("Images can be picked by clicking them in the viewport."), [&] { check("##seli", d.selImages); });
        row(tr("Selectable others"), tr("Bounding boxes, paths, points and clipping can be picked in the viewport."), [&] { check("##selo", d.selOthers); });
        row(tr("Ghosting"), tr("Show faded copies of the animation's neighbouring frames (onion skin, I)."), [&] { check("##ghost", d.ghosting); });
        row(tr("Ghost frames each side"), tr("How many frames before and after the current one are drawn."), [&] { sliderInt("##ghostn", &d.ghostFrames, 1, 8, "%d"); });
        row(tr("Ghost frame step"), tr("Frames between ghosts."), [&] { sliderInt("##ghosts", &d.ghostStep, 1, 10, "%d"); });
        row(tr("Ghost opacity"), tr("How visible the ghosts are."), [&] { sliderFloat("##ghosta", &d.ghostAlpha, 0.05f, 1, "%.2f"); });
        row(tr("Ghosts at keys"), tr("Draw the ghosts at the neighbouring keys of the animation instead of every few frames."), [&] { check("##ghostkeys", d.ghostAtKeys); });
        row(tr("Ghost sides"), tr("Show the ghosts before the current frame, after it, or both."), [&] {
            const char* sides[] = {tr("Before and after"), tr("Before only"), tr("After only")};
            ImGui::Combo("##ghostsides", &d.ghostSides, sides, 3);
        });
        row(tr("Ghost colours"), tr("The tint of the ghosts before and after the current frame."), [&] {
            float b[3] = {d.ghostBefore.r, d.ghostBefore.g, d.ghostBefore.b}, a[3] = {d.ghostAfter.r, d.ghostAfter.g, d.ghostAfter.b};
            if (ImGui::ColorEdit3("##ghostb", b, ImGuiColorEditFlags_NoInputs)) d.ghostBefore = Color(b[0], b[1], b[2], 1);
            ImGui::SameLine();
            if (ImGui::ColorEdit3("##ghosta2", a, ImGuiColorEditFlags_NoInputs)) d.ghostAfter = Color(a[0], a[1], a[2], 1);
        });
        break;
    case kDopesheet:
        row(tr("Row height"), tr("The height of each row in the dopesheet, in pixels."), [&] { sliderInt("##rowh", &d.dopeRow, 14, 60, "%d"); });
        row(tr("Curve of new keys"), tr("The curve a new key gets: how the motion runs from that key to the next. You can change any key's curve afterwards."), [&] {
            const char* curves[] = {tr("Linear"), tr("Stepped"), tr("Smooth")};
            ImGui::Combo("##newkeycurve", &d.newKeyCurve, curves, 3);
        });
        break;
    default: break;
    }
    ImGui::EndChild();

    // ---- bottom bar ----
    ImGui::Separator();
    if (iconButton("##setcredits", Icon::Question, tr("Credits"), false, ImVec2(98 * u, 26 * u))) showAbout = true;
    ImGui::SameLine();
    if (iconButton("##setdefaults", Icon::Sync, tr("Defaults"), false, ImVec2(98 * u, 26 * u))) {
        Draft def;
        def.light = false;
        d = def;
        d.language = (int)language();
        d.light = gLightUi; // the theme is not reset by Defaults: it would flip the whole window under the user
    }
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - (2 * 98 + 8) * u);
    bool save = iconButton("##setsave", Icon::Save, tr("Save"), false, ImVec2(98 * u, 26 * u));
    ImGui::SameLine();
    bool cancel = iconButton("##setcancel", Icon::Delete, tr("Cancel"), false, ImVec2(98 * u, 26 * u));
    ImGui::End();

    if (!showSettings) cancel = true; // closing the window discards the edits
    if (save) {
        const bool themeChanged = d.light != gLightUi;
        setLanguage((Lang)d.language);
        autosaveEnabled = d.autosave; autosaveSeconds = d.autosaveSeconds; audioEnabled = d.audio; splash.enabled = d.splash; homeOnStart = d.home; checkUpdates = d.updates; historyKeep = d.historyKeep;
        Document::defaultFps = d.defaultFps; dopeRowHeight = d.dopeRow; treeIndent = d.treeIndent; gizmoSize = d.gizmoSize; uiPercent = d.uiPercent;
        bgA = d.bgA; bgB = d.bgB;
        showAxes = d.axes; showRulers = d.rulers; showImageNames = d.imageNames;
        selectBones = d.selBones; selectImages = d.selImages; selectOthers = d.selOthers;
        ghosting = d.ghosting; ghostFrames = d.ghostFrames; ghostStep = d.ghostStep; ghostAlpha = d.ghostAlpha; ghostAtKeys = d.ghostAtKeys; ghostSides = d.ghostSides; ghostBefore = d.ghostBefore; ghostAfter = d.ghostAfter; panelOpacity = d.panelOpacity; toolPanelSize = d.toolPanelSize; autoKeyDefault = d.autoKeyDefault; watchLayered = d.watchLayered; showStartHints = d.startHints; Document::newKeyCurve = (CurveType)d.newKeyCurve; doc.autoKey = autoKeyDefault; meshDotColor = d.meshDot; boneDefaultColor = d.boneColor; meshSelColor = d.meshVertex;
        if (themeChanged) {
            gLightUi = d.light;
            applyUiTheme(uiScale, gLightUi);
            if (isThemeDefaultBg(d.bgA, d.bgB)) {
                if (gLightUi) { bgA = Color(0.74f, 0.74f, 0.74f, 1); bgB = Color(0.79f, 0.79f, 0.79f, 1); }
                else { bgA = Color(0.318f, 0.318f, 0.318f, 1); bgB = Color(0.337f, 0.337f, 0.337f, 1); }
            }
            writeTextFile(joinPath(appDataDir(), "ui_theme.txt"), gLightUi ? "light" : "dark");
        }
        applyTreeIndent();
        saveSettingsFile();
        setStatus("Settings saved");
    }
    if (save || cancel) { open = false; showSettings = false; }
}

} // namespace osteon
