#include "History.h"
#include "Util.h"
#include <algorithm>
#include <cstdio>

namespace osteon {

std::string historyDir(const std::string& projectPath, const std::string& dataDir) {
    return joinPath(joinPath(dataDir, "history"), projectKey(projectPath));
}

std::vector<HistoryEntry> listHistory(const std::string& projectPath, const std::string& dataDir) {
    std::vector<HistoryEntry> out;
    std::vector<int> seq; // the -NN of a second save in the same second
    std::string dir = historyDir(projectPath, dataDir);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(widen(joinPath(dir, "*.ost")).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::string name = narrow(fd.cFileName);
        long long t = 0;
        int n = 0;
        if (std::sscanf(name.c_str(), "%lld-%d", &t, &n) < 1) continue;
        HistoryEntry e;
        e.file = joinPath(dir, name);
        e.time = t;
        e.size = ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        out.push_back(e);
        seq.push_back(n);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    // Newest first: by time, then by the same-second number.
    std::vector<size_t> idx(out.size());
    for (size_t i = 0; i < idx.size(); i++) idx[i] = i;
    std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return out[a].time != out[b].time ? out[a].time > out[b].time : seq[a] > seq[b]; });
    std::vector<HistoryEntry> sorted;
    for (size_t i : idx) sorted.push_back(out[i]);
    return sorted;
}

bool addHistorySnapshot(const std::string& projectPath, const std::string& dataDir, int keep, int64_t now) {
    if (keep <= 0 || projectPath.empty()) return false;
    std::string text;
    if (!readTextFile(projectPath, text)) return false;
    std::string dir = historyDir(projectPath, dataDir);
    if (!makeDirs(dir)) return false;
    writeTextFile(joinPath(dir, "project.txt"), normalizePath(projectPath) + "\n"); // which project these copies belong to
    std::vector<HistoryEntry> list = listHistory(projectPath, dataDir);
    bool wrote = false;
    std::string newest;
    if (list.empty() || !readTextFile(list[0].file, newest) || newest != text) { // saving without changes adds nothing
        char name[48];
        std::snprintf(name, sizeof name, "%012lld.ost", (long long)now);
        std::string path = joinPath(dir, name);
        for (int i = 1; fileExists(path) && i < 100; i++) { // two saves in the same second
            std::snprintf(name, sizeof name, "%012lld-%02d.ost", (long long)now, i);
            path = joinPath(dir, name);
        }
        wrote = writeTextFile(path, text);
        list = listHistory(projectPath, dataDir);
    }
    for (size_t i = (size_t)keep; i < list.size(); i++) DeleteFileW(widen(list[i].file).c_str());
    return wrote;
}

} // namespace osteon
