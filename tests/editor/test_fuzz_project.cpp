// Damaged project files: opening one must fail with a message or open something the editor can pose, never crash.
#include "../Test.h"
#include "../fuzz_common.h"
#include "Document.h"
#include "SkeletonJson.h"
#include "Util.h"
#include <filesystem>

using namespace osteon;

TEST(fuzz_damaged_projects_open_or_are_refused) {
    const SkeletonData rig = fuzz::richRig();
    JsonWriteOptions o;
    o.editorBlock = R"({"imagesDir":"C:/nowhere","skin":0,"animation":1,"autoKey":true,"loop":false})";
    const std::string original = writeSkeletonJson(rig, o);
    const std::string path = (std::filesystem::temp_directory_path() / "osteon_fuzz_project.ost").string();
    std::mt19937 rng(2468);
    int opened = 0;
    for (int iter = 0; iter < 300; iter++) {
        std::string s = original;
        fuzz::mutateText(s, rng);
        CHECK(writeTextFile(path, s));
        Document doc;
        doc.keepRecent = false;
        std::string err;
        if (!doc.openFile(path, err)) { CHECK(!err.empty()); continue; }
        opened++;
        CHECK(doc.skin >= 0 && doc.skin < (int)std::max<size_t>(1, doc.data.skins.size()));
        CHECK(doc.animation >= -1 && doc.animation < (int)doc.data.animations.size());
        doc.updatePose();
        if (doc.animation >= 0) { doc.setMode(Mode::Animate); doc.setTime(0.5f); doc.updatePose(); }
    }
    CHECK(opened > 0);
    // Editor state pointing past the lists is ignored.
    o.editorBlock = R"({"skin":99,"animation":12345,"autoKey":"yes"})";
    CHECK(writeTextFile(path, writeSkeletonJson(rig, o)));
    Document doc;
    doc.keepRecent = false;
    std::string err;
    CHECK(doc.openFile(path, err));
    CHECK(doc.skin == 0);
    CHECK(doc.animation >= 0 && doc.animation < (int)doc.data.animations.size());
    std::filesystem::remove(path);
}
