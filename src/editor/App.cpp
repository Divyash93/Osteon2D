#include "App.h"
#include "Audio.h"
#include "Geometry.h"
#include "Icons.h"
#include "LayeredImage.h"
#include <sstream>
#include <chrono>
#include <filesystem>
#include "imgui_internal.h"

namespace osteon {

// ---- widget helpers (undo-aware) ----

static void trackEdit(Document& doc, const char* label) {
    if (ImGui::IsItemActivated()) doc.beginEdit(label);
    if (ImGui::IsItemDeactivated()) { // the caller may still have to write the value; no change leaves no step
        doc.beginEdit(label);             // when the field before it closed the edit they shared
        doc.commitEditSoon();
    }
}

// Numeric fields are typed: click, enter a value. The speed argument is kept so call sites stay the same.
// A tiny negative number would be written "-0.00": shown as plain 0.
static float withoutMinusZero(float v, const char* fmt) {
    const char* dot = std::strchr(fmt, '.');
    return v <= 0 && v > -0.5f * std::pow(10.0f, dot ? -(float)std::atoi(dot + 1) : -6.0f) ? 0.0f : v;
}

bool dragFloatEdit(Document& doc, const char* label, float* v, float speed, const char* fmt, const char* undoLabel) {
    (void)speed;
    float shown = withoutMinusZero(*v, fmt);
    bool changed = ImGui::InputFloat(label, &shown, 0, 0, fmt);
    if (changed) *v = shown;
    trackEdit(doc, undoLabel);
    if (changed) doc.dirty = true;
    return changed;
}

bool sliderFloatEdit(Document& doc, const char* label, float* v, float lo, float hi, const char* fmt, const char* undoLabel) {
    bool changed = sliderFloat(label, v, lo, hi, fmt);
    if (sliderActivated()) doc.beginEdit(undoLabel);
    if (sliderDeactivated()) { if (sliderDeactivatedAfterEdit()) doc.commitEdit(); else doc.cancelEdit(); }
    if (changed) doc.dirty = true;
    return changed;
}

bool dragFloat2Edit(Document& doc, const char* label, float* v, float speed, const char* fmt, const char* undoLabel) {
    (void)speed;
    float shown[2] = {withoutMinusZero(v[0], fmt), withoutMinusZero(v[1], fmt)};
    bool changed = ImGui::InputFloat2(label, shown, fmt);
    if (changed) for (int k = 0; k < 2; k++) if (shown[k] != withoutMinusZero(v[k], fmt)) v[k] = shown[k];
    trackEdit(doc, undoLabel);
    if (changed) doc.dirty = true;
    return changed;
}

bool colorEdit(Document& doc, const char* label, Color& c, bool alpha, const char* undoLabel) {
    float f[4] = {c.r, c.g, c.b, c.a};
    bool changed = alpha ? ImGui::ColorEdit4(label, f, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf)
                         : ImGui::ColorEdit3(label, f, ImGuiColorEditFlags_NoInputs);
    trackEdit(doc, undoLabel);
    if (changed) { c = Color(f[0], f[1], f[2], alpha ? f[3] : c.a); doc.dirty = true; }
    return changed;
}

bool checkboxEdit(Document& doc, const char* label, bool* v, const char* undoLabel) {
    bool old = *v;
    if (ImGui::Checkbox(label, v)) {
        bool nv = *v;
        *v = old;
        doc.checkpoint(undoLabel);
        *v = nv;
        return true;
    }
    return false;
}

void helpMarker(const char* text) {
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

// ---- lifecycle ----

void Editor::init() {
    doc.newProject();
    doc.loadRecent();
    {
        std::string st;
        loadKeyRemap();
        if (readTextFile(joinPath(appDataDir(), "autosave_settings.txt"), st)) { std::istringstream in(st); int e = 1, sec = 30; if (in >> e >> sec) { autosaveEnabled = e != 0; autosaveSeconds = std::max(5, std::min(600, sec)); } }
    }
    checkRecovery();
    checkCrashReport();
    bgA = themeCanvas(gLightUi, 0); bgB = themeCanvas(gLightUi, 1); // the canvas checkerboard follows the theme
    loadSettingsFile();
    if (gPrefs.fontSize != 1) applyUiTheme(uiScale, gLightUi); // the text size was just read
    doc.autoKey = autoKeyDefault;
    if (checkUpdates) updates.start();
    applyTreeIndent();
    for (Mode m : {Mode::Setup, Mode::Animate}) readTextFile(layoutFile(m), layoutIni[(int)m]);
    const PanelVis& v = panelVis[(int)Mode::Setup];
    showDopesheet = v.dopesheet; showGraph = v.graph; showAnimations = v.animations; showPreview = v.preview;
    if (!layoutIni[(int)Mode::Setup].empty()) loadLayoutIni(layoutIni[(int)Mode::Setup]);
    resetLayout = layoutIni[(int)Mode::Setup].empty();
    previewState = AnimationState(&doc.data);
    // Mesh colours: four lines of "r g b a".
    std::string mc;
    if (readTextFile(joinPath(appDataDir(), "mesh_colors.txt"), mc)) {
        std::istringstream in(mc);
        ImVec4* cols[4] = {&meshDotColor, &meshSelColor, &meshTriColor, &meshHullColor};
        for (ImVec4* c : cols) { float r, g, b, a; if (in >> r >> g >> b >> a) *c = ImVec4(r, g, b, a); }
        meshTriColor = ImVec4(1.0f, 1.0f, 1.0f, 0.47f); meshHullColor = ImVec4(0.27f, 0.82f, 0.92f, 1.0f); // only the dot and vertex colours are user settings
    }
    std::string tl;
    if (readTextFile(joinPath(appDataDir(), "toolbar_layout.txt"), tl)) {
        std::istringstream in(tl);
        std::string ver;
        int locked = 1;
        // "v2": positions saved only for panels moved by hand. Older files held stale default positions, so they are ignored.
        if ((in >> ver) && ver == "v2" && (in >> locked)) {
            toolbarLocked = locked != 0;
            auto read = [&](bool stack, int count) {
                for (int i = 0; i < count; i++) { float x, y; if (in >> x >> y) { tbPos[stack][i] = ImVec2(x, y); if (x >= 0) tbCustom[stack] = true; } }
            };
            read(false, 4);
            if ((in >> ver) && ver == "stack") read(true, 5);
        }
    }
}

std::string Editor::layoutFile(Mode m) const {
    return joinPath(appDataDir(), m == Mode::Setup ? "layout_setup.ini" : "layout_animate.ini");
}

// Whether a saved layout has this panel docked somewhere.
static bool iniDocksPanel(const std::string& ini, const std::string& name) {
    size_t at = ini.find("###" + name + "]");
    if (at == std::string::npos) at = ini.find("[Window][" + name + "]");
    return at != std::string::npos && ini.substr(at, ini.find("\n[", at) - at).find("DockId=") != std::string::npos;
}

// A group of panels that has just been split (a layout was loaded, a panel docked at its side) can keep the tab bar
// it had before; ImGui expects tab bars on whole groups only.
static void dropStaleTabBars() {
    for (const auto& e : ImGui::GetCurrentContext()->DockContext.Nodes.Data)
        if (auto* n = (ImGuiDockNode*)e.val_p; n && n->IsSplitNode() && n->TabBar) {
            IM_DELETE(n->TabBar);
            n->TabBar = nullptr;
        }
}

void Editor::beforeNewFrame() {
    struct Last { ~Last() { dropStaleTabBars(); } } last; // on every way out
    if (doc.mode == layoutMode) return;
    endPanelSlide(); // the saved layout gets the full width
    int o = (int)layoutMode, n = (int)doc.mode;
    panelsAwayIn[o] = !hiddenPanels.empty();
    if (panelsAwayIn[o]) showHiddenPanels(); // the layout to save is the one with its panels
    hideAgain = panelsAwayIn[n];
    layoutIni[o] = ImGui::SaveIniSettingsToMemory();
    // A tool panel docked in this mode comes up docked in the other mode too, even if that layout has no place for it yet.
    redock.clear();
    const ImGuiWindow* vw = ImGui::FindWindowByName(trWindow("Viewport"));
    redockShowViewport = vw && vw->DockTabIsVisible;
    for (const auto& [name, shown] : toolPanels()) {
        const ImGuiWindow* w = ImGui::FindWindowByName(trWindow(name));
        if (!w || !w->DockId || iniDocksPanel(layoutIni[n], name)) continue;
        redock.push_back({name, !*shown ? Redock::Forget : vw && w->DockId == vw->DockId ? Redock::BesideViewport : Redock::Right});
    }
    // The state machine opens as a window of its own; docked by hand, it stays docked when the other layout has never seen it.
    if (const ImGuiWindow* w = showStateMachine ? ImGui::FindWindowByName(trWindow("State Machine")) : nullptr; w && w->DockIsActive)
        if (layoutIni[n].find("###State Machine]") == std::string::npos && layoutIni[n].find("[Window][State Machine]") == std::string::npos)
            redock.push_back({"State Machine", vw && w->DockId == vw->DockId ? Redock::BesideViewport : Redock::WithProperties});
    keepPanelPlaces = true;
    panelVis[o] = {showDopesheet, showGraph, showAnimations, showPreview};
    const PanelVis& v = panelVis[n];
    showDopesheet = v.dopesheet; showGraph = v.graph; showAnimations = v.animations; showPreview = v.preview;
    if (!layoutIni[n].empty()) loadLayoutIni(layoutIni[n]);
    else resetLayout = true;
    layoutMode = doc.mode;
    settleFrames = 4;
}

void Editor::shutdown() {
    endPanelSlide();
    splash.release();
    releaseHomeThumbs();
    clearAutosave(); // a normal exit: nothing left to recover
    if (gPrefs.curveLastChosen) saveSettingsFile(); // remembers the curve chosen last
    writeTextFile(joinPath(appDataDir(), "autosave_settings.txt"), std::to_string(autosaveEnabled ? 1 : 0) + " " + std::to_string(autosaveSeconds));
    layoutIni[(int)layoutMode] = ImGui::SaveIniSettingsToMemory();
    for (Mode m : {Mode::Setup, Mode::Animate})
        if (!layoutIni[(int)m].empty()) writeTextFile(layoutFile(m), layoutIni[(int)m]);
    {
        std::ostringstream out;
        for (const ImVec4* c : {&meshDotColor, &meshSelColor, &meshTriColor, &meshHullColor}) out << c->x << ' ' << c->y << ' ' << c->z << ' ' << c->w << '\n';
        writeTextFile(joinPath(appDataDir(), "mesh_colors.txt"), out.str());
    }
    {
        std::ostringstream out;
        out << "v2 " << (toolbarLocked ? 1 : 0);
        for (int stack = 0; stack < 2; stack++) {
            if (stack) out << " stack";
            for (int i = 0; i < 4 + stack; i++) out << ' ' << (tbCustom[stack] ? tbPos[stack][i].x : -1.0f) << ' ' << (tbCustom[stack] ? tbPos[stack][i].y : -1.0f);
        }
        writeTextFile(joinPath(appDataDir(), "toolbar_layout.txt"), out.str());
    }
    viewRT.release();
    pixelRT.release();
    previewRT.release();
    smRT.release();
    exportRT.release();
    gfx.shutdown();
}

// ---- Auto-save and crash recovery ----

static std::string recoveryDir() { std::string d = joinPath(appDataDir(), "recovery"); makeDirs(d); return d; }

// The recovery folder keeps the newest auto-saved copy plus two older ones: autosave.osteon, autosave.1.osteon (about
// ten minutes older) and autosave.2.osteon. If the newest cannot be restored, the older ones are tried.
static std::string autosaveName(int generation, const char* ext) {
    return generation == 0 ? std::string("autosave.") + ext : "autosave." + std::to_string(generation) + "." + ext;
}

static void rotateAutosaves(const std::string& dir) {
    const std::string newest = joinPath(dir, autosaveName(0, "osteon")), older = joinPath(dir, autosaveName(1, "osteon"));
    if (!fileExists(newest)) return;
    std::error_code ec;
    if (fileExists(older)) {
        const auto age = std::filesystem::file_time_type::clock::now() - std::filesystem::last_write_time(std::filesystem::path(widen(older)), ec);
        if (ec || age < std::chrono::minutes(10)) return; // the older copy is still recent enough
    }
    for (int g = 2; g >= 1; g--)
        for (const char* ext : {"osteon", "txt"}) {
            const std::wstring from = widen(joinPath(dir, autosaveName(g - 1, ext))), to = widen(joinPath(dir, autosaveName(g, ext)));
            if (g - 1 == 0) CopyFileW(from.c_str(), to.c_str(), FALSE); // the newest stays until it is overwritten
            else MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
}

bool Editor::autosaveNow() {
    if (!doc.dirty) return false;
    std::string dir = recoveryDir(), err;
    rotateAutosaves(dir);
    if (!doc.writeBackup(joinPath(dir, "autosave.osteon"), err)) return false;
    SYSTEMTIME t;
    GetLocalTime(&t);
    char when[64];
    std::snprintf(when, sizeof when, "%04d-%02d-%02d %02d:%02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    writeTextFile(joinPath(dir, "autosave.txt"), doc.projectPath + "\n" + when + "\n");
    return true;
}

void Editor::clearAutosave() {
    std::string dir = recoveryDir();
    for (int g = 0; g <= 2; g++)
        for (const char* ext : {"osteon", "txt"}) DeleteFileW(widen(joinPath(dir, autosaveName(g, ext))).c_str());
}

void Editor::autosaveTick() {
    if (!autosaveEnabled || recovery.pending) return; // do not overwrite the copy that is waiting to be restored
    double now = ImGui::GetTime();
    if (now - lastAutosave < std::max(5, autosaveSeconds)) return;
    lastAutosave = now;
    if (doc.dirty) autosaveNow();
    else clearAutosave(); // everything is saved: nothing to recover
}

void Editor::checkRecovery() {
    std::string dir = recoveryDir(), meta;
    if (!fileExists(joinPath(dir, "autosave.osteon")) || !readTextFile(joinPath(dir, "autosave.txt"), meta)) return;
    size_t nl = meta.find('\n');
    recovery.original = meta.substr(0, nl);
    while (!recovery.original.empty() && (recovery.original.back() == '\r' || recovery.original.back() == '\n')) recovery.original.pop_back();
    if (nl != std::string::npos) {
        recovery.when = meta.substr(nl + 1);
        while (!recovery.when.empty() && (recovery.when.back() == '\r' || recovery.when.back() == '\n')) recovery.when.pop_back();
    }
    recovery.pending = true;
}

void Editor::recoveryDialog() {
    if (!recovery.pending || splash.active()) return; // the restore question waits until the splash is gone
    ImGui::OpenPopup("Restore unsaved work?");
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Restore unsaved work?", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::TextUnformatted(tr("Osteon did not close properly last time."));
        std::string name = recovery.original.empty() ? "an untitled project" : "\"" + fileName(recovery.original) + "\"";
        ImGui::Text("An auto-saved copy of %s from %s was found.", name.c_str(), recovery.when.c_str());
        ImGui::Spacing();
        if (ImGui::Button(tr("Restore it"), ImVec2(130 * uiScale, 0))) {
            std::string err;
            // The newest copy first; if it is damaged, the older ones.
            bool restored = false;
            for (int g = 0; g <= 2 && !restored; g++) {
                const std::string copy = joinPath(recoveryDir(), autosaveName(g, "osteon"));
                std::string why;
                if (fileExists(copy) && doc.restoreBackup(copy, recovery.original, why)) restored = true;
                else if (err.empty()) err = why;
                if (restored && g > 0) err = "the newest copy was damaged; restored one from about " + std::to_string(g * 10) + " minutes earlier";
            }
            if (restored) {
                gfx.reloadImages();
                previewState = AnimationState(&doc.data);
                fitRequested = true;
                setStatus(err.empty() || err.find("newest") == std::string::npos ? "Restored the auto-saved copy. Save it (Ctrl+S) to keep it."
                                                                                  : "Restored an auto-saved copy (" + err + "). Save it (Ctrl+S) to keep it.");
            } else setStatus("Could not restore the auto-saved copy: " + err);
            recovery.pending = false;
            lastAutosave = ImGui::GetTime();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Discard it"), ImVec2(130 * uiScale, 0))) {
            clearAutosave();
            recovery.pending = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void Editor::setStatus(const std::string& s, double seconds) {
    status = s;
    statusUntil = ImGui::GetTime() + seconds;
}

bool Editor::confirmDiscard() {
    if (!doc.dirty) return true;
    int r = MessageBoxW(hwnd, L"The project has unsaved changes. Save before continuing?", L"Osteon", MB_YESNOCANCEL | MB_ICONWARNING);
    if (r == IDCANCEL) return false;
    if (r == IDYES) return cmdSave();
    return true;
}

void Editor::openPath(const std::string& path) {
    std::string ext = extension(path);
    if (dirExists(path)) { // a dropped folder of images
        doc.imagesDir = normalizePath(path);
        int n = doc.importImagesAsSlots();
        setStatus("Images folder set: " + path + (n ? " (" + std::to_string(n) + " slots created)" : ""));
        fitRequested = true;
        return;
    }
    if (isLayeredImageFile(path)) { importLayeredFile(path); return; } // a dropped PSD, Aseprite, Krita or OpenRaster file
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp") { cmdImportImageFiles({path}); return; } // one dropped image: the same as Import Image
    if (!confirmDiscard()) return;
    std::string err;
    if (doc.openFile(path, err)) {
        openedProject = true;
        gfx.reloadImages();
        preloadImages();
        previewState = AnimationState(&doc.data);
        doc.autoKey = autoKeyDefault;
        fitRequested = true;
        saveThumbnail(doc.projectPath.empty() ? path : doc.projectPath);
        setStatus("Opened " + path + (doc.warnings.empty() ? "" : " (" + std::to_string(doc.warnings.size()) + " warnings, see Problems)"));
        if (!doc.warnings.empty()) showProblems = true;
    } else {
        MessageBoxW(hwnd, widen("Could not open file:\n" + err).c_str(), L"Osteon", MB_ICONERROR);
    }
}

void Editor::cmdNew() {
    if (!confirmDiscard()) return;
    doc.newProject();
    doc.autoKey = autoKeyDefault;
    gfx.reloadImages();
    stopGlides();
    camX = camY = 0;
    zoom = 1;
    setStatus("New project");
}

bool Editor::cmdSave() {
    if (doc.projectPath.empty()) return cmdSaveAs();
    std::string err;
    if (!doc.saveProject(doc.projectPath, err)) {
        MessageBoxW(hwnd, widen(err).c_str(), L"Osteon", MB_ICONERROR);
        return false;
    }
    saveThumbnail(doc.projectPath);
    snapshotHistory(doc.projectPath);
    setStatus("Saved " + doc.projectPath);
    return true;
}

bool Editor::cmdSaveAs() {
    std::string suggested = doc.projectPath.empty() ? (doc.imagesDir.empty() ? "skeleton.ost" : joinPath(parentDir(doc.imagesDir), "skeleton.ost"))
                                                    : doc.projectPath;
    std::string p = saveFileDialog(hwnd, L"Osteon project\0*.ost\0", L"ost", suggested, L"Save Project As");
    if (p.empty()) return false;
    std::string err;
    if (!doc.saveProject(p, err)) {
        MessageBoxW(hwnd, widen(err).c_str(), L"Osteon", MB_ICONERROR);
        return false;
    }
    saveThumbnail(p);
    snapshotHistory(p);
    setStatus("Saved " + p);
    return true;
}

void Editor::cmdImportImagesFolder() {
    std::string dir = pickFolderDialog(hwnd, L"Choose images folder");
    if (dir.empty()) return;
    doc.imagesDir = dir;
    gfx.reloadImages();
    int n = doc.importImagesAsSlots();
    setStatus(std::to_string(doc.imageNames.size()) + " images found, " + std::to_string(n) + " new slots created");
    fitRequested = true;
}

void Editor::cmdImportData() {
    std::string p = openFileDialog(hwnd, L"Spine JSON\0*.json\0All files\0*.*\0", L"Import Data");
    if (!p.empty()) openPath(p);
}

void Editor::cmdImportImages(bool multiple) {
    const wchar_t* filter = L"Images\0*.png;*.jpg;*.jpeg;*.bmp\0All files\0*.*\0";
    std::vector<std::string> files;
    if (multiple) files = openFilesDialog(hwnd, filter, L"Import Images");
    else { std::string p = openFileDialog(hwnd, filter, L"Import Image"); if (!p.empty()) files.push_back(p); }
    cmdImportImageFiles(files);
}

void Editor::cmdImportImageFiles(const std::vector<std::string>& files) {
    if (files.empty()) return;
    std::string err;
    const bool first = doc.data.slots.empty();
    int n = doc.importImageFiles(files, {camX, camY}, err);
    if (n < 0) {
        MessageBoxW(hwnd, widen("Could not import:\n" + err).c_str(), L"Osteon", MB_ICONERROR);
        return;
    }
    gfx.reloadImages();
    preloadImages();
    if (first) fitRequested = true; // the first picture of a project is shown whole
    previewState = AnimationState(&doc.data);
    setStatus(n == 1 ? "Imported " + fileName(files[0]) : "Imported " + std::to_string(n) + " images");
}

void Editor::swapImage(int dir) {
    std::vector<int> slots = doc.selectedSlots();
    if (slots.empty()) { // a bone: its one image, or the image that was clicked to select it
        for (int b : doc.selectedBones()) {
            std::vector<int> own;
            for (int si = 0; si < (int)doc.sk.slots.size() && si < (int)doc.data.slots.size(); si++) {
                const Attachment* a = doc.data.slots[si].bone == b ? doc.sk.attachmentFor(doc.sk.slots[si]) : nullptr;
                if (a && (a->type == AttachmentType::Region || a->type == AttachmentType::Mesh || a->type == AttachmentType::LinkedMesh)) own.push_back(si);
            }
            if (own.size() == 1) slots.push_back(own[0]);
            else if (std::find(own.begin(), own.end(), lastSlotClick) != own.end()) slots.push_back(lastSlotClick);
            else if (own.size() > 1) { setStatus("This bone has several images: select one slot in the Tree"); return; }
        }
    }
    std::string msg;
    if (doc.swapImages(slots, dir, msg)) gfx.reloadImages();
    setStatus(msg);
}

void Editor::cmdImportPsd() {
    std::string p = openFileDialog(hwnd, L"Layered images (PSD, Aseprite, Krita, OpenRaster)\0*.psd;*.psb;*.ase;*.aseprite;*.kra;*.ora\0"
                                         L"Photoshop\0*.psd;*.psb\0Aseprite\0*.ase;*.aseprite\0Krita\0*.kra\0OpenRaster\0*.ora\0All files\0*.*\0", L"Import PSD");
    if (p.empty()) return;
    importLayeredFile(p);
}

void Editor::importLayeredFile(const std::string& p) {
    std::string err;
    int hidden = 0;
    int n = doc.importPsd(p, err, &hidden);
    if (n < 0) {
        MessageBoxW(hwnd, widen("Could not import " + fileName(p) + ":\n" + err).c_str(), L"Osteon", MB_ICONERROR);
        return;
    }
    gfx.reloadImages();
    previewState = AnimationState(&doc.data);
    fitRequested = true;
    setStatus("Imported " + std::to_string(n) + " layers from " + fileName(p) + (hidden ? " (" + std::to_string(hidden) + " hidden skipped)" : ""));
    if (doc.data.bones.size() == 1) showAutoRig = true; // a fresh character: offer to rig it
}

// Live reload: brings in the changes of the linked layered files (Document::layeredSources).
void Editor::reloadLayeredSources(bool all) {
    std::string summary;
    int files = 0;
    for (int i = 0; i < (int)doc.layeredSources.size(); i++) {
        const auto& s = doc.layeredSources[i];
        if (!all && Document::fileStamp(s.path) == s.stamp) continue;
        if (!fileExists(s.path)) { if (all) summary += fileName(s.path) + ": file not found. "; continue; }
        std::string err;
        Document::ReloadReport r;
        if (!doc.reloadLayered(i, err, &r)) { summary += fileName(s.path) + ": " + err + ". "; continue; }
        files++;
        std::string part = fileName(s.path) + ": " + std::to_string(r.updated) + " layers updated";
        if (r.added) part += ", " + std::to_string(r.added) + " added";
        if (r.missing) part += ", " + std::to_string(r.missing) + " not in the file any more";
        if (r.meshesResized) part += ", " + std::to_string(r.meshesResized) + " meshes need their image size checked";
        summary += part + ". ";
    }
    if (files) { gfx.reloadImages(); previewState = AnimationState(&doc.data); }
    if (!summary.empty()) setStatus("Reloaded " + summary);
    else if (all) setStatus("No linked layered files to reload");
    layeredSeen.clear();
}

void Editor::layeredWatchTick() {
    if (!watchLayered || doc.layeredSources.empty()) return;
    const double now = ImGui::GetTime();
    if (now - lastLayeredCheck < 1.0) return;
    lastLayeredCheck = now;
    // Reload once a changed file has kept the same time for a whole check, so a save in progress is not read half written.
    std::vector<int64_t> stamps;
    bool ready = false;
    for (size_t i = 0; i < doc.layeredSources.size(); i++) {
        const int64_t st = Document::fileStamp(doc.layeredSources[i].path);
        stamps.push_back(st);
        if (st != 0 && st != doc.layeredSources[i].stamp && i < layeredSeen.size() && layeredSeen[i] == st) ready = true;
    }
    layeredSeen = stamps;
    if (ready && !doc.openEdit) reloadLayeredSources(false);
}

void Editor::preloadImages() {
    doc.updatePose();
    std::vector<std::string> paths;
    for (const Slot& s : doc.sk.slots) {
        const Attachment* a = doc.sk.attachmentFor(s);
        if (a && (a->type == AttachmentType::Region || a->type == AttachmentType::Mesh || a->type == AttachmentType::LinkedMesh)) paths.push_back(doc.imagePathFor(*a, s.sequenceIndex));
    }
    gfx.preload(paths);
}

void Editor::zoomToFit(bool glide) {
    doc.updatePose();
    float x0, y0, x1, y1;
    if (!doc.sk.bounds(x0, y0, x1, y1)) {
        x0 = y0 = -200; x1 = y1 = 200;
        for (auto& b : doc.sk.bones) {
            x0 = std::min(x0, b.worldX); x1 = std::max(x1, b.worldX);
            y0 = std::min(y0, b.worldY); y1 = std::max(y1, b.worldY);
        }
    }
    showInView(x0, y0, x1, y1, glide);
}

void Editor::showInView(float x0, float y0, float x1, float y1, bool glide) {
    stopGlides();
    const float room = roomAboveTools(vpSize.y);
    float left, right;
    roomBesideTools(vpSize.x, left, right);
    const float w = std::max(1.0f, x1 - x0), h = std::max(1.0f, y1 - y0);
    viewTo.zoom = zoom;
    if (vpSize.x > 10 && vpSize.y > 10) viewTo.zoom = std::min((right - left) / w * 0.85f, room / h * (room < vpSize.y ? 0.92f : 0.85f));
    viewTo.zoom = clampf(viewTo.zoom, kMinZoom, kMaxZoom);
    viewTo.x = (x0 + x1) / 2 - ((left + right) / 2 - vpSize.x / 2) / viewTo.zoom;
    viewTo.y = (y0 + y1) / 2 - (vpSize.y - room) / 2 / viewTo.zoom;
    glide = glide && gPrefs.uiAnimations;
    viewTo.active = glide;
    if (!glide) { camX = viewTo.x; camY = viewTo.y; zoom = viewTo.zoom; }
}

// Above the tool panels when they are along the bottom and leave enough room.
float Editor::roomAboveTools(float height) const {
    return !toolsStacked() && !tbCustom[0] && toolbarTop - vpOrigin.y > height * 0.5f ? std::min(height, toolbarTop - vpOrigin.y) : height;
}

// Beside the tool panels when they are stacked at a side and leave enough room.
void Editor::roomBesideTools(float width, float& left, float& right) const {
    left = 0;
    right = width;
    if (width - toolsLeft - toolsRight > width * 0.5f) { left = toolsLeft; right = width - toolsRight; }
}

bool Editor::wholeInView(ImVec2 size) const {
    float x0, y0, x1, y1;
    if (!doc.sk.bounds(x0, y0, x1, y1)) return false;
    const float left = size.x / 2 + (x0 - camX) * zoom, right = size.x / 2 + (x1 - camX) * zoom;
    const float top = size.y / 2 - (y1 - camY) * zoom, bottom = size.y / 2 - (y0 - camY) * zoom;
    float from, to;
    roomBesideTools(size.x, from, to);
    return left >= from && right <= to && top >= 0 && bottom <= roomAboveTools(size.y);
}

void Editor::zoomToSelection() {
    doc.updatePose();
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    auto add = [&](float x, float y) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); };
    for (int b : doc.selectedBones()) {
        const Bone& bone = doc.sk.bones[b];
        const float len = doc.data.bones[b].length;
        add(bone.worldX, bone.worldY);
        add(bone.worldX + bone.a * len, bone.worldY + bone.c * len);
    }
    std::vector<float> v;
    for (int s = 0; s < (int)doc.sk.slots.size(); s++) {
        if (!slotSelected(s) || !doc.sk.worldVertices(doc.sk.slots[s], *doc.sk.attachmentFor(doc.sk.slots[s]), v)) continue;
        for (size_t k = 0; k + 1 < v.size(); k += 2) add(v[k], v[k + 1]);
    }
    if (x1 < x0) { zoomToFit(); return; }
    const float least = 60 - std::max(x1 - x0, y1 - y0); // one point: not zoomed in without end
    if (least > 0) { x0 -= least / 2; x1 += least / 2; y0 -= least / 2; y1 += least / 2; }
    showInView(x0, y0, x1, y1, true);
}

void Editor::zoom100() {
    stopGlides();
    viewTo.x = camX; viewTo.y = camY; viewTo.zoom = 1;
    viewTo.active = true;
    if (!gPrefs.uiAnimations) { zoom = 1; viewTo.active = false; }
}

void Editor::wheelZoom(float steps, ImVec2 at) {
    if (!gPrefs.zoomToMouse) at = ImVec2(vpOrigin.x + vpSize.x / 2, vpOrigin.y + vpSize.y / 2);
    fling = ImVec2(0, 0);
    viewTo.active = false;
    const float to = clampf(zoom * std::exp(glideZoom.left + steps * std::log(1.15f)), kMinZoom, kMaxZoom);
    glideZoom.left = std::log(to / zoom);
    glideAt = at;
    glideEnd = ImGui::GetTime() + 0.6;
}

void Editor::stepView() {
    const float dt = ImGui::GetIO().DeltaTime;
    if (viewTo.active) {
        const float part = 1 - std::exp(-16 * std::min(dt, 1 / 30.0f));
        camX += (viewTo.x - camX) * part;
        camY += (viewTo.y - camY) * part;
        zoom *= std::pow(viewTo.zoom / zoom, part);
        if (std::fabs(std::log(viewTo.zoom / zoom)) < 0.002f && (std::fabs(viewTo.x - camX) + std::fabs(viewTo.y - camY)) * zoom < 0.5f) {
            camX = viewTo.x; camY = viewTo.y; zoom = viewTo.zoom;
            viewTo.active = false;
        }
    }
    if (flinging()) {
        const float t = std::min(dt, 1 / 30.0f), slow = std::exp(-6 * t);
        camX -= fling.x * t / zoom;
        camY += fling.y * t / zoom;
        fling = ImVec2(fling.x * slow, fling.y * slow);
        if (std::hypot(fling.x, fling.y) < 25) fling = ImVec2(0, 0);
    }
    if (glideZoom.left != 0) {
        const Vec2 fixed = toWorld(glideAt); // stays under the pointer
        zoom = clampf(zoom * std::exp(glideZoom.take(dt, 0.002f)), kMinZoom, kMaxZoom);
        camX = fixed.x - (glideAt.x - vpOrigin.x - vpSize.x / 2) / zoom;
        camY = fixed.y + (glideAt.y - vpOrigin.y - vpSize.y / 2) / zoom;
    }
}

// The wheel over the frames: zoom about the pointer, or scroll the rows or the frames.
void Editor::timelineWheel(bool graph, bool zoomFrames, bool rows, float rowStep) {
    const ImGuiIO& io = ImGui::GetIO();
    if (glideInGraph != graph) glideFrames = glideFrameZoom = glideRows = Glide();
    glideInGraph = graph;
    glideEnd = ImGui::GetTime() + 0.6;
    if (zoomFrames) {
        const float to = clampf(tlZoom * std::exp(glideFrameZoom.left + io.MouseWheel * std::log(1.2f)), 1, 80);
        glideFrameZoom.left = std::log(to / tlZoom);
        glideFrameAt = io.MousePos.x;
    } else if (rows) glideRows.left = std::max(-tlRowScroll, glideRows.left - io.MouseWheel * rowStep);
    else glideFrames.left = std::max(-tlScroll, glideFrames.left - io.MouseWheel * 5);
}

void Editor::stepTimeline(bool graph, float frameZeroX) { // frameZeroX: where the first visible frame is drawn
    if (glideInGraph != graph) return;
    const float dt = ImGui::GetIO().DeltaTime;
    if (glideFrameZoom.left != 0) {
        const float f = (glideFrameAt - frameZeroX) / tlZoom + tlScroll;
        tlZoom = clampf(tlZoom * std::exp(glideFrameZoom.take(dt, 0.002f)), 1, 80);
        tlScroll = std::max(0.0f, f - (glideFrameAt - frameZeroX) / tlZoom);
    }
    if (glideFrames.left != 0) tlScroll = std::max(0.0f, tlScroll + glideFrames.take(dt, 0.4f / tlZoom));
    if (glideRows.left != 0) tlRowScroll = std::max(0.0f, tlRowScroll + glideRows.take(dt, 0.5f));
}

// ImGui moves a panel in one jump when the wheel turns: it is sent there in a few short steps instead. Called right after
// NewFrame, before the panels take their new place.
void Editor::smoothPanelScroll() {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    if (!gPrefs.smoothScroll || ImGui::IsAnyMouseDown()) { scrollGoalWindow = 0; return; } // a scroll bar being dragged has the say
    ImGuiWindow* w = g.WheelingWindow;
    if (g.IO.MouseWheel != 0 && w && w->ScrollTarget.y < FLT_MAX) {
        if (scrollGoalWindow != w->ID) scrollGoal = w->Scroll.y;
        scrollGoalWindow = w->ID;
        scrollGoal += w->ScrollTarget.y - w->Scroll.y;
    }
    if (!scrollGoalWindow) return;
    w = ImGui::FindWindowByID(scrollGoalWindow);
    if (!w || !w->WasActive) { scrollGoalWindow = 0; return; }
    scrollGoal = clampf(scrollGoal, 0, w->ScrollMax.y);
    const float d = scrollGoal - w->Scroll.y, part = d * (1 - std::exp(-22 * std::min(g.IO.DeltaTime, 1 / 30.0f)));
    const float step = std::fabs(d) <= 1.5f ? d : std::fabs(part) < 1 ? (d > 0 ? 1.0f : -1.0f) : part; // scrolling is in whole pixels
    ImGui::SetScrollY(w, w->Scroll.y + step);
    if (step == d) scrollGoalWindow = 0;
}

// Tooltips come after a short rest on the item; the next one along comes at once. F1 shows one right away, also when they are
// turned off. A tooltip that says something while a button is held (a value, what is being dragged) is always there.
void Editor::tickTooltips() {
    constexpr double kDelay = 0.4;
    ImGuiContext& g = *ImGui::GetCurrentContext();
    const double now = ImGui::GetTime();
    bool any = false;
    for (const ImGuiWindow* w : g.Windows) any |= w->Active && (w->Flags & ImGuiWindowFlags_Tooltip) && !w->Hidden;
    if (any && !tipActive) tipSince = tipSeen >= 0 && now - tipSeen < 0.3 ? now - kDelay : now;
    tipActive = any;
    if (!any) tipNow = false;
    const bool shown = tipNow || g.DragDropActive || ImGui::IsAnyMouseDown() || (gPrefs.tooltips && now - tipSince >= kDelay);
    tipWaiting = any && !shown && gPrefs.tooltips;
    if (any && shown) tipSeen = now;
    if (any && !shown)
        for (ImGuiWindow* w : g.Windows) if (w->Active && (w->Flags & ImGuiWindowFlags_Tooltip)) w->Hidden = true; // Render skips it
}

RenderOptions Editor::renderOptions() {
    RenderOptions o;
    o.bgA = bgA;
    o.bgB = gPrefs.background == 1 ? bgA : bgB;
    o.gradient = gPrefs.background == 2;
    o.smoothing = gPrefs.smoothing / 10.0f;
    o.anisotropic = gPrefs.anisotropic != 0;
    o.keepEdges = gPrefs.keepEdges != 0;
    o.cullBack = gPrefs.backfaceCulling != 0;
    o.missing = gPrefs.missingImages != 0;
    o.checker = (float)gPrefs.checkerSize; // world units: the checkerboard zooms with the view
    o.checkerWorld = true;
    o.slotVisible = [this](int s) { return slotVisible(s); };
    return o;
}

bool Editor::boneVisible(int b) const {
    // A hidden bone is not drawn or picked, but its children and its images still are (hide the subtree with a right click on the eye).
    return b >= 0 && b < (int)doc.data.bones.size() && doc.data.bones[b].visible;
}

bool Editor::slotVisible(int s) const {
    if (s < 0 || s >= (int)doc.data.slots.size()) return false;
    if (meshIsolate && meshMode != MeshMode::Off) { // Isolate: only the attachment being edited stays visible
        for (auto it = doc.selection.rbegin(); it != doc.selection.rend(); ++it)
            if (it->type == SelType::Attachment) { if (it->index != s) return false; break; }
    }
    return showImages && doc.data.slots[s].visible;
}

Attachment* Editor::selectedAttachment(int* slotOut) {
    // The most recently selected attachment, so bones can be added to the selection (e.g. to bind weights).
    Sel p;
    for (auto it = doc.selection.rbegin(); it != doc.selection.rend(); ++it)
        if (it->type == SelType::Attachment) { p = *it; break; }
    if (p.type != SelType::Attachment) return nullptr;
    if (slotOut) *slotOut = p.index;
    for (int s : {doc.skin, 0})
        if (s >= 0 && s < (int)doc.data.skins.size())
            if (Attachment* a = doc.data.skins[s].get(p.index, p.name)) return a;
    return nullptr;
}

std::string Editor::selectionName(const Sel& p) const {
    std::string n;
    switch (p.type) {
    case SelType::Bone: n = doc.data.bones[p.index].name; break;
    case SelType::Slot: n = doc.data.slots[p.index].name; break;
    case SelType::Attachment: n = p.name; break;
    case SelType::Ik: n = doc.data.ik[p.index].name; break;
    case SelType::Transform: n = doc.data.transforms[p.index].name; break;
    case SelType::Path: n = doc.data.paths[p.index].name; break;
    case SelType::Physics: n = doc.data.physics[p.index].name; break;
    case SelType::Slider: n = doc.data.sliders[p.index].name; break;
    case SelType::Skin: n = doc.data.skins[p.index].name; break;
    case SelType::Animation: n = doc.data.animations[p.index].name; break;
    case SelType::Event: n = doc.data.events[p.index].name; break;
    default: break;
    }
    return n;
}

void Editor::beginRename() {
    const Sel p = doc.primary();
    const std::string n = selectionName(p);
    if (n.empty()) return;
    renameBuffer = n;
    renaming = true;
}

void Editor::newAnimation() {
    int i = doc.createAnimation("animation");
    doc.setMode(Mode::Animate);
    doc.animation = i;
    doc.selection = {{SelType::Animation, i, ""}};
    beginRename(); // the Rename dialog: type a name and press Enter, or Esc to keep "animation"
}

// ---- frame ----

void Editor::dockLayout(unsigned dockId) {
    ImGui::DockBuilderRemoveNode(dockId);
    ImGui::DockBuilderAddNode(dockId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockId, ImGui::GetMainViewport()->WorkSize);
    ImGuiID main = dockId;
    // The side panels keep their width when the window grows, and the first layout is made before the window is maximised:
    // a plain share of that small window left them far too narrow, so they get a comfortable width of their own.
    const float rightShare = std::clamp(360 * uiScale / std::max(1.0f, ImGui::GetMainViewport()->WorkSize.x), 0.24f, 0.45f);
    ImGuiID right = ImGui::DockBuilderSplitNode(main, ImGuiDir_Right, rightShare, nullptr, &main);
    ImGuiID bottom = ImGui::DockBuilderSplitNode(main, ImGuiDir_Down, 0.30f, nullptr, &main);
    ImGuiID rightBottom = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.42f, nullptr, &right);
    ImGui::DockBuilderDockWindow(trWindow("Viewport"), main);
    ImGui::DockBuilderDockWindow(trWindow("Properties"), rightBottom);
    ImGui::DockBuilderDockWindow(trWindow("Dopesheet"), bottom);
    ImGui::DockBuilderDockWindow(trWindow("Graph"), bottom);
    ImGui::DockBuilderDockWindow(trWindow("Animations"), rightBottom);
    ImGui::DockBuilderDockWindow(trWindow("Skins"), right);
    ImGui::DockBuilderDockWindow(trWindow("Events"), right);
    ImGui::DockBuilderDockWindow(trWindow("Mesh Tools"), rightBottom);
    ImGui::DockBuilderDockWindow(trWindow("Weights"), rightBottom);
    ImGui::DockBuilderDockWindow(trWindow("Preview"), bottom);
    ImGui::DockBuilderDockWindow(trWindow("Metrics"), rightBottom);
    ImGui::DockBuilderDockWindow(trWindow("Outline"), right);
    ImGui::DockBuilderDockWindow(trWindow("Tree"), right);
    ImGui::DockBuilderDockWindow(trWindow("Problems"), bottom);
    ImGui::DockBuilderDockWindow(trWindow("Properties"), rightBottom);
    ImGui::DockBuilderDockWindow(trWindow("Dopesheet"), bottom);
    ImGui::DockBuilderFinish(dockId);
}

bool Editor::keyPressedMapped(ImGuiKey logical, bool repeat) const {
    auto it = keyRemap.find(logical);
    return ImGui::IsKeyPressed(it != keyRemap.end() ? it->second : logical, repeat);
}

static ImGuiKey keyFromName(const std::string& name) {
    for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; k++)
        if (name == ImGui::GetKeyName((ImGuiKey)k)) return (ImGuiKey)k;
    return ImGuiKey_None;
}

void Editor::loadKeyRemap() {
    keyRemap.clear();
    std::string text;
    if (!readTextFile(joinPath(appDataDir(), "hotkeys_remap.txt"), text)) return;
    std::istringstream in(text);
    std::string a, b;
    while (in >> a >> b) {
        ImGuiKey from = keyFromName(a), to = keyFromName(b);
        if (from != ImGuiKey_None && to != ImGuiKey_None && from != to) keyRemap[from] = to;
    }
}

void Editor::saveKeyRemap() const {
    std::string out;
    for (auto& [from, to] : keyRemap) out += std::string(ImGui::GetKeyName(from)) + " " + ImGui::GetKeyName(to) + "\n";
    writeTextFile(joinPath(appDataDir(), "hotkeys_remap.txt"), out);
}

namespace {
// The room a dock node needs so that every panel in it stays readable.
ImVec2 dockNeed(const ImGuiDockNode* n, ImVec2 leaf) {
    if (n->IsLeafNode()) return leaf;
    const ImGuiDockNode *a = n->ChildNodes[0], *b = n->ChildNodes[1];
    if (!a->IsVisible || !b->IsVisible) return dockNeed(b->IsVisible ? b : a, leaf);
    const ImVec2 na = dockNeed(a, leaf), nb = dockNeed(b, leaf);
    ImVec2 r(std::max(na.x, nb.x), std::max(na.y, nb.y));
    const int ax = n->SplitAxis;
    r[ax] = na[ax] + nb[ax] + ImGui::GetStyle().DockingSeparatorSize;
    return r;
}

// The Tree and Properties column: a list needs no more than about a third of the window, the rest belongs to the canvas.
bool holdsSidePanel(const ImGuiDockNode* n) {
    if (!n || !n->IsVisible) return false;
    if (!n->IsLeafNode()) return holdsSidePanel(n->ChildNodes[0]) || holdsSidePanel(n->ChildNodes[1]);
    for (const char* name : {"Tree", "Properties"})
        if (const ImGuiWindow* w = ImGui::FindWindowByName(trWindow(name)); w && n->Windows.contains(const_cast<ImGuiWindow*>(w))) return true;
    return false;
}
// A column that is sliding open right now may be narrower than a panel normally gets.
ImGuiID slidingNode = 0;

// While its splitter is dragged, the mouse is read as if it stopped at the limit: [min, max] of the mouse x.
struct SplitterStop { bool on = false; float lo = 0, hi = 0; } splitterStop;

void keepDockNode(ImGuiDockNode* n, ImVec2 size, ImVec2 leaf) {
    if (n->IsLeafNode()) return;
    ImGuiDockNode *a = n->ChildNodes[0], *b = n->ChildNodes[1];
    if (!a->IsVisible || !b->IsVisible) { keepDockNode(b->IsVisible ? b : a, size, leaf); return; }
    const int ax = n->SplitAxis;
    const float avail = size[ax] - ImGui::GetStyle().DockingSeparatorSize;
    const float needA = dockNeed(a, leaf)[ax], needB = dockNeed(b, leaf)[ax];
    if (avail < needA + needB) return; // no room for everything (a very small window): ImGui shares it out
    // The same three cases as ImGui: the side next to the viewport keeps its own size, two side panels share by ratio.
    float sa;
    if (a->SizeRef[ax] != 0 && b->HasCentralNodeChild) sa = a->SizeRef[ax];
    else if (b->SizeRef[ax] != 0 && a->HasCentralNodeChild) sa = avail - b->SizeRef[ax];
    else {
        const float sum = a->SizeRef[ax] + b->SizeRef[ax];
        sa = sum > 0 ? avail * a->SizeRef[ax] / sum : avail / 2;
    }
    float lo = needA, hi = avail - needB;
    if (ax == ImGuiAxis_X && a->HasCentralNodeChild != b->HasCentralNodeChild) {
        const float widest = std::max(480 * leaf.x / kPanelMinW, avail * 0.34f);
        if (b->HasCentralNodeChild && holdsSidePanel(a)) hi = std::clamp(widest, lo, hi);
        if (a->HasCentralNodeChild && holdsSidePanel(b)) lo = std::clamp(avail - widest, lo, hi);
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        const int key = (int)n->ID;
        if (n->HostWindow && g.ActiveId && g.ActiveId == ImHashStr("##Splitter", 0, ImHashData(&key, sizeof key, n->HostWindow->ID))) {
            const float grip = g.ActiveIdClickOffset.x - g.WindowsBorderHoverPadding;
            splitterStop = {true, n->Pos.x + std::floor(lo) + grip, n->Pos.x + std::floor(hi) + grip};
        }
    }
    if (slidingNode && (a->ID == slidingNode || b->ID == slidingNode)) { lo = 0; hi = avail; }
    const float fixed = std::floor(std::clamp(sa, lo, hi));
    if (std::fabs(fixed - sa) >= 1) { a->SizeRef[ax] = fixed; b->SizeRef[ax] = avail - fixed; }
    ImVec2 as = size, bs = size;
    as[ax] = fixed;
    bs[ax] = avail - fixed;
    keepDockNode(a, as, leaf);
    keepDockNode(b, bs, leaf);
}
} // namespace

void Editor::keepDockSizes() {
    dropStaleTabBars();
    const ImVec2 leaf(kPanelMinW * uiScale, kPanelMinH * uiScale);
    ImGuiStorage& nodes = ImGui::GetCurrentContext()->DockContext.Nodes;
    for (int i = 0; i < nodes.Data.Size; i++) {
        ImGuiDockNode* n = (ImGuiDockNode*)nodes.Data[i].val_p;
        if (n && n->LastBgColor == IM_COL32_WHITE) n->LastBgColor = ImGui::GetColorU32(ImGuiCol_WindowBg); // ImGui fills a new area white until its panel is drawn
        if (n && n->IsRootNode() && n->IsSplitNode()) keepDockNode(n, n->IsDockSpace() ? ImGui::GetMainViewport()->WorkSize : n->Size, leaf);
    }
}

void Editor::redockLeftovers() {
    if (redock.empty()) return;
    for (const auto& [name, where] : redock) {
        const ImGuiWindow* host = where == Redock::BesideViewport ? ImGui::FindWindowByName(trWindow("Viewport")) : where == Redock::WithProperties ? ImGui::FindWindowByName(trWindow("Properties")) : nullptr;
        ImGui::DockBuilderDockWindow(trWindow(name.c_str()), host ? host->DockId : 0); // its place in the other layout means nothing here
        if (where == Redock::Right) dockOnRight(name.c_str());
    }
    redock.clear();
}

void Editor::orderToolbarWindows() {
    ImGuiWindow* vw = ImGui::FindWindowByName(trWindow("Viewport"));
    if (!vw || !vw->Active) return;
    ImGuiWindow* host = vw->RootWindowDockTree;
    const ImVector<ImGuiWindow*>& all = ImGui::GetCurrentContext()->Windows;
    auto isTool = [](const ImGuiWindow* w) { return std::strncmp(w->Name, "##tb", 4) == 0; };
    for (const char* name : {"##tbTools", "##tbTransform", "##tbAxes", "##tbView", "##tbOptions", "##tbStartHints", "##tbNextHint"}) {
        ImGuiWindow* tool = ImGui::FindWindowByName(name);
        if (!tool || !tool->Active) continue;
        if (ImGui::FindWindowDisplayIndex(tool) < ImGui::FindWindowDisplayIndex(host)) ImGui::BringWindowToDisplayFront(tool);
        // The lowest window above the viewport: the tool panel goes right under it.
        for (int i = ImGui::FindWindowDisplayIndex(host) + 1; i < all.Size; i++) {
            ImGuiWindow* w = all[i];
            if (!w->Active || isTool(w) || w->RootWindowDockTree != w) continue;
            if (ImGui::FindWindowDisplayIndex(tool) > i) ImGui::BringWindowToDisplayBehind(tool, w);
            break;
        }
    }
}

void Editor::frame(float dt) {
    doc.finishEdit(); // the number typed in the last frame
    smoothPanelScroll();
    if (!doc.playing && wasPlaying) stopAllAudio();
    wasPlaying = doc.playing;
    if (gliding() && !viewTo.active && ImGui::GetTime() > glideEnd) stopGlides();
    exportJob.step(40);
    const bool exporting = exportWindow; // files dropped on the window wait until the export is closed
    if (!exporting && !pendingImages.empty()) {
        const std::vector<std::string> files = std::move(pendingImages);
        pendingImages.clear();
        showHome = false;
        cmdImportImageFiles(files);
    }
    if (!exporting && !pendingOpen.empty()) {
        std::string p = pendingOpen;
        pendingOpen.clear();
        openPath(p);
    }

    // Playback advances time before posing.
    if (doc.playing && doc.mode == Mode::Animate) {
        float dur = doc.playDuration();
        float start = doc.loopStart >= 0 ? doc.loopStart : 0, end = doc.loopEnd >= 0 ? doc.loopEnd : dur;
        float t = doc.time + dt * doc.speed * (doc.playBackward ? -1 : 1);
        if (end > start) {
            if (t > end) t = doc.loop ? start + std::fmod(t - start, end - start) : end;
            if (t < start) t = doc.loop ? end - std::fmod(start - t, end - start) : start;
            if (!doc.loop && (t == end || t == start)) doc.playing = false;
        } else t = 0;
        doc.clearPending();
        // Events with audio play as the playhead passes them (forward playback only).
        if (!doc.playBackward && audioEnabled)
            if (Animation* an = doc.currentAnimation())
                for (const FiredEvent& e : eventsBetween(doc.data, *an, doc.time, t, doc.loop)) {
                    if (e.event < 0) continue;
                    const EventData& ed = doc.data.events[e.event];
                    if (ed.audio.empty()) continue;
                    std::string path = ed.audio;
                    bool absolute = path.size() > 1 && (path[1] == ':' || path[0] == '/' || path[0] == '\\');
                    if (!absolute) {
                        std::string base = !doc.data.audioPath.empty() ? doc.data.audioPath : (doc.projectPath.empty() ? doc.imagesDir : parentDir(doc.projectPath));
                        if (!doc.data.audioPath.empty() && !(doc.data.audioPath.size() > 1 && doc.data.audioPath[1] == ':') && !doc.projectPath.empty())
                            base = joinPath(parentDir(doc.projectPath), doc.data.audioPath);
                        path = joinPath(base, path);
                    }
                    playAudioFile(path, e.volume);
                }
        audioTrackTick(t);
        doc.time = t;
    } else audioTrackTick(doc.time);
    tickRagdoll(dt);
    doc.updatePose(doc.playing ? dt * doc.speed : 0);
    recordRagdoll();

    // Any menu or panel can add or remove bones and slots; the ones drawn after it in this frame must find them posed.
    tickHiddenPanels();
    menuBar();
    settlePose();
    // Panels never get squeezed to a sliver: the splitters stop at a readable size, and a saved layout that is too narrow is widened.
    splitterStop.on = false;
    tickPanelSlide(dt);
    slidingNode = slideNode;
    keepDockSizes();
    ImVec2& mouse = ImGui::GetIO().MousePos;
    const ImVec2 mouseWas = mouse;
    if (splitterStop.on) mouse.x = std::clamp(mouse.x, splitterStop.lo, splitterStop.hi);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(slideNode ? 32.0f : kPanelMinW * uiScale, kPanelMinH * uiScale));
    ImGuiID dockId = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), ImGuiDockNodeFlags_None);
    ImGui::PopStyleVar();
    mouse = mouseWas;
    static int focusDefaults = 0;
    if (resetLayout && !hiddenPanels.empty()) showHiddenPanels();
    if (resetLayout || !ImGui::DockBuilderGetNode(dockId)->IsSplitNode()) {
        dockLayout(dockId);
        resetLayout = false;
        settleFrames = 4;
        focusDefaults = 2;
        for (const auto& [name, shown] : toolPanels()) { // not part of the standard layout: the open ones go to the right again
            ImGui::DockBuilderDockWindow(trWindow(name), 0);
            if (*shown) dockOnRight(name);
        }
    }
    const bool redocked = !redock.empty() && redockShowViewport;
    redockLeftovers();
    if (redocked) focusDefaults = std::max(focusDefaults, 2);
    dockOpenedPanels();
    if (!exporting) shortcuts();
    settlePose();
    dopesheetFocused = false; // the dopesheet sets it again below while it has focus (read by shortcuts() next frame)

    viewport();
    settlePose();
    if (showTree) treeView();
    settlePose();
    if (showProps) propertiesView();
    settlePose();
    if (showDopesheet) dopesheetView();
    settlePose();
    if (showGraph) graphView();
    if (graphDrag > 0 && --graphDrag == 0) doc.commitEdit(); // the graph was closed in the middle of a drag
    settlePose();
    if (showAnimations) animationsView();
    settlePose();
    if (showSkins) skinsView();
    settlePose();
    if (showEvents) eventsView();
    settlePose();
    if (showPreview) previewView(dt);
    settlePose();
    if (showMetrics) metricsView();
    settlePose();
    if (showOutline) outlineView();
    settlePose();
    if (showProblems) problemsView();
    settlePose();
    // Mesh editing and the Weights view exclude each other. Choosing Edit Mesh while Weights is active asks the user to
    // leave it first (Apply, or a double click on empty space); choosing Weights while editing a mesh just leaves Edit Mesh.
    if (doc.tool == Tool::Weights && meshMode != MeshMode::Off) {
        meshMode = MeshMode::Off; newHull.clear();
        if (prevFrameTool == Tool::Weights) {
            weightsNoticeUntil = ImGui::GetTime() + 6;
            setStatus("Leave the Weights view first to edit the mesh: click Apply in Weights, or double-click empty space");
        }
    }
    prevFrameTool = doc.tool;
    if (showMeshTools) meshToolsView();
    else if (meshMode != MeshMode::Off) { meshMode = MeshMode::Off; newHull.clear(); meshSelection.clear(); } // closing Mesh Tools leaves Edit Mesh
    if (showWeights) weightsView();
    settlePose();
    if (showExport) exportDialog();
    settlePose();
    if (showPacker) packerDialog();
    settlePose();
    if (showAutoRig) autoRigDialog();
    settlePose();
    if (showMotionLibrary) motionLibraryDialog();
    settlePose();
    drawPanel(showReferences, &Editor::referencesWindow);
    settlePose();
    if (showRigTemplate) rigTemplateDialog();
    settlePose();
    if (showStateMachine) stateMachineWindow();
    else smGraphFocused = false;
    if (showGameExport) gameExportDialog();
    settlePose();
    if (showMirrorBones) mirrorBonesDialog();
    settlePose();
    if (showShareLink) shareLinkDialog();
    settlePose();
    drawPanel(showAnimLayers, &Editor::layersWindow);
    settlePose();
    drawPanel(showPoses, &Editor::poseLibraryWindow);
    settlePose();
    drawPanel(showRootMotion, &Editor::rootMotionWindow);
    settlePose();
    drawPanel(showRagdoll, &Editor::ragdollWindow);
    settlePose();
    if (showUnpacker) unpackerDialog();
    settlePose();
    if (showLayouts) layoutsDialog();
    settlePose();
    deleteDialog();
    settlePose();
    recoveryDialog();
    crashReportDialog();
    autosaveTick();
    if (!exporting) layeredWatchTick(); // a changed picture is loaded after the export
    exportProgressWindow(dt);
    if (showSettings) settingsDialog();
    if (showAbout) aboutDialog();
    if (showHistory) historyDialog();
    if (showHotkeys) hotkeysDialog();
    openProjectDialog();
    settlePose();
    panelHeaderMenu();
    if (focusDefaults > 0 && --focusDefaults == 0) { // bring the primary tab of each dock area to the front
        ImGui::SetWindowFocus(trWindow("Tree"));
        ImGui::SetWindowFocus(trWindow("Properties"));
        ImGui::SetWindowFocus(trWindow("Dopesheet"));
        ImGui::SetWindowFocus(trWindow("Viewport"));
    }

    // Rename popup (F2).
    if (renaming) { ImGui::OpenPopup("Rename"); renaming = false; }
    if (ImGui::BeginPopupModal("Rename", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        static char buf[256];
        if (ImGui::IsWindowAppearing()) {
            strncpy_s(buf, renameBuffer.c_str(), _TRUNCATE);
            ImGui::SetKeyboardFocusHere();
        }
        bool enter = ImGui::InputText("##name", buf, sizeof buf, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        if (enter || ImGui::Button(tr("OK"), ImVec2(100 * uiScale, 0))) {
            if (!doc.renameSelection(buf)) setStatus("Name is empty or already used");
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Cancel"), ImVec2(100 * uiScale, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // Status line (bottom-left overlay).
    if (!status.empty() && ImGui::GetTime() < statusUntil) {
        ImVec2 p = ImGui::GetMainViewport()->WorkPos;
        ImVec2 s = ImGui::GetMainViewport()->WorkSize;
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        ImVec2 ts = ImGui::CalcTextSize(status.c_str());
        ImVec2 a(p.x + 12, p.y + s.y - ts.y - 16);
        dl->AddRectFilled(ImVec2(a.x - 6, a.y - 4), ImVec2(a.x + ts.x + 6, a.y + ts.y + 4), (theme::hex(theme::kPanel) & 0x00FFFFFF) | (235u << 24), 3);
        dl->AddText(a, theme::hex(theme::kText), status.c_str());
    }

    orderToolbarWindows();
    shrinkDraggedOut();
    drawPanelEdges();
    finishExtrasEdit();
    homeWindow();
    tickTooltips();
    // The start-up splash is drawn last so it sits over everything.
    splash.draw(gfx, uiScale, [](const char* url) { openUrl(url); });
}

void Editor::menuBar() {
    // The title bar: no borders, a dark slate bar with the logo, the menus, quick icons and the window buttons.
    const float u = uiScale;
    headerHeight = std::floor(26 * u);
    headerHot.clear();
    if (!headerLogo) {
        std::vector<uint8_t> bytes, px;
        HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(302), RT_RCDATA);
        if (r) {
            HGLOBAL g = LoadResource(nullptr, r);
            const uint8_t* p = g ? (const uint8_t*)LockResource(g) : nullptr;
            int w = 0, h = 0;
            if (p && decodeImageMemory(p, SizeofResource(nullptr, r), w, h, px)) headerLogo = gfx.createTexture(w, h, px.data());
        }
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4 * u, 0)); // in a menu bar this is the gap between the menu titles
    ImGui::PushStyleColor(ImGuiCol_MenuBarBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg)); // the theme's own grey: the bar blends into the window
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9 * u, (headerHeight - ImGui::GetFontSize()) / 2)); // sets the bar's height
    bool barOpen = ImGui::BeginMainMenuBar();
    ImGui::PopStyleVar();
    if (!barOpen) { ImGui::PopStyleColor(); ImGui::PopStyleVar(3); return; }
    if (headerLogo) { // the app icon at the left
        ImVec2 p = ImGui::GetMainViewport()->Pos;
        ImGui::GetWindowDrawList()->AddImage((ImTextureID)headerLogo, ImVec2(p.x + 8 * u, p.y + (headerHeight - 16 * u) / 2), ImVec2(p.x + 8 * u + 16 * u, p.y + (headerHeight + 16 * u) / 2));
    }
    ImGui::SetCursorPosX(30 * u);
    if (headerMenu(tr("File"))) {
        if (iconMenuItem(Icon::DocNew, tr("New Project"), "Ctrl+Shift+N")) cmdNew();
        if (iconMenuItem(Icon::Folder, tr("Open Project..."), "Ctrl+O")) cmdOpen();
        if (iconBeginMenu(Icon::Animations, tr("Recent Projects"), !doc.recentFiles.empty())) {
            for (auto& r : std::vector<std::string>(doc.recentFiles))
                if (ImGui::MenuItem(r.c_str())) openPath(r);
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (iconMenuItem(Icon::Save, tr("Save Project"), "Ctrl+S")) cmdSave();
        if (iconMenuItem(Icon::SaveAs, tr("Save Project As..."), "Ctrl+Shift+S")) cmdSaveAs();
        ImGui::BeginDisabled(doc.projectPath.empty());
        if (iconMenuItem(Icon::Undo, tr("Project History..."))) openHistory();
        ImGui::EndDisabled();
        ImGui::Separator();
        if (iconMenuItem(Icon::Import, tr("Import Data (Spine JSON)..."))) cmdImportData();
        if (iconMenuItem(Icon::Psd, tr("Import PSD / Aseprite / Krita..."))) cmdImportPsd();
        if (iconMenuItem(Icon::Sync, tr("Reload Linked Images"), nullptr, false, !doc.layeredSources.empty())) reloadLayeredSources(true);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", tr("Read the imported PSD, Aseprite and Krita files again. Osteon also does this by itself when one is saved (Settings > Files)."));
        if (iconMenuItem(Icon::Slot, tr("Import Image..."))) cmdImportImages(false);
        if (iconMenuItem(Icon::ImagesFolder, tr("Import Multiple Images..."))) cmdImportImages(true);
        if (iconMenuItem(Icon::ImagesFolder, tr("Set Images Folder..."))) cmdImportImagesFolder();
        if (iconMenuItem(Icon::Slot, tr("Create Slots For Unused Images"), nullptr, false, !doc.imagesDir.empty())) {
            int n = doc.importImagesAsSlots();
            setStatus(std::to_string(n) + " slots created");
        }
        ImGui::Separator();
        if (iconMenuItem(Icon::Export, tr("Export..."), "Ctrl+E")) showExport = true;
        if (iconMenuItem(Icon::Export, tr("Export to Game Engine..."))) showGameExport = true;
        if (iconMenuItem(Icon::Globe, tr("Share Link..."))) { showShareLink = true; shareLink.clear(); }
        if (iconMenuItem(Icon::Atlas, tr("Texture Packer..."), "Ctrl+P")) showPacker = true;
        if (iconMenuItem(Icon::Atlas, tr("Texture Unpacker..."))) showUnpacker = true;
        ImGui::Separator();
        if (iconMenuItem(Icon::Gear, tr("Settings..."), "F12")) showSettings = true;
        ImGui::Separator();
        if (iconMenuItem(Icon::Exit, tr("Exit"), "Alt+F4")) PostMessageW(hwnd, WM_CLOSE, 0, 0);
        headerMenuEnd();
    }
    if (headerMenu(tr("Edit"))) {
        std::string u = "Undo " + (meshMode == MeshMode::New ? std::string("hull vertex") : doc.undoLabel()), r = "Redo " + doc.redoLabel();
        if (iconMenuItem(Icon::Undo, u.c_str(), "Ctrl+Z", false, canUndo())) undo();
        if (iconMenuItem(Icon::Redo, r.c_str(), "Ctrl+Shift+Z", false, canRedo())) redo();
        ImGui::Separator();
        if (iconMenuItem(Icon::Pencil, tr("Rename"), "F2", false, !doc.selection.empty())) beginRename();
        if (iconMenuItem(Icon::Copy, tr("Duplicate"), "Ctrl+D", false, !doc.selection.empty())) doc.duplicateSelection();
        if (iconMenuItem(Icon::Delete, tr("Delete"), "Del", false, !doc.selection.empty())) requestDelete();
        if (iconMenuItem(Icon::DotOff, tr("Deselect"), "Esc")) doc.clearSelection();
        ImGui::Separator();
        if (iconMenuItem(Icon::Animations, tr("Setup / Animate Mode"), "Ctrl+Tab")) doc.setMode(doc.mode == Mode::Setup ? Mode::Animate : Mode::Setup);
        ImGui::Separator();
        if (iconMenuItem(Icon::Bone, tr("Auto Rig..."))) showAutoRig = true;
        if (iconMenuItem(Icon::Skeleton, tr("Rig Template..."))) showRigTemplate = true;
        if (iconMenuItem(Icon::Mirror, tr("Mirror Bones..."), nullptr, false, !doc.selectedBones().empty())) showMirrorBones = true;
        if (iconMenuItem(Icon::Animations, tr("Motion Library..."))) showMotionLibrary = true;
        ImGui::Separator();
        hitboxMenuItems(); // Add Hitbox / Add Hurtbox (Hitboxes.cpp)
        headerMenuEnd();
    }
    if (headerMenu(tr("Window"))) {
        ImGui::MenuItem(tr("Tree"), "Alt+T", &showTree);
        ImGui::MenuItem(tr("Properties"), nullptr, &showProps);
        ImGui::MenuItem(tr("Dopesheet"), "Alt+D", &showDopesheet);
        ImGui::MenuItem(tr("Graph"), "Alt+G", &showGraph);
        ImGui::MenuItem(tr("Animations"), "Alt+A", &showAnimations);
        ImGui::MenuItem(tr("Skins"), "Alt+S", &showSkins);
        ImGui::MenuItem(tr("Events"), nullptr, &showEvents);
        ImGui::MenuItem(tr("Mesh Tools"), "Alt+E", &showMeshTools);
        ImGui::MenuItem(tr("Weights"), "Alt+W", &showWeights);
        ImGui::MenuItem(tr("Preview"), "Alt+R", &showPreview);
        ImGui::MenuItem(tr("Metrics"), "Alt+M", &showMetrics);
        ImGui::MenuItem(tr("Outline"), "Alt+O", &showOutline);
        ImGui::MenuItem(tr("Problems"), "Alt+B", &showProblems);
        ImGui::MenuItem(tr("Reference Layers"), nullptr, &showReferences);
        ImGui::MenuItem(tr("Animation Layers"), nullptr, &showAnimLayers);
        ImGui::MenuItem(tr("Pose Library"), nullptr, &showPoses);
        ImGui::MenuItem(tr("State Machine"), nullptr, &showStateMachine);
        ImGui::MenuItem(tr("Root Motion"), nullptr, &showRootMotion);
        ImGui::MenuItem(tr("Ragdoll"), nullptr, &showRagdoll);
        ImGui::Separator();
        ImGui::MenuItem(tr("Line Bones"), nullptr, &lineBonesAll);
        ImGui::MenuItem(tr("Ghosting"), "I", &ghosting);
        ImGui::MenuItem(tr("Rulers"), "Ctrl+Shift+R", &showRulers);
        if (ImGui::MenuItem(tr("Zoom To Fit"), "Ctrl+Shift+F")) zoomToFit();
        if (ImGui::MenuItem(tr("Zoom To Selection"), "Alt+F")) zoomToSelection();
        if (ImGui::MenuItem("Zoom To 100%", "Ctrl+F")) zoom100();
        ImGui::Separator();
        if (ImGui::MenuItem(tr("Show Hidden Tab Bars"), nullptr, false, anyHiddenTabBar())) showHiddenTabBars();
        if (ImGui::MenuItem(tr("Reset Layout"))) resetLayout = resetToolbarPanels = true;
        if (ImGui::BeginMenu(tr("Layouts"))) {
            std::vector<std::string> saved = listLayouts(layoutsDir());
            for (const std::string& n : saved)
                if (ImGui::MenuItem(n.c_str())) {
                    SavedLayout l;
                    if (loadLayout(layoutsDir(), n, l)) { applyLayout(l); setStatus("Layout loaded: " + n); }
                    else setStatus("Cannot read that layout");
                }
            if (!saved.empty()) ImGui::Separator();
            if (ImGui::MenuItem(tr("Save Layout As..."))) showLayouts = true;
            if (ImGui::MenuItem(tr("Manage Layouts..."), nullptr, false, !saved.empty())) showLayouts = true;
            ImGui::EndMenu();
        }
        headerMenuEnd();
    }
    if (headerMenu(tr("Help"))) {
        if (iconMenuItem(Icon::Home, tr("Home"))) openHome();
        if (iconMenuItem(Icon::Question, tr("Hotkeys"), "F1")) showHotkeys = true;
        if (iconMenuItem(Icon::Import, tr("Check for updates"))) { updates.start(); updateManual = true; setStatus(tr("Checking for updates...")); }
        if (iconMenuItem(Icon::Skeleton, tr("About Osteon"))) showAbout = true;
        headerMenuEnd();
    }
    // Quick icons: project, history, import / export, tools.
    headerSeparator();
    if (headerIcon("##hhome", Icon::Home, tr("Home"))) openHome();
    if (headerIcon("##hnew", Icon::DocNew, tr("New project (Ctrl+Shift+N)"))) cmdNew();
    if (headerIcon("##hopen", Icon::Folder, tr("Open project (Ctrl+O)"))) cmdOpen();
    if (headerIcon("##hsave", Icon::Save, tr("Save project (Ctrl+S)"))) cmdSave();
    headerSeparator();
    ImGui::BeginDisabled(!canUndo());
    if (headerIcon("##hundo", Icon::Undo, tr("Undo (Ctrl+Z)"))) undo();
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!canRedo());
    if (headerIcon("##hredo", Icon::Redo, tr("Redo (Ctrl+Shift+Z)"))) redo();
    ImGui::EndDisabled();
    headerSeparator();
    if (headerIcon("##himport", Icon::Import, tr("Import data (Spine JSON)..."))) cmdImportData();
    if (headerIcon("##hexport", Icon::Export, tr("Export... (Ctrl+E)"))) showExport = true;
    headerSeparator();
    if (headerIcon("##hatlas", Icon::Atlas, tr("Texture packer (Ctrl+P)"))) showPacker = true;
    if (headerIcon("##hsettings", Icon::Gear, tr("Settings (F12)"))) showSettings = true;
    // A newer release on GitHub: a green button that opens the download page.
    if (updates.newerAvailable()) {
        headerSeparator();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.13f, 0.55f, 0.27f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.17f, 0.66f, 0.33f, 1));
        std::string label = std::string(tr("Update")) + " " + updates.latest() + "##hupdate";
        if (ImGui::SmallButton(label.c_str())) openUrl(kReleasesPage);
        ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("A newer version of Osteon is available. Click to open the download page."));
    }
    if (updateManual && updates.state() != UpdateChecker::Running) {
        updateManual = false;
        if (updates.state() == UpdateChecker::Failed) setStatus(tr("Could not check for updates. Are you online?"));
        else if (updates.newerAvailable()) setStatus(std::string(tr("A newer version is available:")) + " " + updates.latest());
        else setStatus(std::string(tr("You have the latest version:")) + " " + kOsteonVersion);
    }
    const float headerLeft = ImGui::GetCursorPosX();
    headerViewsMenu();
    // The project name, centred (empty space: part of the drag area).
    {
        std::string title = doc.projectPath.empty() ? "Untitled" : fileName(doc.projectPath);
        if (doc.dirty) title += " *";
        ImGuiViewport* vp = ImGui::GetMainViewport();
        ImVec2 ts = ImGui::CalcTextSize(title.c_str());
        const float x = std::min(vp->Size.x / 2 - ts.x / 2, headerRight - 12 * uiScale - ts.x); // makes room for the icons of hidden panels
        if (x > headerLeft + 8 * uiScale) ImGui::GetWindowDrawList()->AddText(ImVec2(vp->Pos.x + x, vp->Pos.y + (headerHeight - ts.y) / 2), ImGui::GetColorU32(ImGuiCol_TextDisabled), title.c_str());
    }
    headerWindowButtons();
    ImGui::EndMainMenuBar();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void Editor::shortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput) { spaceTap = false; return; }
    bool ctrl = io.KeyCtrl, shift = io.KeyShift, alt = io.KeyAlt;
    auto pressed = [this](ImGuiKey k, bool repeat = false) { return keyPressedMapped(k, repeat); };

    if (ctrl && pressed(ImGuiKey_Z, true)) { shift ? redo() : undo(); return; }
    if (ctrl && pressed(ImGuiKey_Y, true)) { redo(); return; }
    if (ctrl && shift && pressed(ImGuiKey_N)) { cmdNew(); return; }
    if (ctrl && pressed(ImGuiKey_O)) { cmdOpen(); return; }
    if (ctrl && shift && pressed(ImGuiKey_S)) { cmdSaveAs(); return; }
    if (ctrl && pressed(ImGuiKey_S)) { cmdSave(); return; }
    if (ctrl && pressed(ImGuiKey_E)) { showExport = true; return; }
    if (ctrl && pressed(ImGuiKey_P)) { showPacker = true; return; }
    if (pressed(ImGuiKey_F12)) { showSettings = true; return; }
    if (pressed(ImGuiKey_F1)) { (tipActive && !tipNow && (tipWaiting || !gPrefs.tooltips) ? tipNow : showHotkeys) = true; return; } // a tooltip that is not showing yet, or the hotkeys
    if (ctrl && pressed(ImGuiKey_Tab)) { doc.setMode(doc.mode == Mode::Setup ? Mode::Animate : Mode::Setup); return; }
    if (ctrl && shift && pressed(ImGuiKey_F)) { zoomToFit(); return; }
    if (ctrl && !shift && pressed(ImGuiKey_F)) { zoom100(); return; }
    if (ctrl && shift && pressed(ImGuiKey_R)) { showRulers = !showRulers; return; }
    if (alt) {
        if (pressed(ImGuiKey_F)) zoomToSelection();
        if (pressed(ImGuiKey_T)) showTree = !showTree;
        if (pressed(ImGuiKey_D)) showDopesheet = !showDopesheet;
        if (pressed(ImGuiKey_G)) showGraph = !showGraph;
        if (pressed(ImGuiKey_A)) showAnimations = !showAnimations;
        if (pressed(ImGuiKey_S)) showSkins = !showSkins;
        if (pressed(ImGuiKey_E)) showMeshTools = !showMeshTools;
        if (pressed(ImGuiKey_W)) showWeights = !showWeights;
        if (pressed(ImGuiKey_R)) showPreview = !showPreview;
        if (pressed(ImGuiKey_M)) showMetrics = !showMetrics;
        if (pressed(ImGuiKey_O)) showOutline = !showOutline;
        if (pressed(ImGuiKey_B)) showProblems = !showProblems;
        return;
    }
    // Remaining single-key shortcuts only apply when no popup is open.
    if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return;
    if (ctrl && pressed(ImGuiKey_D)) { doc.duplicateSelection(); return; }
    // Weights tool, with a weighted mesh selected: Ctrl+A selects all its vertices, Ctrl+C / Ctrl+V copy and paste weights.
    if (ctrl && doc.tool == Tool::Weights) {
        int wsi = -1;
        Attachment* wa = selectedAttachment(&wsi);
        if (wa && wa->type == AttachmentType::Mesh && wa->isWeighted() && doc.mode == Mode::Setup) {
            if (pressed(ImGuiKey_A)) {
                meshSelection.clear();
                for (int k = 0; k < wa->vertexCount(); k++) meshSelection.push_back(k);
                return;
            }
            if (pressed(ImGuiKey_C) && !meshSelection.empty()) {
                std::vector<int> ordered = meshSelection;
                std::sort(ordered.begin(), ordered.end());
                weightClipboard = copyWeights(*wa, ordered);
                setStatus("Copied the weights of " + std::to_string(ordered.size()) + " vertices");
                return;
            }
            if (pressed(ImGuiKey_V) && !meshSelection.empty()) {
                std::vector<int> ordered = meshSelection;
                std::sort(ordered.begin(), ordered.end());
                doc.checkpoint("Paste weights");
                wa = selectedAttachment(&wsi);
                if (pasteWeights(*wa, doc.sk, ordered, weightClipboard)) setStatus("Pasted weights");
                else setStatus("Select the same number of vertices as were copied");
                return;
            }
        }
    }
    // Select all bones and slots, except while the dopesheet has focus: there Ctrl+A selects keys only (Timeline.cpp).
    if (ctrl && pressed(ImGuiKey_A)) { if (!dopesheetFocused) doc.selectAll(); return; }
    if (doc.mode == Mode::Setup && ctrl) { // copy / paste of objects and of their transform; draw order to the front / back
        if (!shift && pressed(ImGuiKey_C)) { setStatus(doc.copySelection() ? "Copied" : "Nothing to copy"); return; }
        if (!shift && pressed(ImGuiKey_V)) { int n = doc.pasteObjects(false); if (n) setStatus("Pasted " + std::to_string(n) + " object(s)"); return; }
        if (shift && pressed(ImGuiKey_C)) { setStatus(doc.copyTransform() ? "Transform copied" : "Nothing to copy"); return; }
        if (shift && pressed(ImGuiKey_V)) { int n = doc.pasteTransform(); if (n) setStatus("Transform pasted"); return; }
        if (pressed(ImGuiKey_Equal) || pressed(ImGuiKey_KeypadAdd)) { doc.moveSlotsInDrawOrder(Document::DrawOrderMove::ToFront); return; }
        if (pressed(ImGuiKey_Minus) || pressed(ImGuiKey_KeypadSubtract)) { doc.moveSlotsInDrawOrder(Document::DrawOrderMove::ToBack); return; }
    }
    if (ctrl && pressed(ImGuiKey_H)) { // show all bones/slots
        doc.checkpoint("Show all");
        for (auto& b : doc.data.bones) b.visible = true;
        for (auto& s : doc.data.slots) s.visible = true;
        return;
    }
    if (ctrl && pressed(ImGuiKey_B)) { showBones = !showBones; return; }
    if (ctrl && pressed(ImGuiKey_I)) { showImages = !showImages; return; }
    if (ctrl) return;

    if (smGraphFocused && (pressed(ImGuiKey_Delete) || pressed(ImGuiKey_Backspace))) return; // the State Machine graph deletes its own selection
    if (pressed(ImGuiKey_Delete) || pressed(ImGuiKey_Backspace)) {
        if (doc.mode == Mode::Animate && !selKeys.empty()) {
            // Handled by the dopesheet when it has focus; here delete selected keys too.
            if (Animation* an = doc.currentAnimation()) {
                doc.checkpoint("Delete keys");
                std::sort(selKeys.begin(), selKeys.end(), [](const KeyRef& a, const KeyRef& b) { return a.timeline != b.timeline ? a.timeline > b.timeline : a.key > b.key; });
                for (auto& k : selKeys)
                    if (k.timeline < (int)an->timelines.size() && k.key < (int)an->timelines[k.timeline].keys.size())
                        an->timelines[k.timeline].keys.erase(an->timelines[k.timeline].keys.begin() + k.key);
                an->timelines.erase(std::remove_if(an->timelines.begin(), an->timelines.end(), [](const Timeline& t) { return t.keys.empty(); }), an->timelines.end());
                selKeys.clear();
            }
        } else requestDelete();
        return;
    }
    if (pressed(ImGuiKey_F2)) { beginRename(); return; }
    if (refDrag.part.kind != RefHandle::Kind::None && pressed(ImGuiKey_Escape)) { cancelReferenceDrag(); return; }
    if (ragTest && pressed(ImGuiKey_Escape)) { stopRagdollTest(); return; }
    // Space acts when it is let go, unless it moved the view meanwhile (Space + drag).
    if (pressed(ImGuiKey_Space)) spaceTap = true;
    const bool tapped = spaceTap && !ImGui::IsKeyDown(ImGuiKey_Space);
    if (tapped) spaceTap = false;
    const bool escape = pressed(ImGuiKey_Escape);
    if (escape || tapped) {
        if (meshMode == MeshMode::New) meshFinishNew(false);                                     // New: cancel
        else if (meshMode != MeshMode::Off) { meshMode = MeshMode::Off; meshSelection.clear(); } // leave Edit Mesh
        else if (bindMode) finishBind();                                                         // Bind: finish and apply
        else if (doc.tool == Tool::Weights && !meshSelection.empty()) meshSelection.clear();     // Weights: deselect vertices first
        else if (doc.tool == Tool::Create && !createPicks.empty()) createPicks.clear();          // Create: let the picked images go first
        else { doc.clearSelection(); meshSelection.clear(); pickParent = false; pickConstraint = 0; }
        if (escape) return; // (a key pressed as Space is let go still counts)
    }
    if (pressed(ImGuiKey_C)) doc.tool = Tool::Rotate;
    if (pressed(ImGuiKey_V)) doc.tool = Tool::Translate;
    if (pressed(ImGuiKey_X)) doc.tool = Tool::Scale;
    if (pressed(ImGuiKey_Z)) doc.tool = Tool::Shear;
    if (pressed(ImGuiKey_B)) doc.tool = Tool::Pose;
    if (pressed(ImGuiKey_N) && doc.mode == Mode::Setup) doc.tool = Tool::Create;
    if (pressed(ImGuiKey_G)) { doc.tool = Tool::Weights; showWeights = true; ImGui::SetWindowFocus(trWindow("Weights")); }
    if (pressed(ImGuiKey_P) && doc.mode == Mode::Setup && !doc.selection.empty()) { pickParent = true; setStatus("Set Parent: click the new parent bone"); }
    if (pressed(ImGuiKey_H)) {
        doc.checkpoint("Visibility");
        for (auto& s : doc.selection) {
            if (s.type == SelType::Bone) doc.data.bones[s.index].visible = !doc.data.bones[s.index].visible;
            if (s.type == SelType::Slot) doc.data.slots[s.index].visible = !doc.data.slots[s.index].visible;
        }
    }
    if (pressed(ImGuiKey_I)) ghosting = !ghosting;
    if (pressed(ImGuiKey_PageDown)) { swapImage(1); return; }
    if (pressed(ImGuiKey_PageUp)) { swapImage(-1); return; }
    if (pressed(ImGuiKey_Period) || pressed(ImGuiKey_Comma)) {
        int n = (int)doc.data.skins.size();
        if (n) doc.skin = (doc.skin + (pressed(ImGuiKey_Period) ? 1 : n - 1)) % n;
    }
    // Draw order (+ / -) for selected slots.
    if (doc.mode == Mode::Setup && (pressed(ImGuiKey_Equal, true) || pressed(ImGuiKey_Minus, true) || pressed(ImGuiKey_KeypadAdd, true) || pressed(ImGuiKey_KeypadSubtract, true))) {
        int dir = (pressed(ImGuiKey_Equal, true) || pressed(ImGuiKey_KeypadAdd, true)) ? 1 : -1;
        std::vector<int> slots = doc.selectedSlots();
        if (!slots.empty()) {
            doc.checkpoint("Draw order");
            std::sort(slots.begin(), slots.end());
            if (dir > 0) std::reverse(slots.begin(), slots.end());
            std::vector<std::string> names;
            for (int s : slots) names.push_back(doc.data.slots[s].name);
            for (auto& n : names) { int s = doc.data.findSlot(n); doc.data.moveSlot(s, s + dir); }
            doc.selection.clear();
            for (auto& n : names) doc.selection.push_back({SelType::Slot, doc.data.findSlot(n), ""});
        }
    }
    // Arrow-key nudge (Shift = 1px, otherwise 10px), as in Spine.
    float step = shift ? 1.0f : 10.0f;
    Vec2 nudge;
    if (pressed(ImGuiKey_UpArrow, true)) nudge.y += step;
    if (pressed(ImGuiKey_DownArrow, true)) nudge.y -= step;
    if (pressed(ImGuiKey_LeftArrow, true)) nudge.x -= step;
    if (pressed(ImGuiKey_RightArrow, true)) nudge.x += step;
    if ((nudge.x != 0 || nudge.y != 0) && !doc.selectedBones().empty()) {
        doc.checkpoint("Nudge");
        nudge = nudge * (1 / zoom);
        for (int b : doc.selectedBones()) {
            const Bone& bone = doc.sk.bones[b];
            Vec2 target = bone.worldToParent(doc.sk, Vec2(bone.worldX, bone.worldY) + nudge);
            Document::LocalPose p = doc.bonePose(b);
            p.x = target.x; p.y = target.y;
            doc.setBonePose(b, p, (int)Channel::Translate);
        }
    }
    // Animate mode transport.
    if (doc.mode == Mode::Animate) {
        float fps = doc.data.fps, dur = doc.playDuration();
        auto keyTimes = [&] {
            std::vector<float> t;
            if (Animation* an = doc.currentAnimation())
                for (auto& tl : an->timelines) for (auto& k : tl.keys) t.push_back(k.time);
            std::sort(t.begin(), t.end());
            return t;
        };
        if (pressed(ImGuiKey_D)) { doc.playBackward = false; doc.playing = !doc.playing; }
        if (pressed(ImGuiKey_A)) { doc.playBackward = true; doc.playing = !doc.playing; }
        if (pressed(ImGuiKey_R, true)) doc.setTime(std::round(doc.time * fps + (shift ? 10 : 1)) / fps);
        if (pressed(ImGuiKey_F, true)) doc.setTime(std::max(0.0f, std::round(doc.time * fps - (shift ? 10 : 1)) / fps));
        if (pressed(ImGuiKey_Q)) { auto t = keyTimes(); doc.setTime(t.empty() ? 0 : t.front()); }
        if (pressed(ImGuiKey_E)) { auto t = keyTimes(); doc.setTime(t.empty() ? dur : t.back()); }
        if (pressed(ImGuiKey_W, true)) { for (float t : keyTimes()) if (t > doc.time + 1e-4f) { doc.setTime(t); break; } }
        if (pressed(ImGuiKey_S, true)) { auto t = keyTimes(); for (auto it = t.rbegin(); it != t.rend(); ++it) if (*it < doc.time - 1e-4f) { doc.setTime(*it); break; } }
        if (pressed(ImGuiKey_LeftBracket)) doc.loopStart = doc.time;
        if (pressed(ImGuiKey_RightBracket)) doc.loopEnd = doc.time;
        if (pressed(ImGuiKey_K)) doc.keyPending(); // key edited (pending) values
        if (pressed(ImGuiKey_L)) { // key active tool channel for selected bones
            int ch = doc.tool == Tool::Translate ? (int)Channel::Translate : doc.tool == Tool::Scale ? (int)Channel::Scale
                   : doc.tool == Tool::Shear ? (int)Channel::Shear : (int)Channel::Rotate;
            doc.checkpoint("Key");
            for (int b : doc.selectedBones()) doc.keyBone(b, ch);
        }
        int n = (int)doc.data.animations.size();
        if (n && pressed(ImGuiKey_Y)) { doc.animation = (doc.animation + 1) % n; doc.setTime(0); }
        if (n && pressed(ImGuiKey_T)) { doc.animation = (doc.animation + n - 1) % n; doc.setTime(0); }
    }
}

} // namespace osteon
