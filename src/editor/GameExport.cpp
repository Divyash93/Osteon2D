#include "GameExport.h"
#include "Progress.h"
#include "Document.h"
#include "Geometry.h"
#include "Gfx.h"
#include "RigChecks.h"
#include "SkeletonJson.h"
#include "Util.h"
#include "json.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <set>

namespace osteon {

namespace {

struct RuntimeEntry {
    int id;
    int engine;
    const char* path;
};
const RuntimeEntry kRuntimeFiles[] = {
#include "runtime_files.inc"
};

const char* kUnityPackageName = "com.osteon2d.runtime";
const char* kUnityPackageDir = "Packages/com.osteon2d.runtime";
const char* kGodotAddonDir = "addons/osteon2d";

const char* repoFolder(GameEngine e) { return e == GameEngine::Unity ? "runtimes/unity/com.osteon2d.runtime" : "runtimes/godot/addons/osteon2d"; }

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

bool startsWithNoCase(const std::string& s, const std::string& prefix) {
    if (s.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); i++)
        if (std::tolower((unsigned char)s[i]) != std::tolower((unsigned char)prefix[i])) return false;
    return true;
}

/** Compares dotted version numbers ("0.10.1" > "0.9"); missing parts count as 0. */
int compareVersions(const std::string& a, const std::string& b) {
    auto parts = [](const std::string& v) {
        std::vector<long> out;
        long cur = 0;
        bool any = false;
        for (char c : v) {
            if (c >= '0' && c <= '9') { cur = cur * 10 + (c - '0'); any = true; }
            else if (c == '.') { out.push_back(cur); cur = 0; any = false; }
            else break; // "-preview" and the like end the number
        }
        if (any || !out.empty()) out.push_back(cur);
        return out;
    };
    std::vector<long> x = parts(a), y = parts(b);
    for (size_t i = 0; i < std::max(x.size(), y.size()); i++) {
        long p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
        if (p != q) return p < q ? -1 : 1;
    }
    return 0;
}

std::string unityPackageVersion(const std::string& packageJson) {
    try {
        auto j = nlohmann::json::parse(packageJson);
        if (j.is_object() && j.contains("version") && j["version"].is_string()) return j["version"];
    } catch (...) {}
    return {};
}

std::string unityPackageName(const std::string& packageJson) {
    try {
        auto j = nlohmann::json::parse(packageJson);
        if (j.is_object() && j.contains("name") && j["name"].is_string()) return j["name"];
    } catch (...) {}
    return {};
}

std::string godotPluginVersion(const std::string& cfg) {
    size_t pos = 0;
    while (pos < cfg.size()) {
        size_t end = cfg.find('\n', pos);
        if (end == std::string::npos) end = cfg.size();
        std::string line = trim(cfg.substr(pos, end - pos));
        if (line.rfind("version=", 0) == 0) {
            std::string v = trim(line.substr(8));
            if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
            return v;
        }
        pos = end + 1;
    }
    return {};
}

std::string bundledVersion(GameEngine engine, const std::vector<RuntimeFile>& files) {
    for (const RuntimeFile& f : files) {
        if (engine == GameEngine::Unity && f.path == "package.json") return unityPackageVersion(f.bytes);
        if (engine == GameEngine::Godot && f.path == "plugin.cfg") return godotPluginVersion(f.bytes);
    }
    return {};
}

std::string resourceBytes(int id) {
    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC r = FindResourceW(module, MAKEINTRESOURCEW(id), RT_RCDATA);
    HGLOBAL g = r ? LoadResource(module, r) : nullptr;
    const char* p = g ? (const char*)LockResource(g) : nullptr;
    return p ? std::string(p, SizeofResource(module, r)) : std::string();
}

/** Writes files into the game project, skipping files whose contents are already the same (no needless reimports). */
struct ProjectWriter {
    std::string projectDir;
    GameExportResult& result;
    enum class Outcome { Written, Unchanged, Failed };
    Outcome write(const std::string& rel, const std::string& bytes, std::string& error) {
        const std::string abs = joinPath(projectDir, rel);
        std::string old;
        if (fileExists(abs) && readTextFile(abs, old) && old == bytes) return Outcome::Unchanged;
        if (!makeDirs(parentDir(abs)) || !writeTextFile(abs, bytes)) {
            error = "Cannot write " + abs;
            return Outcome::Failed;
        }
        return Outcome::Written;
    }
    /** A file of the character: listed in result.written or result.unchanged. */
    bool writeListed(const std::string& rel, const std::string& bytes, std::string& error) {
        Outcome o = write(rel, bytes, error);
        if (o == Outcome::Failed) return false;
        (o == Outcome::Written ? result.written : result.unchanged).push_back(rel);
        return true;
    }
};

/**
 * Copies the runtime into `folder` (relative to the project). Missing files are always added; files that exist are
 * replaced only with `overwrite` (the bundled runtime is newer than the installed one). Returns false on a write error.
 */
bool copyRuntime(ProjectWriter& w, const std::string& folder, const std::vector<RuntimeFile>& files, bool overwrite, int& copied,
                 std::string& error) {
    copied = 0;
    for (const RuntimeFile& f : files) {
        const std::string rel = folder + "/" + f.path;
        if (!overwrite && fileExists(joinPath(w.projectDir, rel))) continue;
        ProjectWriter::Outcome o = w.write(rel, f.bytes, error);
        if (o == ProjectWriter::Outcome::Failed) return false;
        if (o == ProjectWriter::Outcome::Written) copied++;
    }
    return true;
}

/** The Unity runtime installed some other way: listed in Packages/manifest.json (git URL, tarball, registry), another
 *  folder in Packages/, or a copy somewhere under Assets/. */
bool unityRuntimeElsewhere(const std::string& projectDir) {
    std::string manifest;
    if (readTextFile(joinPath(projectDir, "Packages/manifest.json"), manifest) && manifest.find(std::string("\"") + kUnityPackageName + "\"") != std::string::npos)
        return true;
    namespace fs = std::filesystem;
    std::error_code ec;
    for (auto it = fs::directory_iterator(fs::path(widen(joinPath(projectDir, "Packages"))), ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::string pj;
        if (it->is_directory(ec) && readTextFile(narrow((it->path() / L"package.json").wstring()), pj) && unityPackageName(pj) == kUnityPackageName) return true;
    }
    int visited = 0;
    for (auto it = fs::recursive_directory_iterator(fs::path(widen(joinPath(projectDir, "Assets"))), fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator() && visited < 200000; it.increment(ec), visited++)
        if (it->path().filename() == L"OsteonSkeletonAnimation.cs") return true;
    return false;
}

/** The folder of an Osteon2D addon under addons/ other than addons/osteon2d (res path), or empty. */
std::string godotAddonElsewhere(const std::string& projectDir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (auto it = fs::directory_iterator(fs::path(widen(joinPath(projectDir, "addons"))), ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        if (it->is_directory(ec) && fs::exists(it->path() / L"osteon_sprite.gd", ec)) return "addons/" + narrow(it->path().filename().wstring());
    return {};
}

std::string gdString(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (c == '\n' || c == '\r') continue;
        out += c;
    }
    return out + "\"";
}

std::string oneLine(std::string s) {
    s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return c == '\n' || c == '\r'; }), s.end());
    return s;
}

}  // namespace

std::string gameFileName(const std::string& s) {
    std::string out;
    for (char c : s) {
        const unsigned char u = (unsigned char)c;
        out += (std::isalnum(u) && u < 128) || c == '_' || c == '-' ? c : '_';
    }
    return out;
}

namespace {

/** "res://a/b/" or "a\\b" -> "a/b". Empty with `error` when it leaves the project or is not usable. */
std::string normalizeSubfolder(GameEngine engine, std::string s, std::string& error) {
    s = trim(s);
    std::replace(s.begin(), s.end(), '\\', '/');
    if (startsWithNoCase(s, "res://")) s = s.substr(6);
    while (!s.empty() && s.front() == '/') s.erase(s.begin());
    while (!s.empty() && s.back() == '/') s.pop_back();
    if (s.empty()) { error = "Choose a target folder inside the project"; return {}; }
    if (s.find(':') != std::string::npos) { error = "The target folder must be inside the game project (a relative folder such as " + defaultGameSubfolder(engine, "hero") + ")"; return {}; }
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t end = s.find('/', pos);
        if (end == std::string::npos) end = s.size();
        const std::string part = s.substr(pos, end - pos);
        if (part.empty() || part == "." || part == "..") { error = "The target folder must be inside the game project"; return {}; }
        pos = end + 1;
    }
    if (engine == GameEngine::Unity && !(startsWithNoCase(s, "Assets/") || (s.size() == 6 && startsWithNoCase(s, "Assets")))) {
        error = "In a Unity project the target folder must be inside Assets (for example Assets/Osteon2D/hero)";
        return {};
    }
    if (engine == GameEngine::Godot && (startsWithNoCase(s, ".godot") || startsWithNoCase(s, kGodotAddonDir))) {
        error = "Choose a target folder outside .godot and the Osteon2D addon";
        return {};
    }
    return s;
}

} // namespace

std::vector<RuntimeFile> embeddedRuntimeFiles(GameEngine engine) {
    std::vector<RuntimeFile> out;
    for (const RuntimeEntry& e : kRuntimeFiles) {
        if (e.engine != (int)engine) continue;
        std::string bytes = resourceBytes(e.id);
        if (!bytes.empty()) out.push_back({e.path, std::move(bytes)});
    }
    return out;
}

std::vector<RuntimeFile> runtimeFilesFromRepo(GameEngine engine, const std::string& repoRoot) {
    std::vector<RuntimeFile> out;
    for (const RuntimeEntry& e : kRuntimeFiles) {
        if (e.engine != (int)engine) continue;
        RuntimeFile f;
        f.path = e.path;
        if (readTextFile(joinPath(joinPath(repoRoot, repoFolder(engine)), e.path), f.bytes)) out.push_back(std::move(f));
    }
    return out;
}

int runtimeFileCount(GameEngine engine) {
    int n = 0;
    for (const RuntimeEntry& e : kRuntimeFiles) n += e.engine == (int)engine;
    return n;
}

const char* gameEngineName(GameEngine engine) { return engine == GameEngine::Unity ? "Unity" : "Godot"; }

std::string checkGameProject(GameEngine engine, const std::string& dir) {
    if (trim(dir).empty()) return "Choose the game project folder first";
    if (!dirExists(dir)) return dir + " does not exist";
    const bool unity = dirExists(joinPath(dir, "Assets")) && dirExists(joinPath(dir, "ProjectSettings"));
    const bool godot = fileExists(joinPath(dir, "project.godot"));
    if (engine == GameEngine::Unity && !unity)
        return dir + " is not a Unity project: it needs an Assets and a ProjectSettings folder." +
               (godot ? std::string(" It looks like a Godot project; choose Godot.") : std::string(" Pick the folder that contains them."));
    if (engine == GameEngine::Godot && !godot)
        return dir + " is not a Godot project: it has no project.godot." +
               (unity ? std::string(" It looks like a Unity project; choose Unity.") : std::string(" Pick the folder that contains project.godot."));
    return {};
}

std::string defaultGameSubfolder(GameEngine engine, const std::string& name) {
    return (engine == GameEngine::Unity ? "Assets/Osteon2D/" : "osteon2d/") + (name.empty() ? std::string("skeleton") : name);
}

std::string gameExportName(const std::string& projectPath) {
    std::string n = projectPath.empty() ? std::string() : gameFileName(stripExtension(fileName(projectPath)));
    return n.empty() ? "skeleton" : n;
}

std::string mergeGodotEditorPlugin(const std::string& projectGodot, const std::string& pluginCfg, bool& changed, bool& ok) {
    changed = false;
    ok = true;
    const bool crlf = projectGodot.find("\r\n") != std::string::npos;
    std::string text = projectGodot;
    if (crlf) {
        std::string t;
        for (size_t i = 0; i < text.size(); i++)
            if (!(text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n')) t += text[i];
        text = t;
    }
    std::vector<std::string> lines;
    {
        size_t pos = 0;
        while (pos <= text.size()) {
            size_t end = text.find('\n', pos);
            if (end == std::string::npos) { lines.push_back(text.substr(pos)); break; }
            lines.push_back(text.substr(pos, end - pos));
            pos = end + 1;
        }
    }
    const std::string entry = "enabled=PackedStringArray(" + gdString(pluginCfg) + ")";
    int header = -1;
    for (size_t i = 0; i < lines.size(); i++)
        if (trim(lines[i]) == "[editor_plugins]") { header = (int)i; break; }
    if (header < 0) {
        // A new section at the end, in the layout Godot writes.
        while (!lines.empty() && trim(lines.back()).empty()) lines.pop_back();
        lines.push_back("");
        lines.push_back("[editor_plugins]");
        lines.push_back("");
        lines.push_back(entry);
        lines.push_back("");
        changed = true;
    } else {
        int enabled = -1;
        for (size_t i = header + 1; i < lines.size(); i++) {
            const std::string t = trim(lines[i]);
            if (!t.empty() && t[0] == '[') break;
            if (t.rfind("enabled=", 0) == 0) { enabled = (int)i; break; }
        }
        if (enabled < 0) {
            int at = header + 1;
            if (at < (int)lines.size() && trim(lines[at]).empty()) at++;
            lines.insert(lines.begin() + at, entry);
            changed = true;
        } else {
            std::string value = trim(trim(lines[enabled]).substr(8));
            const std::string open = "PackedStringArray(";
            if (value.rfind(open, 0) != 0 || value.back() != ')') { ok = false; return projectGodot; }
            const std::string inner = value.substr(open.size(), value.size() - open.size() - 1);
            std::vector<std::string> items; // the quoted strings as written
            std::vector<std::string> plain; // unescaped, for the comparison
            size_t i = 0;
            while (true) {
                while (i < inner.size() && (inner[i] == ' ' || inner[i] == '\t')) i++;
                if (i >= inner.size()) break;
                if (inner[i] != '"') { ok = false; return projectGodot; }
                size_t j = i + 1;
                std::string un;
                while (j < inner.size() && inner[j] != '"') {
                    if (inner[j] == '\\' && j + 1 < inner.size()) j++;
                    un += inner[j++];
                }
                if (j >= inner.size()) { ok = false; return projectGodot; }
                items.push_back(inner.substr(i, j + 1 - i));
                plain.push_back(un);
                i = j + 1;
                while (i < inner.size() && (inner[i] == ' ' || inner[i] == '\t')) i++;
                if (i < inner.size()) {
                    if (inner[i] != ',') { ok = false; return projectGodot; }
                    i++;
                }
            }
            if (std::find(plain.begin(), plain.end(), pluginCfg) != plain.end()) return projectGodot;
            items.push_back(gdString(pluginCfg));
            std::string joined;
            for (size_t k = 0; k < items.size(); k++) joined += (k ? ", " : "") + items[k];
            lines[enabled] = "enabled=" + open + joined + ")";
            changed = true;
        }
    }
    std::string out;
    for (size_t i = 0; i < lines.size(); i++) out += (i ? (crlf ? "\r\n" : "\n") : "") + lines[i];
    return out;
}

bool exportToGameEngine(const Document& doc, const GameExportOptions& options, const RuntimeFileProvider& runtimeFiles,
                        GameExportResult& result, std::string& error) {
    result = GameExportResult();
    const GameEngine engine = options.engine;
    const std::string projectDir = normalizePath(trim(options.projectDir));
    if (std::string problem = checkGameProject(engine, projectDir); !problem.empty()) { error = problem; return false; }
    const std::string name = gameFileName(trim(options.name)).empty() ? std::string("skeleton") : gameFileName(trim(options.name));
    const std::string sub = normalizeSubfolder(engine, options.subfolder.empty() ? defaultGameSubfolder(engine, name) : options.subfolder, error);
    if (sub.empty()) return false;
    const SkeletonData& data = doc.data;
    if (data.animations.empty() && data.slots.empty()) { error = "The skeleton has nothing to export"; return false; }

    // ---- the atlas: every image an attachment can show, sequence frames included (as the web page export) ----
    std::set<std::string> used;
    for (const Skin& skin : data.skins)
        for (const auto& [si, atts] : skin.attachments)
            for (const auto& [an, a] : atts) {
                if (a.type != AttachmentType::Region && a.type != AttachmentType::Mesh && a.type != AttachmentType::LinkedMesh) continue;
                if (a.seqCount <= 0) { used.insert(a.imagePath()); continue; }
                for (int i = 0; i < a.seqCount; i++) {
                    char buf[32];
                    std::snprintf(buf, sizeof buf, "%0*d", std::max(1, a.seqDigits), a.seqStart + i);
                    used.insert(a.imagePath() + buf);
                }
            }
    std::vector<std::string> names;
    std::vector<std::vector<uint8_t>> pixels;
    std::vector<std::pair<int, int>> sizes;
    size_t read = 0;
    for (const std::string& n : used) {
        reportProgress(read++, used.size());
        int w = 0, h = 0;
        std::vector<uint8_t> px;
        const std::string file = doc.imageFileFor(n);
        if (file.empty() || !loadImageFile(file, w, h, px)) {
            result.warnings.push_back(file.empty() || lastImageError().empty() ? "image not found: " + n : n + ": " + lastImageError());
            continue;
        }
        names.push_back(n);
        pixels.push_back(std::move(px));
        sizes.push_back({w, h});
    }
    if (names.empty()) { error = "No images found for this skeleton; set the images folder first"; return false; }
    PackedAtlas atlas = packImages(names, pixels, sizes, name, 4096, 2, false, false);
    for (const std::string& n : atlas.tooBig) result.warnings.push_back("image larger than 4096 pixels left out: " + n);
    std::vector<std::string> pagePng(atlas.pages.size());
    for (size_t p = 0; p < atlas.pages.size(); p++) {
        std::vector<uint8_t> png;
        if (!encodeImageBytes(ImageFormat::Png, atlas.pageSizes[p].first, atlas.pageSizes[p].second, atlas.pages[p].data(), 100, png)) {
            error = "Cannot encode the atlas page";
            return false;
        }
        pagePng[p].assign((const char*)png.data(), png.size());
    }

    // ---- the skeleton JSON (4.2, compact, no editor-only data) ----
    SkeletonData copy = data;
    if (options.scale > 0 && options.scale != 1) scaleSkeletonData(copy, options.scale);
    copy.imagesPath.clear(); // the runtimes read the atlas; no folder of this computer goes into the game
    JsonWriteOptions jo;
    jo.version = "4.2.00";
    jo.pretty = false;
    jo.nonessential = false;
    const std::string json = writeSkeletonJson(copy, jo);

    std::string animation = options.animation;
    if (animation.empty() || data.findAnimation(animation) < 0) animation = data.animations.empty() ? std::string() : data.animations[0].name;
    std::string skin = data.findSkin("default") >= 0 || data.skins.empty() ? std::string("default") : data.skins[0].name;

    // ---- write the character ----
    ProjectWriter w{projectDir, result};
    result.targetDir = joinPath(projectDir, sub);
    if (!w.writeListed(sub + "/" + name + ".json", json, error)) return false;
    if (!w.writeListed(sub + "/" + name + ".atlas", atlas.atlasText, error)) return false;
    for (size_t p = 0; p < atlas.pages.size(); p++)
        if (!w.writeListed(sub + "/" + atlas.pageFiles[p], pagePng[p], error)) return false;
    const bool states = !doc.stateMachine.states.empty();
    if (states && !w.writeListed(sub + "/" + name + ".states.json", writeStateMachine(doc.stateMachine, true, true), error)) return false;
    const bool ragdoll = !doc.ragdoll.empty();
    if (ragdoll) {
        RagdollData rag = doc.ragdoll;
        if (options.scale > 0 && options.scale != 1) scaleRagdoll(rag, options.scale);
        if (!w.writeListed(sub + "/" + name + ".ragdoll.json", writeRagdoll(rag), error)) return false;
    }
    for (const std::string& m : missingInGameRuntimes(data)) result.warnings.push_back(m);
    if (engine == GameEngine::Unity) {
        const std::string marker = "# Written by Osteon2D (File > Export to Game Engine). The Osteon2D Unity package reads it to create\n"
                                   "# " + name + "_SkeletonData.asset and " + name + ".prefab next to it. The next export writes it again.\n"
                                   "skeleton=" + name + ".json\natlas=" + name + ".atlas\nanimation=" + oneLine(animation) + "\nskin=" + oneLine(skin) + "\n" +
                                   (states ? "states=" + name + ".states.json\n" : "") + (ragdoll ? "ragdoll=" + name + ".ragdoll.json\n" : "");
        if (!w.writeListed(sub + "/" + name + ".osteonexport", marker, error)) return false;
    }

    // ---- the runtime ----
    std::vector<RuntimeFile> files;
    auto loadFiles = [&]() {
        if (files.empty() && runtimeFiles) files = runtimeFiles(engine);
        if (files.empty()) result.warnings.push_back(std::string("the ") + gameEngineName(engine) + " runtime is not inside this build of Osteon; install it by hand");
        return !files.empty();
    };
    std::string scriptDir = kGodotAddonDir; // Godot: where osteon_sprite.gd is
    const std::string ownDir = engine == GameEngine::Unity ? kUnityPackageDir : kGodotAddonDir;
    const std::string ownVersionFile = joinPath(joinPath(projectDir, ownDir), engine == GameEngine::Unity ? "package.json" : "plugin.cfg");
    std::string elsewhere;
    const bool own = fileExists(ownVersionFile);
    if (!own) {
        if (engine == GameEngine::Unity) { if (unityRuntimeElsewhere(projectDir)) elsewhere = "yes"; }
        else elsewhere = godotAddonElsewhere(projectDir);
    }
    if (own) {
        // Installed in Osteon's own folder: add files a newer Osteon brought (e.g. the auto setup), and replace the
        // others only when the bundled runtime is newer than the installed one.
        if (options.installRuntime && loadFiles()) {
            std::string installedText;
            readTextFile(ownVersionFile, installedText);
            const std::string installed = engine == GameEngine::Unity ? unityPackageVersion(installedText) : godotPluginVersion(installedText);
            const bool newer = compareVersions(bundledVersion(engine, files), installed) > 0;
            if (!copyRuntime(w, ownDir, files, newer, result.runtimeFiles, error)) return false;
            result.runtimeUpdated = result.runtimeFiles > 0;
        }
    } else if (!elsewhere.empty()) {
        if (engine == GameEngine::Godot) scriptDir = elsewhere;
    } else if (options.installRuntime) {
        if (loadFiles()) {
            if (!copyRuntime(w, ownDir, files, true, result.runtimeFiles, error)) return false;
            result.runtimeInstalled = true;
            if (engine == GameEngine::Godot) {
                const std::string pg = joinPath(projectDir, "project.godot");
                std::string text;
                if (!readTextFile(pg, text)) { error = "Cannot read " + pg; return false; }
                bool changed = false, ok = true;
                const std::string merged = mergeGodotEditorPlugin(text, std::string("res://") + kGodotAddonDir + "/plugin.cfg", changed, ok);
                if (!ok) result.warnings.push_back("project.godot: the [editor_plugins] list was not understood; enable Osteon2D in Project Settings > Plugins");
                else if (changed) {
                    if (!w.writeListed("project.godot", merged, error)) return false;
                    result.pluginEnabled = true;
                }
            }
        } else result.runtimeMissing = true;
    } else result.runtimeMissing = true;

    // ---- Godot: a ready scene (created once; an existing one may have been edited and is kept) ----
    if (engine == GameEngine::Godot) {
        const std::string sceneRel = sub + "/" + name + ".tscn";
        std::string kept;
        if (fileExists(joinPath(projectDir, sceneRel))) {
            if (states && readTextFile(joinPath(projectDir, sceneRel), kept) && kept.find("states_path") == std::string::npos)
                result.warnings.push_back(name + ".tscn was made before the state machine: set its States Path to " + name + ".states.json");
            if (ragdoll && readTextFile(joinPath(projectDir, sceneRel), kept) && kept.find("ragdoll_path") == std::string::npos)
                result.warnings.push_back(name + ".tscn was made before the ragdoll: set its Ragdoll Path to " + name + ".ragdoll.json");
        } else {
            const std::string res = "res://" + sub + "/" + name;
            std::string scene = "[gd_scene load_steps=2 format=3]\n\n"
                                "[ext_resource type=\"Script\" path=" + gdString("res://" + scriptDir + "/osteon_sprite.gd") + " id=\"1_osteon\"]\n\n"
                                "[node name=" + gdString(name) + " type=\"Node2D\"]\n"
                                "script = ExtResource(\"1_osteon\")\n"
                                "skeleton_path = " + gdString(res + ".json") + "\n"
                                "atlas_path = " + gdString(res + ".atlas") + "\n"
                                "skin = " + gdString(skin) + "\n";
            if (!animation.empty()) scene += "animation = " + gdString(animation) + "\n";
            if (ragdoll) scene += "ragdoll_path = " + gdString(res + ".ragdoll.json") + "\n";
            if (states) scene += "states_path = " + gdString(res + ".states.json") + "\n";
            if (!w.writeListed(sceneRel, scene, error)) return false;
            result.sceneWritten = true;
        }
    }

    // ---- the status line ----
    const std::string where = engine == GameEngine::Godot ? "res://" + sub + "/" : sub + "/";
    std::string s = "Exported " + name + " to " + gameEngineName(engine) + " (" + where + "): " + std::to_string(result.written.size()) + " file(s) written";
    if (!result.unchanged.empty()) s += ", " + std::to_string(result.unchanged.size()) + " unchanged";
    if (result.runtimeInstalled) s += engine == GameEngine::Unity ? "; runtime installed in Packages/com.osteon2d.runtime" : "; addon installed";
    if (result.runtimeUpdated) s += "; runtime updated (" + std::to_string(result.runtimeFiles) + " file(s))";
    if (result.pluginEnabled) s += " and enabled";
    if (result.runtimeMissing) s += engine == GameEngine::Unity ? "; the Osteon2D Unity package is not installed" : "; the Osteon2D addon is not installed";
    if (engine == GameEngine::Godot) s += result.sceneWritten ? ". Open or instance " + name + ".tscn" : ". " + name + ".tscn was kept";
    else s += ". In Unity, drag " + name + ".prefab from " + sub + " into a scene";
    if (!result.warnings.empty()) s += " (" + std::to_string(result.warnings.size()) + " warning(s): " + result.warnings[0] + ")";
    result.summary = s;
    return true;
}

} // namespace osteon
