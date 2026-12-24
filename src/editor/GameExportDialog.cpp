// File > Export to Game Engine: pick the Unity or Godot project once, then one click writes the character into it.
#include "App.h"
#include "Icons.h"
#include "GameExport.h"
#include "RigChecks.h"
#include "json.hpp"
#include <algorithm>
#include <cstring>

namespace osteon {

namespace {

struct GameExportForm {
    int engine = 0;                 // GameEngine
    std::string projectDir, subfolder, name, animation;
    float scale = 1;
    bool install = true;
    std::string loadedFor = "\x01"; // the project the form was filled for
    std::string status, lastTarget;
    bool statusError = false;
};

std::string globalSettingsPath() { return joinPath(appDataDir(), "game_export.json"); }

std::string formJson(const GameExportForm& f, bool withName) {
    nlohmann::json j;
    j["engine"] = f.engine == (int)GameEngine::Godot ? "godot" : "unity";
    j["projectDir"] = f.projectDir;
    j["scale"] = f.scale;
    j["install"] = f.install;
    if (withName) {
        if (!f.subfolder.empty()) j["subfolder"] = f.subfolder;
        j["name"] = f.name;
        if (!f.animation.empty()) j["animation"] = f.animation;
    }
    return j.dump();
}

void readForm(const std::string& text, GameExportForm& f, bool withName) {
    auto j = nlohmann::json::parse(text, nullptr, false);
    if (!j.is_object()) return;
    auto str = [&](const char* k) { return j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : std::string(); };
    if (str("engine") == "godot") f.engine = (int)GameEngine::Godot;
    else if (str("engine") == "unity") f.engine = (int)GameEngine::Unity;
    if (!str("projectDir").empty()) f.projectDir = str("projectDir");
    if (j.contains("scale") && j["scale"].is_number()) f.scale = std::clamp(j["scale"].get<float>(), 0.01f, 100.0f);
    if (j.contains("install") && j["install"].is_boolean()) f.install = j["install"];
    if (withName) {
        f.subfolder = str("subfolder");
        if (!str("name").empty()) f.name = str("name");
        f.animation = str("animation");
    }
}

bool textField(const char* label, std::string& s) {
    char buf[1024];
    strncpy_s(buf, s.c_str(), _TRUNCATE);
    const bool r = ImGui::InputText(label, buf, sizeof buf);
    if (r) s = buf;
    return r;
}

} // namespace

void Editor::gameExportDialog() {
    static GameExportForm f;
    const float u = uiScale;
    // Fill the form when the dialog opens for another project: this project's last export, else the last one anywhere.
    if (f.loadedFor != doc.projectPath) {
        f = GameExportForm();
        f.loadedFor = doc.projectPath;
        f.name = gameExportName(doc.projectPath);
        std::string global;
        if (readTextFile(globalSettingsPath(), global)) readForm(global, f, false);
        if (!doc.gameExport.empty()) readForm(doc.gameExport, f, true);
    }
    ImGui::SetNextWindowSize(ImVec2(620 * u, 0), ImGuiCond_Always);
    if (!beginDialog(trWindow("Export to Game Engine"), &showGameExport, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    ImGui::TextWrapped("%s", tr("Writes the character into your Unity or Godot project, ready to put in a scene: the skeleton, a packed atlas and, when the project does not have it yet, the Osteon2D runtime."));
    ImGui::Spacing();

    const GameEngine engine = (GameEngine)f.engine;
    const float column = ImGui::GetCursorPosX() + 136 * u; // where every field starts
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Engine"));
    ImGui::SameLine(column);
    ImGui::RadioButton("Unity", &f.engine, (int)GameEngine::Unity);
    ImGui::SameLine();
    ImGui::RadioButton("Godot", &f.engine, (int)GameEngine::Godot);

    const float fieldWidth = ImGui::GetContentRegionMax().x - column - ImGui::GetStyle().ItemSpacing.x - 32 * u;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Game project"));
    ImGui::SameLine(column);
    ImGui::SetNextItemWidth(fieldWidth);
    textField("##gameproject", f.projectDir);
    ImGui::SameLine();
    if (ImGui::Button("...##gamebrowse", ImVec2(32 * u, 0))) {
        std::string dir = pickFolderDialog(hwnd, L"Game project folder");
        if (!dir.empty()) {
            f.projectDir = dir;
            // Pick the engine the folder belongs to.
            if (checkGameProject(GameEngine::Godot, dir).empty()) f.engine = (int)GameEngine::Godot;
            else if (checkGameProject(GameEngine::Unity, dir).empty()) f.engine = (int)GameEngine::Unity;
        }
    }
    const std::string problem = checkGameProject((GameEngine)f.engine, f.projectDir);
    if (!problem.empty() && !f.projectDir.empty()) {
        ImGui::SetCursorPosX(column);
        ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x);
        ImGui::TextColored(uiNote(ImVec4(1.0f, 0.55f, 0.45f, 1)), "%s", problem.c_str());
        ImGui::PopTextWrapPos();
    }

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Name"));
    ImGui::SameLine(column);
    ImGui::SetNextItemWidth(200 * u);
    textField("##gamename", f.name);

    const std::string defaultSub = defaultGameSubfolder((GameEngine)f.engine, gameFileName(f.name).empty() ? std::string("skeleton") : gameFileName(f.name));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Target folder"));
    ImGui::SameLine(column);
    ImGui::SetNextItemWidth(fieldWidth);
    {
        char buf[1024];
        strncpy_s(buf, f.subfolder.c_str(), _TRUNCATE);
        const std::string hint = (f.engine == (int)GameEngine::Godot ? "res://" : "") + defaultSub;
        if (ImGui::InputTextWithHint("##gamesub", hint.c_str(), buf, sizeof buf)) f.subfolder = buf;
    }

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Start animation"));
    ImGui::SameLine(column);
    ImGui::SetNextItemWidth(200 * u);
    {
        const auto& anims = doc.data.animations;
        const bool known = std::any_of(anims.begin(), anims.end(), [&](const Animation& a) { return a.name == f.animation; });
        const std::string preview = known ? f.animation : (anims.empty() ? std::string("-") : anims[0].name);
        if (ImGui::BeginCombo("##gameanim", preview.c_str())) {
            for (const Animation& a : anims)
                if (ImGui::Selectable(a.name.c_str(), a.name == preview)) f.animation = a.name;
            ImGui::EndCombo();
        }
    }

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Scale"));
    ImGui::SameLine(column);
    ImGui::SetNextItemWidth(120 * u);
    ImGui::DragFloat("##gamescale", &f.scale, 0.01f, 0.01f, 100, "%.2f");
    f.scale = std::clamp(f.scale, 0.01f, 100.0f);

    ImGui::SetCursorPosX(column);
    ImGui::Checkbox(tr("Install the runtime if missing"), &f.install);
    ImGui::SetCursorPosX(column);
    ImGui::TextDisabled("%s", engine == GameEngine::Unity ? tr("Unity: copied into Packages/com.osteon2d.runtime.")
                                                           : tr("Godot: copied into res://addons/osteon2d and enabled."));
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    const std::vector<std::string> missing = missingInGameRuntimes(doc.data);
    if (!missing.empty()) {
        ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x);
        for (const std::string& m : missing) ImGui::TextColored(uiNote(ImVec4(1.0f, 0.8f, 0.35f, 1)), "%s", m.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
    }

    ImGui::BeginDisabled(!problem.empty());
    if (ImGui::Button(tr("Export"), ImVec2(140 * u, 0))) {
        GameExportOptions o;
        o.engine = (GameEngine)f.engine;
        o.projectDir = f.projectDir;
        o.subfolder = f.subfolder;
        o.name = f.name;
        o.animation = f.animation;
        o.scale = f.scale;
        o.installRuntime = f.install;
        runExport([this, o](ExportJob& job) {
        GameExportResult r;
        std::string err;
        job.now = gameEngineName(o.engine);
        job.range(0, 0.8f);
        if (exportToGameEngine(doc, o, embeddedRuntimeFiles, r, err)) {
            job.result.files = (int)(r.written.size() + r.unchanged.size()) + r.runtimeFiles; // the unchanged ones are in place too
            job.result.folder = r.targetDir;
            job.result.note = r.summary;
            f.status = r.summary;
            f.statusError = false;
            f.lastTarget = r.targetDir;
            const std::string state = formJson(f, true);
            if (state != doc.gameExport) { doc.gameExport = state; doc.dirty = true; } // remembered with the project
            writeTextFile(globalSettingsPath(), formJson(f, false));
        } else {
            job.result.failed = 1;
            job.result.note = err;
            f.status = err;
            f.statusError = true;
        }
        setStatus(f.status, 8);
        });
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(f.lastTarget.empty() || !dirExists(f.lastTarget));
    if (ImGui::Button(tr("Open folder"), ImVec2(140 * u, 0))) openInExplorer(f.lastTarget);
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr("Close"), ImVec2(120 * u, 0))) showGameExport = false;
    if (!f.status.empty()) {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x);
        if (f.statusError) ImGui::TextColored(uiNote(ImVec4(1.0f, 0.55f, 0.45f, 1)), "%s", f.status.c_str());
        else ImGui::TextWrapped("%s", f.status.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::End();
}

} // namespace osteon
