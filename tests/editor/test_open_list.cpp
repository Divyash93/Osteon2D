// The lists of the Open Project window: order, stars, folders, removing and saving.
#include "../Test.h"
#include "OpenList.h"

using namespace osteon;

TEST(open_list_puts_starred_first_and_lists_each_once) {
    OpenList l;
    const std::vector<std::string> recent = {"C:/work/hero/hero.ost", "C:/work/cat/cat.ost", "D:/old/hero.ost", "D:/old/rig.json"};
    OpenList::setStar(l.starFiles, "c:\\work\\cat\\CAT.ost", true); // another spelling of the same file
    std::vector<OpenEntry> f = l.files(recent);
    CHECK(f.size() == 4);
    CHECK(f[0].star && f[0].name == "CAT");
    CHECK(f[1].name == "hero" && f[1].note == "hero" && !f[1].star);
    CHECK(f[2].name == "hero" && f[2].note == "old"); // two of the same name: told apart by their folder
    CHECK(f[3].name == "rig.json" && f[3].note.empty());
    OpenList::setStar(l.starFiles, "C:/work/cat/cat.ost", false);
    CHECK(l.starFiles.empty());
    CHECK(l.files(recent)[0].name == "hero");
    // A starred project stays when it is no longer among the recent ones.
    OpenList::setStar(l.starFiles, "D:/old/hero.ost", true);
    CHECK(l.files({}).size() == 1);
}

TEST(open_list_folders_follow_the_recent_projects) {
    OpenList l;
    const std::vector<std::string> recent = {"C:/work/hero/hero.ost", "C:/work/hero/hero2.ost", "D:/old/rig.json"};
    std::vector<OpenEntry> d = l.folders(recent);
    CHECK(d.size() == 2);
    CHECK(d[0].path == "C:/work/hero" && d[1].name == "old");
    OpenList::setStar(l.starFolders, "E:/art", true);
    CHECK(l.folders(recent)[0].name == "art");
    l.hideFolder("C:/work/hero");
    CHECK(l.folders(recent).size() == 2);
    l.hideFolder("E:/art");
    CHECK(l.folders(recent).size() == 1);
    l.opened("C:/work/hero/hero.ost"); // opened again: listed again
    CHECK(l.folders(recent).size() == 2);
}

TEST(open_list_survives_saving_and_damage) {
    OpenList l;
    OpenList::setStar(l.starFiles, "C:/a b/x y.ost", true);
    OpenList::setStar(l.starFolders, "C:/a b", true);
    l.hideFolder("C:/gone");
    OpenList back;
    back.load(l.save());
    CHECK(back.starFiles == l.starFiles && back.starFolders == l.starFolders && back.hiddenFolders == l.hiddenFolders);
    back.load("file\nfile \nrubbish\r\n\nfolder C:/ok\r\nfolder c:/OK\nother C:/x\n");
    CHECK(back.starFiles.empty() && back.starFolders.size() == 1 && back.hiddenFolders.empty());
}

TEST(open_list_filter_ignores_capitals) {
    OpenEntry e;
    e.name = "SpaceCat";
    e.note = "Old";
    CHECK(openEntryMatches(e, "") && openEntryMatches(e, "cat") && openEntryMatches(e, "OLD") && !openEntryMatches(e, "dog"));
}
