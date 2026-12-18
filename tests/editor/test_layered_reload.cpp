// Live reload of an imported layered file, and import of Aseprite / Krita / OpenRaster into a project.
#include "../Test.h"
#include "Document.h"
#include "Gfx.h"
#include "Util.h"
#include "../test_psd.h"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace osteon;
namespace fs = std::filesystem;

static std::string freshReloadDir(const char* name) {
    fs::path p = fs::temp_directory_path() / "osteon_reloadtest" / name;
    std::error_code ec;
    fs::remove_all(p, ec);
    fs::create_directories(p, ec);
    return p.generic_string();
}

static void writeBytes(const std::string& path, const std::vector<uint8_t>& b) {
    std::ofstream f(path, std::ios::binary);
    f.write((const char*)b.data(), (std::streamsize)b.size());
}

static psdtest::Layer layer(const char* name, int l, int t, int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    psdtest::Layer L;
    L.name = name;
    L.left = l; L.top = t; L.right = l + w; L.bottom = t + h;
    L.rgba = psdtest::solid(w, h, r, g, b, 255);
    return L;
}

static const Attachment* attachmentOf(Document& doc, const std::string& slot) {
    for (int i = 0; i < (int)doc.data.slots.size(); i++)
        if (doc.data.slots[i].name == slot) return doc.data.defaultSkin().get(i, doc.data.slots[i].attachment);
    return nullptr;
}

TEST(layered_reload_updates_moves_and_adds_layers) {
    (void)CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const std::string dir = freshReloadDir("reload");
    const std::string psd = dir + "/hero.psd";
    writeBytes(psd, psdtest::writePsd(40, 30, {layer("body", 10, 10, 10, 10, 255, 0, 0), layer("hat", 0, 0, 6, 4, 0, 0, 255)}));
    Document doc;
    doc.newProject();
    doc.imagesDir = dir + "/images";
    fs::create_directories(doc.imagesDir);
    std::string err;
    CHECK(doc.importPsd(psd, err) == 2);
    CHECK(doc.layeredSources.size() == 1 && doc.layeredSources[0].layers.size() == 2);
    const Attachment* body = attachmentOf(doc, "body");
    CHECK(body && body->x == -5 && body->y == 0);

    // The body is put on a rotated, moved bone: the reload must move it in that bone's space.
    doc.checkpoint("rig");
    BoneData b;
    b.name = "torso";
    b.parent = 0;
    b.x = 3; b.y = 4; b.rotation = 90;
    doc.data.bones.push_back(b);
    const int bodySlot = 0;
    CHECK(doc.data.slots[bodySlot].name == "body");
    doc.data.slots[bodySlot].bone = 1;
    {   // keep the body where it was on screen: (-5, 0) world is (-4, 8) in the bone's space (x along world y)
        Attachment* a = doc.data.defaultSkin().get(bodySlot, doc.data.slots[bodySlot].attachment);
        a->x = -4; a->y = 8;
    }
    doc.updatePose();

    // Edit the file: the body repainted, 4 px wider and moved 6 px right; the hat deleted; a new cape layer.
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    writeBytes(psd, psdtest::writePsd(40, 30, {layer("body", 16, 10, 14, 10, 0, 255, 0), layer("cape", 2, 20, 8, 6, 9, 9, 9)}));
    Document::ReloadReport rep;
    CHECK(doc.reloadLayered(0, err, &rep));
    CHECK(rep.updated == 1 && rep.moved == 1 && rep.added == 1 && rep.missing == 1);
    body = attachmentOf(doc, "body");
    CHECK(body != nullptr);
    if (body) {
        CHECK_NEAR(body->width, 14, 1e-4);
        // The centre moved (+8, 0) in the canvas (2 from the width, 6 from the move): world +8 x is +8 along the bone's -y.
        CHECK_NEAR(body->x, -4, 1e-3);
        CHECK_NEAR(body->y, 0, 1e-3);
    }
    CHECK(attachmentOf(doc, "cape") != nullptr);
    CHECK(attachmentOf(doc, "hat") != nullptr); // a layer gone from the file stays in the project
    int w = 0, h = 0;
    CHECK(loadImageFileSize(dir + "/images/hero/body.png", w, h) && w == 14 && h == 10);
    // Undo takes the attachment changes back in one step.
    doc.undo();
    body = attachmentOf(doc, "body");
    CHECK(body && body->width == 10 && attachmentOf(doc, "cape") == nullptr);
    doc.redo();

    // Nothing changed: a second reload does nothing.
    CHECK(doc.reloadLayered(0, err, &rep));
    CHECK(rep.updated == 0 && rep.added == 0);

    // The link is saved in the project and found again when it is opened.
    const std::string project = dir + "/hero.ost";
    CHECK(doc.saveProject(project, err));
    Document again;
    CHECK(again.openFile(project, err));
    CHECK(again.layeredSources.size() == 1);
    if (!again.layeredSources.empty()) {
        CHECK(again.layeredSources[0].path == normalizePath(psd));
        CHECK(again.layeredSources[0].layers.size() == 3); // body, cape and the missing hat
        CHECK(again.reloadLayered(0, err, &rep) && rep.updated == 0 && rep.added == 0);
    }
}

TEST(layered_import_of_aseprite_krita_and_openraster) {
    (void)CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    for (const char* f : {"picture.aseprite", "picture.kra", "picture.ora"}) {
        const std::string dir = freshReloadDir("formats");
        const std::string src = dir + "/" + f;
        fs::copy_file(fs::path(test::repoPath(std::string("tests/data/layered/") + f)), fs::path(src));
        Document doc;
        doc.newProject();
        std::string err;
        int hidden = 0;
        const int n = doc.importPsd(src, err, &hidden);
        if (n != 2) std::printf("      %s: %d %s\n", f, n, err.c_str());
        CHECK(n == 2 && hidden == 1);
        CHECK(doc.data.slots.size() == 2 && doc.layeredSources.size() == 1);
        const Attachment* hand = attachmentOf(doc, "hand");
        CHECK(hand && hand->width == 8 && hand->height == 6);
        // centre (44, 23) in a 64 x 48 canvas -> (12, 1)
        if (hand) { CHECK_NEAR(hand->x, 12, 1e-4); CHECK_NEAR(hand->y, 1, 1e-4); }
    }
}
