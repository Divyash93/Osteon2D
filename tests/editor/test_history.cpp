// Project history: copies after each save, no duplicates, oldest removed past the limit.
#include "../Test.h"
#include "History.h"
#include "Util.h"
#include <filesystem>

using namespace osteon;
namespace fs = std::filesystem;

static std::string freshDir(const char* name) {
    fs::path p = fs::temp_directory_path() / "osteon_history_test" / name;
    std::error_code ec;
    fs::remove_all(p, ec);
    fs::create_directories(p);
    return normalizePath(p.string());
}

TEST(history_keeps_a_copy_per_changed_save_newest_first) {
    std::string dir = freshDir("basic"), data = joinPath(dir, "data"), proj = joinPath(dir, "hero.ost");
    writeTextFile(proj, "{\"v\":1}");
    CHECK(addHistorySnapshot(proj, data, 10, 1000));
    CHECK(!addHistorySnapshot(proj, data, 10, 1001));          // saved again without changes: nothing new
    writeTextFile(proj, "{\"v\":2}");
    CHECK(addHistorySnapshot(proj, data, 10, 1002));
    auto list = listHistory(proj, data);
    CHECK(list.size() == 2);
    CHECK(list[0].time == 1002 && list[1].time == 1000);        // newest first
    std::string text;
    CHECK(readTextFile(list[1].file, text) && text == "{\"v\":1}"); // the old version is still there
    CHECK(list[0].size == 7);
    CHECK(fileExists(joinPath(historyDir(proj, data), "project.txt")));
}

TEST(history_removes_the_oldest_copies_past_the_limit) {
    std::string dir = freshDir("limit"), data = joinPath(dir, "data"), proj = joinPath(dir, "hero.ost");
    for (int i = 0; i < 6; i++) {
        writeTextFile(proj, "version " + std::to_string(i));
        addHistorySnapshot(proj, data, 3, 2000 + i);
    }
    auto list = listHistory(proj, data);
    CHECK(list.size() == 3);
    CHECK(list[0].time == 2005 && list[2].time == 2003);
    std::string text;
    CHECK(readTextFile(list[2].file, text) && text == "version 3");
}

TEST(history_handles_two_saves_in_one_second_and_can_be_switched_off) {
    std::string dir = freshDir("same"), data = joinPath(dir, "data"), proj = joinPath(dir, "hero.ost");
    writeTextFile(proj, "a");
    CHECK(addHistorySnapshot(proj, data, 10, 3000));
    writeTextFile(proj, "b");
    CHECK(addHistorySnapshot(proj, data, 10, 3000));            // same second: a second name, not an overwrite
    auto list = listHistory(proj, data);
    CHECK(list.size() == 2);
    std::string newest;
    CHECK(readTextFile(list[0].file, newest) && newest == "b");
    writeTextFile(proj, "c");
    CHECK(!addHistorySnapshot(proj, data, 0, 3001));            // 0 = history off
    CHECK(listHistory(proj, data).size() == 2);
    CHECK(listHistory(joinPath(dir, "other.ost"), data).empty()); // each project has its own history
}
