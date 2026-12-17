// The sample character that Home's "Open sample character" unpacks (samples/showcase, built into Osteon.exe).
#include "../Test.h"
#include "Document.h"
#include "Util.h"

using namespace osteon;

TEST(sample_character_opens_with_its_four_animations) {
    Document doc;
    doc.keepRecent = false;
    std::string err;
    if (!doc.openFile(test::repoPath("samples/showcase/showcase.ost"), err)) { test::fail(__FILE__, __LINE__, "cannot open the sample: " + err); return; }
    for (const char* a : {"idle", "walk", "run", "jump"}) CHECK(doc.data.findAnimation(a) >= 0);
    CHECK(doc.data.bones.size() > 10);
    // Every image the sample uses is shipped with it (app.rc embeds the same files).
    for (const auto& s : doc.data.slots)
        if (!s.attachment.empty()) CHECK(fileExists(test::repoPath("samples/showcase/images/" + s.attachment + ".png")));
}
