// What the Open Project window lists: recent projects and their folders, the starred ones first.
#pragma once
#include <string>
#include <vector>

namespace osteon {

struct OpenEntry {
    std::string path, name;
    std::string note;     // the folder's name, where two entries have the same name
    bool star = false;
    bool exists = true;   // filled in by the window
};

struct OpenList {
    std::vector<std::string> starFiles, starFolders;
    std::vector<std::string> hiddenFolders; // taken off the list by the user, until a project in them is opened again

    static bool contains(const std::vector<std::string>& list, const std::string& path); // any spelling of the same Windows path
    static void setStar(std::vector<std::string>& list, const std::string& path, bool on);

    /** Starred first in the order they were starred, then the recent ones, the latest first. */
    std::vector<OpenEntry> files(const std::vector<std::string>& recent) const;
    /** The same for folders: the starred ones, then those the recent projects are in. */
    std::vector<OpenEntry> folders(const std::vector<std::string>& recent) const;
    void hideFolder(const std::string& path);
    void opened(const std::string& projectPath); // its folder is listed again

    std::string save() const;
    void load(const std::string& text);
};

/** Whether an entry's name or note contains what was typed (capitals do not matter). */
bool openEntryMatches(const OpenEntry& e, const std::string& typed);

} // namespace osteon
