// Old files keep opening: every file in tests/data/compat was saved by an earlier Osteon or by Spine, and must open
// with the same content. Newer project formats are refused with a clear message.
#include "../Test.h"
#include "Document.h"
#include "SkeletonBinary.h"
#include "Util.h"
#include <filesystem>
#include <fstream>
#include <iterator>

using namespace osteon;
namespace fs = std::filesystem;

static std::string compatFile(const char* name) {
    return normalizePath((fs::path(__FILE__).parent_path().parent_path() / "data" / "compat" / name).string());
}

TEST(compat_old_projects_and_spine_files_open_unchanged) {
    struct Expect { const char* file; size_t bones, slots, animations; int format; };
    const Expect files[] = {
        {"format0_character_rig.osteon", 16, 18, 1, 0},
        {"format1_rich.ost", 5, 3, 2, 1},
        {"spine42_character_rig.json", 3, 18, 1, 0},
        {"spine42_rich.json", 5, 3, 1, 0},
        {"spine43_rich.json", 5, 3, 1, 0},
    };
    for (const Expect& e : files) {
        Document doc;
        doc.keepRecent = false;
        std::string err, text;
        const std::string path = compatFile(e.file);
        CHECK(readTextFile(path, text));
        CHECK(Document::projectFormatOf(text) == e.format);
        if (!doc.openFile(path, err)) { test::fail(__FILE__, __LINE__, std::string(e.file) + ": " + err); continue; }
        CHECK(doc.data.bones.size() == e.bones);
        CHECK(doc.data.slots.size() == e.slots);
        CHECK(doc.data.animations.size() == e.animations);
        doc.updatePose();
    }
    // Format 1 keeps its editor state (animation 1 was current).
    Document doc;
    doc.keepRecent = false;
    std::string err;
    CHECK(doc.openFile(compatFile("format1_rich.ost"), err));
    CHECK(doc.data.ik.size() == 1 && doc.data.physics.size() == 1 && doc.data.sliders.size() == 1);
    // Spine 4.2 binary.
    std::ifstream f(compatFile("spine42_rich.skel"), std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    SkeletonData d;
    CHECK(readSkeletonBinary(bytes.data(), bytes.size(), d).ok);
    CHECK(d.bones.size() == 5 && d.slots.size() == 3 && d.animations.size() == 2);
}

TEST(compat_projects_save_the_current_format_and_newer_ones_are_refused) {
    Document doc;
    doc.keepRecent = false;
    std::string err;
    CHECK(doc.openFile(compatFile("format0_character_rig.osteon"), err));
    const std::string saved = (fs::temp_directory_path() / "osteon_compat_saved.ost").string();
    CHECK(doc.saveProject(saved, err));
    std::string text;
    CHECK(readTextFile(saved, text));
    CHECK(Document::projectFormatOf(text) == Document::kProjectFormat);
    // The same file claiming a format from the future.
    const std::string tag = "\"format\":" + std::to_string(Document::kProjectFormat);
    size_t at = text.find(tag);
    if (at == std::string::npos) { // pretty-printed
        const std::string spaced = "\"format\": " + std::to_string(Document::kProjectFormat);
        at = text.find(spaced);
        CHECK(at != std::string::npos);
        if (at != std::string::npos) text.replace(at, spaced.size(), "\"format\": 99");
    } else {
        text.replace(at, tag.size(), "\"format\":99");
    }
    CHECK(writeTextFile(saved, text));
    Document newer;
    newer.keepRecent = false;
    CHECK(!newer.openFile(saved, err));
    CHECK(err.find("newer Osteon") != std::string::npos);
    fs::remove(saved);
}
