// Project history: a copy of the project file after every save, so an older version can be restored.
// Copies live in <data>/history/<project key>/<unix time>.ost, newest kept, oldest removed past the limit.
// Only the project file is copied; the images stay where they are.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace osteon {

struct HistoryEntry {
    std::string file;   // full path of the copy
    int64_t time = 0;   // when it was saved (seconds since 1970, UTC)
    uint64_t size = 0;  // bytes
};

/** The folder that holds the copies of one project. */
std::string historyDir(const std::string& projectPath, const std::string& dataDir);
/** Copies the project file into its history (named by `now`) unless it equals the newest copy, then keeps only the `keep`
    newest copies. keep <= 0 does nothing. Returns true when a copy was written. */
bool addHistorySnapshot(const std::string& projectPath, const std::string& dataDir, int keep, int64_t now);
/** The copies of a project, newest first. */
std::vector<HistoryEntry> listHistory(const std::string& projectPath, const std::string& dataDir);

} // namespace osteon
