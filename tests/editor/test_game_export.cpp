// File > Export to Game Engine (GameExport.h): the showcase sample into fake Unity and Godot projects.
#include "../Test.h"
#include "Document.h"
#include "GameExport.h"
#include "Util.h"
#include <algorithm>
#include <filesystem>
#include <string>

using namespace osteon;
namespace fs = std::filesystem;

namespace {

std::string scratchDir(const char* name) {
    const std::string dir = test::tempPath(name);
    std::error_code ec;
    fs::remove_all(fs::path(widen(dir)), ec);
    makeDirs(dir);
    return dir;
}

std::string readAll(const std::string& path) {
    std::string s;
    readTextFile(path, s);
    return s;
}

bool openShowcase(Document& doc) {
    doc.keepRecent = false;
    std::string err;
    return doc.openFile(test::repoPath("samples/showcase/showcase.ost"), err);
}

RuntimeFileProvider repoRuntime() {
    return [](GameEngine e) { return runtimeFilesFromRepo(e, test::repoPath("")); };
}

bool contains(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }

} // namespace

TEST(game_export_runtime_table_matches_repo) {
    // Every file tools/make_runtime_rc.py listed is in the checkout (the generated table is not stale).
    for (GameEngine e : {GameEngine::Unity, GameEngine::Godot}) {
        const int listed = runtimeFileCount(e);
        CHECK(listed > 5);
        CHECK((int)runtimeFilesFromRepo(e, test::repoPath("")).size() == listed);
    }
    bool hasMeta = false, hasAutoSetup = false;
    for (const RuntimeFile& f : runtimeFilesFromRepo(GameEngine::Unity, test::repoPath(""))) {
        hasMeta |= f.path == "Runtime/Unity/OsteonSkeletonAnimation.cs.meta";
        hasAutoSetup |= f.path == "Editor/OsteonAutoSetup.cs";
    }
    CHECK(hasMeta);
    CHECK(hasAutoSetup);
}

TEST(game_export_refuses_non_projects) {
    const std::string dir = scratchDir("osteon_game_export_plain");
    writeTextFile(joinPath(dir, "readme.txt"), "not a game");
    Document doc;
    CHECK(openShowcase(doc));
    GameExportOptions o;
    o.projectDir = dir;
    o.name = "hero";
    GameExportResult r;
    std::string err;
    for (GameEngine e : {GameEngine::Unity, GameEngine::Godot}) {
        o.engine = e;
        err.clear();
        CHECK(!exportToGameEngine(doc, o, repoRuntime(), r, err));
        CHECK(err.find(e == GameEngine::Unity ? "not a Unity project" : "not a Godot project") != std::string::npos);
    }
    CHECK(!checkGameProject(GameEngine::Unity, dir).empty());
    CHECK(!fileExists(joinPath(dir, "Assets")));
    CHECK(!dirExists(joinPath(dir, "osteon2d")));
    // A target folder outside Assets (Unity) or outside the project is refused.
    makeDirs(joinPath(dir, "Assets"));
    makeDirs(joinPath(dir, "ProjectSettings"));
    o.engine = GameEngine::Unity;
    o.subfolder = "Characters/hero";
    CHECK(!exportToGameEngine(doc, o, repoRuntime(), r, err));
    o.subfolder = "Assets/../../hero";
    CHECK(!exportToGameEngine(doc, o, repoRuntime(), r, err));
    CHECK(!dirExists(joinPath(dir, "Characters")));
}

TEST(game_export_unity) {
    const std::string dir = scratchDir("osteon_game_export_unity");
    makeDirs(joinPath(dir, "Assets/Scenes"));
    makeDirs(joinPath(dir, "ProjectSettings"));
    makeDirs(joinPath(dir, "Packages"));
    writeTextFile(joinPath(dir, "Packages/manifest.json"), "{\"dependencies\":{\"com.unity.ugui\":\"1.0.0\"}}");
    writeTextFile(joinPath(dir, "Assets/Scenes/user.txt"), "keep me");
    Document doc;
    CHECK(openShowcase(doc));
    GameExportOptions o;
    o.engine = GameEngine::Unity;
    o.projectDir = dir;
    o.name = "hero";
    GameExportResult r;
    std::string err;
    CHECK(exportToGameEngine(doc, o, repoRuntime(), r, err));
    CHECK(err.empty());
    const std::string target = joinPath(dir, "Assets/Osteon2D/hero");
    CHECK(normalizePath(r.targetDir) == normalizePath(target));
    CHECK(fileExists(joinPath(target, "hero.json")));
    CHECK(fileExists(joinPath(target, "hero.atlas")));
    CHECK(fileExists(joinPath(target, "hero.png")));
    CHECK(fileExists(joinPath(target, "hero.osteonexport")));
    CHECK(contains(r.written, "Assets/Osteon2D/hero/hero.json"));
    const std::string json = readAll(joinPath(target, "hero.json"));
    CHECK(json.find("\"spine\":\"4.2.00\"") != std::string::npos);
    CHECK(json.find("\n  ") == std::string::npos); // compact
    CHECK(json.find("C:/") == std::string::npos && json.find("\"images\":\"/") == std::string::npos); // no folder of this computer
    const std::string atlas = readAll(joinPath(target, "hero.atlas"));
    CHECK(atlas.find("hero.png") != std::string::npos);
    CHECK(atlas.find("head") != std::string::npos);
    const std::string marker = readAll(joinPath(target, "hero.osteonexport"));
    CHECK(marker.find("skeleton=hero.json") != std::string::npos);
    CHECK(marker.find("animation=" + doc.data.animations[0].name) != std::string::npos);
    // The package went into Packages/ as an embedded package, with its .meta files.
    CHECK(r.runtimeInstalled);
    CHECK(r.runtimeFiles == runtimeFileCount(GameEngine::Unity));
    CHECK(fileExists(joinPath(dir, "Packages/com.osteon2d.runtime/package.json")));
    CHECK(fileExists(joinPath(dir, "Packages/com.osteon2d.runtime/Runtime/Unity/OsteonSkeletonAnimation.cs.meta")));
    CHECK(fileExists(joinPath(dir, "Packages/com.osteon2d.runtime/Editor/OsteonAutoSetup.cs")));
    CHECK(readAll(joinPath(dir, "Packages/manifest.json")).find("osteon") == std::string::npos); // the manifest is not touched
    CHECK(readAll(joinPath(dir, "Assets/Scenes/user.txt")) == "keep me");
    CHECK(r.summary.find("hero.prefab") != std::string::npos);

    // Again: nothing changes, nothing is installed twice.
    GameExportResult r2;
    CHECK(exportToGameEngine(doc, o, repoRuntime(), r2, err));
    CHECK(r2.written.empty());
    CHECK(r2.unchanged.size() == r.written.size());
    CHECK(!r2.runtimeInstalled && !r2.runtimeUpdated && r2.runtimeFiles == 0);

    // A user file next to the character survives a changed re-export.
    writeTextFile(joinPath(target, "notes.txt"), "mine");
    o.scale = 0.5f;
    GameExportResult r3;
    CHECK(exportToGameEngine(doc, o, repoRuntime(), r3, err));
    CHECK(contains(r3.written, "Assets/Osteon2D/hero/hero.json"));
    CHECK(readAll(joinPath(target, "notes.txt")) == "mine");
}

TEST(game_export_unity_package_installed_elsewhere) {
    const std::string dir = scratchDir("osteon_game_export_unity_git");
    makeDirs(joinPath(dir, "Assets"));
    makeDirs(joinPath(dir, "ProjectSettings"));
    makeDirs(joinPath(dir, "Packages"));
    writeTextFile(joinPath(dir, "Packages/manifest.json"),
                  "{\"dependencies\":{\"com.osteon2d.runtime\":\"https://example.invalid/Osteon2D.git?path=runtimes/unity/com.osteon2d.runtime\"}}");
    Document doc;
    CHECK(openShowcase(doc));
    GameExportOptions o;
    o.projectDir = dir;
    GameExportResult r;
    std::string err;
    CHECK(exportToGameEngine(doc, o, repoRuntime(), r, err));
    CHECK(!r.runtimeInstalled && !r.runtimeMissing);
    CHECK(!dirExists(joinPath(dir, "Packages/com.osteon2d.runtime")));
    CHECK(fileExists(joinPath(dir, "Assets/Osteon2D/skeleton/skeleton.json")));
    // Installing off and no package: reported, nothing copied.
    const std::string dir2 = scratchDir("osteon_game_export_unity_off");
    makeDirs(joinPath(dir2, "Assets"));
    makeDirs(joinPath(dir2, "ProjectSettings"));
    o.projectDir = dir2;
    o.installRuntime = false;
    CHECK(exportToGameEngine(doc, o, repoRuntime(), r, err));
    CHECK(r.runtimeMissing && !r.runtimeInstalled);
    CHECK(!dirExists(joinPath(dir2, "Packages/com.osteon2d.runtime")));
}

TEST(game_export_godot) {
    const std::string dir = scratchDir("osteon_game_export_godot");
    const std::string projectText = "; Engine configuration file.\r\nconfig_version=5\r\n\r\n[application]\r\n\r\nconfig/name=\"Game\"\r\n\r\n"
                                    "[editor_plugins]\r\n\r\nenabled=PackedStringArray(\"res://addons/other/plugin.cfg\")\r\n\r\n[rendering]\r\n\r\nx=1\r\n";
    writeTextFile(joinPath(dir, "project.godot"), projectText);
    makeDirs(joinPath(dir, "addons/other"));
    writeTextFile(joinPath(dir, "addons/other/plugin.cfg"), "[plugin]\nname=\"Other\"\n");
    Document doc;
    CHECK(openShowcase(doc));
    GameExportOptions o;
    o.engine = GameEngine::Godot;
    o.projectDir = dir;
    o.name = "hero";
    GameExportResult r;
    std::string err;
    CHECK(exportToGameEngine(doc, o, repoRuntime(), r, err));
    CHECK(err.empty());
    const std::string target = joinPath(dir, "osteon2d/hero");
    CHECK(fileExists(joinPath(target, "hero.json")));
    CHECK(fileExists(joinPath(target, "hero.atlas")));
    CHECK(fileExists(joinPath(target, "hero.png")));
    CHECK(!fileExists(joinPath(target, "hero.osteonexport")));
    // The addon, enabled next to the other plugin, with the rest of project.godot as it was.
    CHECK(r.runtimeInstalled && r.pluginEnabled);
    CHECK(fileExists(joinPath(dir, "addons/osteon2d/plugin.cfg")));
    CHECK(fileExists(joinPath(dir, "addons/osteon2d/osteon_sprite.gd")));
    const std::string merged = readAll(joinPath(dir, "project.godot"));
    CHECK(merged.find("enabled=PackedStringArray(\"res://addons/other/plugin.cfg\", \"res://addons/osteon2d/plugin.cfg\")\r\n") != std::string::npos);
    CHECK(merged.find("config/name=\"Game\"\r\n") != std::string::npos);
    CHECK(merged.find("[rendering]\r\n\r\nx=1\r\n") != std::string::npos);
    CHECK(readAll(joinPath(dir, "addons/other/plugin.cfg")) == "[plugin]\nname=\"Other\"\n");
    // The ready scene points at the files and plays the first animation.
    CHECK(r.sceneWritten);
    const std::string scene = readAll(joinPath(target, "hero.tscn"));
    CHECK(scene.find("path=\"res://addons/osteon2d/osteon_sprite.gd\"") != std::string::npos);
    CHECK(scene.find("skeleton_path = \"res://osteon2d/hero/hero.json\"") != std::string::npos);
    CHECK(scene.find("atlas_path = \"res://osteon2d/hero/hero.atlas\"") != std::string::npos);
    CHECK(scene.find("animation = \"" + doc.data.animations[0].name + "\"") != std::string::npos);

    // Again: idempotent (project.godot not rewritten, addon not copied again, the scene kept).
    writeTextFile(joinPath(target, "hero.tscn"), scene + "[node name=\"Mine\" type=\"Node2D\" parent=\".\"]\n");
    GameExportResult r2;
    CHECK(exportToGameEngine(doc, o, repoRuntime(), r2, err));
    CHECK(r2.written.empty());
    CHECK(!r2.runtimeInstalled && !r2.pluginEnabled && !r2.sceneWritten && r2.runtimeFiles == 0);
    CHECK(readAll(joinPath(dir, "project.godot")) == merged);
    CHECK(readAll(joinPath(target, "hero.tscn")).find("Mine") != std::string::npos);
    // A res:// target folder works too.
    o.subfolder = "res://characters/hero/";
    GameExportResult r3;
    CHECK(exportToGameEngine(doc, o, repoRuntime(), r3, err));
    CHECK(fileExists(joinPath(dir, "characters/hero/hero.tscn")));
    CHECK(readAll(joinPath(dir, "characters/hero/hero.tscn")).find("res://characters/hero/hero.atlas") != std::string::npos);
}

TEST(game_export_godot_plugin_merge) {
    bool changed = false, ok = false;
    const std::string plugin = "res://addons/osteon2d/plugin.cfg";
    // No section: added at the end.
    std::string t = mergeGodotEditorPlugin("config_version=5\n\n[application]\n\nconfig/name=\"G\"\n", plugin, changed, ok);
    CHECK(ok && changed);
    CHECK(t.find("[application]\n\nconfig/name=\"G\"\n\n[editor_plugins]\n\nenabled=PackedStringArray(\"res://addons/osteon2d/plugin.cfg\")\n") != std::string::npos);
    // Already there: untouched.
    std::string again = mergeGodotEditorPlugin(t, plugin, changed, ok);
    CHECK(ok && !changed && again == t);
    // Section without an enabled line, and an empty list.
    t = mergeGodotEditorPlugin("[editor_plugins]\n\n[input]\n", plugin, changed, ok);
    CHECK(ok && changed && t.find("[editor_plugins]\n\nenabled=PackedStringArray(\"res://addons/osteon2d/plugin.cfg\")\n[input]") != std::string::npos);
    t = mergeGodotEditorPlugin("[editor_plugins]\nenabled=PackedStringArray()\n", plugin, changed, ok);
    CHECK(ok && changed && t == "[editor_plugins]\nenabled=PackedStringArray(\"res://addons/osteon2d/plugin.cfg\")\n");
    // Two existing plugins kept in order.
    t = mergeGodotEditorPlugin("[editor_plugins]\nenabled=PackedStringArray(\"res://a/plugin.cfg\", \"res://b/plugin.cfg\")\n", plugin, changed, ok);
    CHECK(t == "[editor_plugins]\nenabled=PackedStringArray(\"res://a/plugin.cfg\", \"res://b/plugin.cfg\", \"res://addons/osteon2d/plugin.cfg\")\n");
    // Something unexpected: left alone.
    const std::string odd = "[editor_plugins]\nenabled=SomethingElse\n";
    t = mergeGodotEditorPlugin(odd, plugin, changed, ok);
    CHECK(!ok && !changed && t == odd);
}

TEST(game_export_settings_saved_with_project) {
    Document doc;
    CHECK(openShowcase(doc));
    doc.gameExport = "{\"engine\":\"godot\",\"projectDir\":\"D:/Games/MyGame\",\"name\":\"hero\"}";
    const std::string path = test::tempPath("osteon_game_export_state.ost");
    std::string err;
    CHECK(doc.saveProject(path, err));
    Document again;
    again.keepRecent = false;
    CHECK(again.openFile(path, err));
    CHECK(again.gameExport.find("D:/Games/MyGame") != std::string::npos);
    again.newProject();
    CHECK(again.gameExport.empty());
    CHECK(gameExportName("C:/x/My Hero.ost") == "My_Hero");
    CHECK(gameExportName("") == "skeleton");
    CHECK(defaultGameSubfolder(GameEngine::Unity, "hero") == "Assets/Osteon2D/hero");
    CHECK(defaultGameSubfolder(GameEngine::Godot, "hero") == "osteon2d/hero");
}

TEST(game_export_state_machine_and_missing_features) {
    Document doc;
    CHECK(openShowcase(doc));
    SmState a;
    a.name = "Go";
    a.animation = doc.data.animations[0].name;
    doc.stateMachine.states.push_back(a);
    RagdollBodyData part;
    part.bone = doc.data.bones[0].name;
    doc.ragdoll.bodies = {part};
    PathConstraintData path;
    path.name = "rope";
    doc.data.paths.push_back(path);
    // Unity: the file and the marker's line.
    const std::string unity = scratchDir("osteon_game_export_states_unity");
    for (const char* p : {"Assets", "ProjectSettings", "Packages"}) makeDirs(joinPath(unity, p));
    GameExportOptions o;
    o.projectDir = unity;
    o.name = "hero";
    GameExportResult r;
    std::string err;
    CHECK(exportToGameEngine(doc, o, repoRuntime(), r, err));
    StateMachine m;
    CHECK(readStateMachine(readAll(joinPath(unity, "Assets/Osteon2D/hero/hero.states.json")), m, err));
    CHECK(m.states.size() == 1 && m.states[0].name == "Go");
    CHECK(readAll(joinPath(unity, "Assets/Osteon2D/hero/hero.osteonexport")).find("\nstates=hero.states.json\n") != std::string::npos);
    RagdollData rag;
    CHECK(readRagdoll(readAll(joinPath(unity, "Assets/Osteon2D/hero/hero.ragdoll.json")), rag, err));
    CHECK(rag == doc.ragdoll);
    CHECK(readAll(joinPath(unity, "Assets/Osteon2D/hero/hero.osteonexport")).find("\nragdoll=hero.ragdoll.json\n") != std::string::npos);
    CHECK(r.warnings.size() == 1 && r.warnings[0].find("rope") != std::string::npos);
    // Godot: the ready scene uses it.
    const std::string godot = scratchDir("osteon_game_export_states_godot");
    writeTextFile(joinPath(godot, "project.godot"), "config_version=5\n");
    o.engine = GameEngine::Godot;
    o.projectDir = godot;
    doc.data.paths.clear();
    CHECK(exportToGameEngine(doc, o, repoRuntime(), r, err));
    CHECK(r.warnings.empty());
    const std::string scene = joinPath(godot, "osteon2d/hero/hero.tscn");
    CHECK(readAll(scene).find("states_path = \"res://osteon2d/hero/hero.states.json\"") != std::string::npos);
    CHECK(readAll(scene).find("ragdoll_path = \"res://osteon2d/hero/hero.ragdoll.json\"") != std::string::npos);
    // A kept scene that does not know the state machine: said, not changed.
    writeTextFile(scene, "mine");
    CHECK(exportToGameEngine(doc, o, repoRuntime(), r, err));
    CHECK(readAll(scene) == "mine");
    CHECK(r.warnings.size() == 2 && (r.warnings[0] + r.warnings[1]).find("States Path") != std::string::npos && (r.warnings[0] + r.warnings[1]).find("Ragdoll Path") != std::string::npos);
}
