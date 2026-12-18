// File > Export to Game Engine: one click writes a character into a Unity or Godot project, ready to drop in a scene.
// The skeleton JSON, a packed atlas with its page PNGs and, for Godot, a ready scene go into a subfolder of the game
// project; the Osteon2D runtime (Unity package or Godot addon) is copied in when the project does not have it.
// Only Osteon's own files are written; nothing is ever deleted.
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace osteon {

struct Document;

enum class GameEngine { Unity = 0, Godot = 1 };

struct GameExportOptions {
    GameEngine engine = GameEngine::Unity;
    std::string projectDir;       // the game project's root folder
    std::string subfolder;        // relative to projectDir ("res://" allowed for Godot); empty = defaultGameSubfolder
    std::string name;             // base name of the written files; empty = "skeleton"
    std::string animation;        // played first in the ready scene / prefab; empty = the first animation
    float scale = 1;              // skeleton scale (like File > Export > JSON)
    bool installRuntime = true;   // copy the Unity package / Godot addon when the project has none
};

struct GameExportResult {
    std::string targetDir;                 // absolute folder the character went into
    std::vector<std::string> written;      // files written, relative to the project
    std::vector<std::string> unchanged;    // files that already had the same contents (not rewritten)
    int runtimeFiles = 0;                  // runtime files copied (installed or updated)
    bool runtimeInstalled = false;         // the runtime was missing and was copied in
    bool runtimeUpdated = false;           // an older copy installed by Osteon was brought up to date
    bool runtimeMissing = false;           // no runtime in the project and installing was off
    bool pluginEnabled = false;            // Godot: the addon was added to project.godot's enabled plugins
    bool sceneWritten = false;             // Godot: <name>.tscn was created (an existing one is kept)
    std::vector<std::string> warnings;
    std::string summary;                   // one line for the status bar
};

/** A runtime file: its path inside the runtime folder (the Unity package root or addons/osteon2d) and its bytes. */
struct RuntimeFile {
    std::string path;
    std::string bytes;
};
using RuntimeFileProvider = std::function<std::vector<RuntimeFile>(GameEngine)>;

/** The runtime files embedded in Osteon.exe (tools/make_runtime_rc.py). Empty when the resources are missing. */
std::vector<RuntimeFile> embeddedRuntimeFiles(GameEngine engine);
/** The same files read from a source checkout (tests). Files that cannot be read are left out. */
std::vector<RuntimeFile> runtimeFilesFromRepo(GameEngine engine, const std::string& repoRoot);
/** How many files the embedded table lists for an engine (tests compare it with what was read). */
int runtimeFileCount(GameEngine engine);

const char* gameEngineName(GameEngine engine);
/** Empty when `dir` is a project of that engine, otherwise a message saying what is wrong. */
std::string checkGameProject(GameEngine engine, const std::string& dir);
/** Unity: Assets/Osteon2D/<name>; Godot: osteon2d/<name> (res://osteon2d/<name>). */
std::string defaultGameSubfolder(GameEngine engine, const std::string& name);
/** A file name for the character from the project path ("skeleton" for an unsaved project); unusual characters become '_'. */
std::string gameExportName(const std::string& projectPath);
/** `s` with every character other than ASCII letters, digits, '_' and '-' replaced by '_' (file and node names). */
std::string gameFileName(const std::string& s);
/**
 * Adds `pluginCfg` (e.g. "res://addons/osteon2d/plugin.cfg") to project.godot's [editor_plugins] enabled list, keeping
 * every other entry and line as it was. `changed` is false when it was already enabled; `ok` is false when the existing
 * entry could not be understood (the text is then returned unchanged).
 */
std::string mergeGodotEditorPlugin(const std::string& projectGodot, const std::string& pluginCfg, bool& changed, bool& ok);

/** The export. False with `error` when nothing could be written (not a game project, no images, a write failed). */
bool exportToGameEngine(const Document& doc, const GameExportOptions& options, const RuntimeFileProvider& runtimeFiles,
                        GameExportResult& result, std::string& error);

} // namespace osteon
