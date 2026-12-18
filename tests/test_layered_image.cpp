// Aseprite, Krita and OpenRaster import: the same three-layer picture in each format (tools/make_layered_fixtures.py).
#include "Test.h"
#include "Inflate.h"
#include "LayeredImage.h"
#include <cmath>
#include <fstream>
#include <iterator>

using namespace osteon;

namespace {

std::vector<uint8_t> fileBytes(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

bool pixelIs(const PsdLayer& L, int x, int y, int r, int g, int b, int a) {
    const uint8_t* p = &L.rgba[((size_t)(y - L.top) * L.width() + (x - L.left)) * 4];
    return p[0] == r && p[1] == g && p[2] == b && p[3] == a;
}

// What every reader must produce for the test picture (bottom to top: body, hand, hidden).
void checkPicture(const std::string& file, const std::string& bodyName, float handOpacity) {
    PsdDocument d;
    std::string err;
    const bool ok = readLayeredImage(test::repoPath("tests/data/layered/" + file), d, err);
    if (!ok) std::printf("      %s: %s\n", file.c_str(), err.c_str());
    CHECK(ok);
    if (!ok) return;
    CHECK(d.width == 64 && d.height == 48);
    CHECK(d.layers.size() == 3);
    if (d.layers.size() != 3) return;
    const PsdLayer& body = d.layers[0];
    CHECK(body.name == bodyName);
    CHECK(body.left == 10 && body.top == 8 && body.width() == 20 && body.height() == 30);
    CHECK(body.visible && std::fabs(body.opacity - 1) < 1e-3f && body.groupPath.empty());
    CHECK(pixelIs(body, 10, 8, 200, 40, 40, 255) && pixelIs(body, 29, 37, 200, 40, 40, 255));
    const PsdLayer& hand = d.layers[1];
    CHECK(hand.name == "hand");
    CHECK(hand.left == 40 && hand.top == 20 && hand.width() == 8 && hand.height() == 6);
    CHECK(hand.groupPath.size() == 1 && hand.groupPath[0] == "arm");
    CHECK(std::fabs(hand.opacity - handOpacity) < 0.01f);
    CHECK(pixelIs(hand, 43, 22, 40, 200, 40, 255));
    const PsdLayer& hidden = d.layers[2];
    CHECK(hidden.name == "hidden" && !hidden.visible && hidden.width() == 4 && hidden.height() == 4);
}

} // namespace

TEST(layered_aseprite_reads_layers_groups_and_cels) { checkPicture("picture.aseprite", "body", 128 / 255.0f); }
TEST(layered_krita_reads_paint_layers_and_tiles) {
    checkPicture("picture.kra", "body & legs", 128 / 255.0f);
    PsdDocument d;
    std::string err;
    readLayeredImage(test::repoPath("tests/data/layered/picture.kra"), d, err);
    CHECK(d.skippedLayers == 1); // the vector layer
}
TEST(layered_openraster_reads_stack_and_pngs) { checkPicture("picture.ora", "body", 0.502f); }

TEST(layered_file_types) {
    CHECK(isLayeredImageFile("a/b/c.PSD") && isLayeredImageFile("x.aseprite") && isLayeredImageFile("x.ase") && isLayeredImageFile("x.kra") && isLayeredImageFile("x.ora"));
    CHECK(!isLayeredImageFile("x.png") && !isLayeredImageFile("dir.kra/file"));
    PsdDocument d;
    std::string err;
    CHECK(!readLayeredImage("missing-file.kra", d, err) && !err.empty());
}

TEST(layered_damaged_files_fail_cleanly) {
    for (const char* f : {"picture.aseprite", "picture.kra", "picture.ora"}) {
        std::vector<uint8_t> good = fileBytes(test::repoPath(std::string("tests/data/layered/") + f));
        CHECK(!good.empty());
        auto readAny = [&](const std::vector<uint8_t>& b, PsdDocument& d, std::string& e) {
            std::string n = f;
            if (n.find(".aseprite") != std::string::npos) return readAsepriteMemory(b, d, e);
            if (n.find(".kra") != std::string::npos) return readKritaMemory(b, d, e);
            return readOpenRasterMemory(b, d, e);
        };
        // Cut short at many points, and with bytes flipped: never a crash, and an error message on failure.
        for (size_t cut = 0; cut < good.size(); cut += 37) {
            std::vector<uint8_t> b(good.begin(), good.begin() + cut);
            PsdDocument d;
            std::string e;
            if (!readAny(b, d, e)) CHECK(!e.empty());
        }
        for (size_t i = 0; i < good.size(); i += 13) {
            std::vector<uint8_t> b = good;
            b[i] ^= 0x5A;
            PsdDocument d;
            std::string e;
            if (!readAny(b, d, e)) CHECK(!e.empty());
        }
    }
}

TEST(inflate_stored_and_lzf) {
    // A zlib stream with one stored block: "hello".
    const uint8_t z[] = {0x78, 0x01, 0x01, 0x05, 0x00, 0xFA, 0xFF, 'h', 'e', 'l', 'l', 'o', 0x06, 0x2C, 0x02, 0x15};
    std::vector<uint8_t> out;
    CHECK(inflateZlib(z, sizeof z, out, 100) && std::string(out.begin(), out.end()) == "hello");
    CHECK(!inflateZlib(z, sizeof z, out, 3)); // over the limit
    // LZF: literal "ab", then a back reference copying 4 bytes from 2 back -> "ababab".
    const uint8_t lzf[] = {0x01, 'a', 'b', (2 << 5) | 0, 0x01};
    CHECK(lzfDecompress(lzf, sizeof lzf, out, 6) && std::string(out.begin(), out.end()) == "ababab");
    CHECK(!lzfDecompress(lzf, sizeof lzf, out, 5));
}
