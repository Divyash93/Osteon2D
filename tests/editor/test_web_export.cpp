// File > Export > Web page: one .html file with the web runtime, the skeleton, the atlas and the packed images inside.
#include "../Test.h"
#include "Document.h"
#include "Geometry.h"
#include "Gfx.h"
#include "Util.h"
#include "WebExport.h"
#include "json.hpp"
#include <filesystem>

using namespace osteon;
namespace fs = std::filesystem;

static std::string repoPath(const std::string& rel) {
    return normalizePath((fs::path(__FILE__).parent_path().parent_path().parent_path() / rel).string());
}

static size_t count(const std::string& s, const std::string& what) {
    size_t n = 0;
    for (size_t p = 0; (p = s.find(what, p)) != std::string::npos; p += what.size()) n++;
    return n;
}

static std::vector<uint8_t> base64Decode(const std::string& s) {
    std::vector<uint8_t> out;
    uint32_t acc = 0;
    int bits = 0;
    for (char c : s) {
        int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (v < 0) continue;
        acc = acc << 6 | v;
        bits += 6;
        if (bits >= 8) { bits -= 8; out.push_back((uint8_t)(acc >> bits)); }
    }
    return out;
}

TEST(web_export_joins_modules_into_one_script) {
    std::string js = modulesToScript({"export const A = 1;\nexport class B {}\n", "import { A, B } from \"./a.js\";\r\nexport function f() { return \"</script>\" + A; }\n"});
    CHECK(js.find("import") == std::string::npos);
    CHECK(js.find("export") == std::string::npos);
    CHECK(js.find("const A = 1;") != std::string::npos && js.find("class B {}") != std::string::npos && js.find("function f()") != std::string::npos);
    CHECK(js.find("</script") == std::string::npos && js.find("<\\/script>") != std::string::npos); // cannot end the inline script early
}

TEST(web_export_base64) {
    const uint8_t man[] = {'M', 'a', 'n'};
    CHECK(base64Encode(man, 3) == "TWFu");
    CHECK(base64Encode(man, 2) == "TWE=");
    CHECK(base64Encode(man, 1) == "TQ==");
    CHECK(base64Encode(man, 0).empty());
}

TEST(web_export_writes_a_self_contained_page_with_every_image) {
    std::string rig = repoPath("runtimes/tests/picture_rig/rig.json"), runtimeA, runtimeB;
    CHECK(readTextFile(repoPath("runtimes/web/osteon.js"), runtimeA) && readTextFile(repoPath("runtimes/web/osteon-webgl.js"), runtimeB));
    Document doc;
    std::string err;
    CHECK(doc.openFile(rig, err));
    doc.keepRecent = false;
    fs::path dir = fs::temp_directory_path() / "osteon_web_export_test";
    fs::create_directories(dir);
    std::string out = normalizePath((dir / "rig page.html").string());
    WebPageOptions o;
    o.title = "Rig <test>";
    o.animation = "wave";
    o.controls = false;
    std::vector<std::string> warnings;
    CHECK(doc.exportWebPage(out, o, {runtimeA, runtimeB}, err, &warnings));
    CHECK(warnings.empty());
    std::string page;
    CHECK(readTextFile(out, page));
    CHECK(page.rfind("<!DOCTYPE html>", 0) == 0);
    CHECK(page.find("<title>Rig &lt;test&gt;</title>") != std::string::npos);
    CHECK(count(page, "</script>") == 2);                 // the data block and the runtime, nothing closes them early
    CHECK(page.find("class MeshBuilder") != std::string::npos && page.find("class Player") != std::string::npos);
    CHECK(page.find("\nexport ") == std::string::npos && page.find("\nimport ") == std::string::npos);
    CHECK(page.find("<body>") != std::string::npos);         // no controls: the character uses the whole page

    // The embedded data: skeleton, atlas, the page as a PNG, the options.
    const std::string open = "<script type=\"application/json\" id=\"osteon-data\">";
    size_t a = page.find(open) + open.size(), b = page.find("</script>", a);
    nlohmann::json data = nlohmann::json::parse(page.substr(a, b - a));
    CHECK(data["options"]["animation"] == "wave" && data["options"]["controls"] == false && data["options"]["loop"] == true);
    CHECK(data["skeleton"]["bones"].size() == doc.data.bones.size());
    CHECK(data["skeleton"]["animations"].contains("wave"));
    std::vector<AtlasPage> pages;
    std::vector<AtlasRegion> regions;
    CHECK(parseAtlas(data["atlas"].get<std::string>(), pages, regions));
    CHECK(pages.size() == 1 && regions.size() == 7);      // every image in picture_rig/images, each once
    std::string url = data["images"][pages[0].file].get<std::string>();
    CHECK(url.rfind("data:image/png;base64,", 0) == 0);
    std::vector<uint8_t> png = base64Decode(url.substr(22)), px;
    int pw = 0, ph = 0;
    CHECK(decodeImageMemory(png.data(), png.size(), pw, ph, px));
    CHECK(pw == pages[0].w && ph == pages[0].h);
    for (const AtlasRegion& r : regions) { // each region holds exactly its image file
        int w = 0, h = 0, iw = 0, ih = 0;
        std::vector<uint8_t> cut = extractAtlasRegion(px.data(), pw, ph, r, w, h), orig;
        CHECK(loadImageFile(repoPath("runtimes/tests/picture_rig/images/" + r.name + ".png"), iw, ih, orig));
        CHECK(w == iw && h == ih && cut == orig);
    }

    // With controls the bar gets its own strip at the bottom.
    o.controls = true;
    CHECK(doc.exportWebPage(out, o, {runtimeA, runtimeB}, err));
    CHECK(readTextFile(out, page) && page.find("<body class=\"controls\">") != std::string::npos && page.find("id=\"bar\"") != std::string::npos);
}

TEST(web_export_without_images_fails_with_a_reason) {
    Document doc;
    doc.newProject();
    doc.keepRecent = false;
    std::string err;
    CHECK(!doc.exportWebPage(normalizePath((fs::temp_directory_path() / "osteon_web_none.html").string()), WebPageOptions(), {"", ""}, err));
    CHECK(!err.empty());
}
