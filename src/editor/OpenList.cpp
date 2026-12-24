#include "OpenList.h"
#include "Util.h"
#include <algorithm>
#include <sstream>

namespace osteon {

namespace {

std::string lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32;
    return s;
}

std::vector<OpenEntry> ordered(const std::vector<std::string>& stars, const std::vector<std::string>& others, bool folders) {
    std::vector<OpenEntry> out;
    std::vector<std::string> seen;
    auto add = [&](const std::string& path, bool star) {
        if (path.empty() || OpenList::contains(seen, path)) return;
        seen.push_back(path);
        const std::string ext = extension(path);
        OpenEntry e;
        e.path = path;
        e.name = folders || (ext != ".ost" && ext != ".osteon") ? fileName(path) : stripExtension(fileName(path));
        if (e.name.empty()) e.name = path; // a drive
        e.star = star;
        out.push_back(e);
    };
    for (const std::string& p : stars) add(p, true);
    for (const std::string& p : others) add(p, false);
    for (OpenEntry& e : out)
        if (std::count_if(out.begin(), out.end(), [&](const OpenEntry& o) { return lower(o.name) == lower(e.name); }) > 1) e.note = fileName(parentDir(e.path));
    return out;
}

} // namespace

bool OpenList::contains(const std::vector<std::string>& list, const std::string& path) {
    const std::string key = projectKey(path);
    return std::any_of(list.begin(), list.end(), [&](const std::string& p) { return projectKey(p) == key; });
}

void OpenList::setStar(std::vector<std::string>& list, const std::string& path, bool on) {
    const std::string key = projectKey(path);
    list.erase(std::remove_if(list.begin(), list.end(), [&](const std::string& p) { return projectKey(p) == key; }), list.end());
    if (on) list.push_back(normalizePath(path));
}

std::vector<OpenEntry> OpenList::files(const std::vector<std::string>& recent) const { return ordered(starFiles, recent, false); }

std::vector<OpenEntry> OpenList::folders(const std::vector<std::string>& recent) const {
    std::vector<std::string> dirs;
    for (const std::string& p : recent)
        if (std::string d = parentDir(p); !contains(hiddenFolders, d)) dirs.push_back(d);
    return ordered(starFolders, dirs, true);
}

void OpenList::hideFolder(const std::string& path) {
    setStar(starFolders, path, false);
    setStar(hiddenFolders, path, true);
}

void OpenList::opened(const std::string& projectPath) { setStar(hiddenFolders, parentDir(projectPath), false); }

std::string OpenList::save() const {
    std::string out;
    for (const std::string& p : starFiles) out += "file " + p + "\n";
    for (const std::string& p : starFolders) out += "folder " + p + "\n";
    for (const std::string& p : hiddenFolders) out += "hidden " + p + "\n";
    return out;
}

void OpenList::load(const std::string& text) {
    *this = OpenList();
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t at = line.find(' ');
        if (at == std::string::npos || at + 1 >= line.size()) continue;
        const std::string kind = line.substr(0, at), path = line.substr(at + 1);
        std::vector<std::string>* list = kind == "file" ? &starFiles : kind == "folder" ? &starFolders : kind == "hidden" ? &hiddenFolders : nullptr;
        if (list && !contains(*list, path)) list->push_back(path);
    }
}

bool openEntryMatches(const OpenEntry& e, const std::string& typed) {
    const std::string t = lower(typed);
    return t.empty() || lower(e.name).find(t) != std::string::npos || lower(e.note).find(t) != std::string::npos;
}

} // namespace osteon
