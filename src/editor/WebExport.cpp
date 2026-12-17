#include "WebExport.h"
#include "Update.h"
#include "json.hpp"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace osteon {

std::string modulesToScript(const std::vector<std::string>& modules) {
    std::string out;
    for (const std::string& m : modules) {
        std::istringstream in(m);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("import ", 0) == 0) continue; // the modules are joined, so their imports are already in scope
            if (line.rfind("export ", 0) == 0) line.erase(0, 7);
            out += line;
            out += '\n';
        }
    }
    // "</script" would end the inline <script> element early; "<\/script" means the same inside JavaScript strings.
    for (size_t p = 0; (p = out.find("</", p)) != std::string::npos; p += 3) {
        std::string tag = out.substr(p + 2, 6);
        for (char& c : tag) c = (char)std::tolower((unsigned char)c);
        if (tag == "script") out.insert(p + 1, "\\");
    }
    return out;
}

std::string base64Encode(const uint8_t* data, size_t size) {
    static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((size + 2) / 3 * 4);
    for (size_t i = 0; i < size; i += 3) {
        const uint32_t n = (uint32_t)data[i] << 16 | (i + 1 < size ? (uint32_t)data[i + 1] << 8 : 0) | (i + 2 < size ? data[i + 2] : 0);
        out += k[n >> 18 & 63];
        out += k[n >> 12 & 63];
        out += i + 1 < size ? k[n >> 6 & 63] : '=';
        out += i + 2 < size ? k[n & 63] : '=';
    }
    return out;
}

namespace {

std::string escapeHtml(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
        case '&': o += "&amp;"; break;
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '"': o += "&quot;"; break;
        default: o += c;
        }
    }
    return o;
}

std::string cssColor(const float c[3]) {
    char b[16];
    auto v = [](float f) { return (int)std::lround(std::fmin(1.0f, std::fmax(0.0f, f)) * 255); };
    std::snprintf(b, sizeof b, "#%02x%02x%02x", v(c[0]), v(c[1]), v(c[2]));
    return b;
}

const char* kStyle = R"CSS(
html, body { margin: 0; height: 100%; overflow: hidden; font: 13px system-ui, "Segoe UI", sans-serif; color: #e6e6e6; }
canvas { position: fixed; inset: 0; width: 100%; height: 100%; display: block; }
body.controls canvas { bottom: 64px; height: auto; } /* the character stays above the controls bar */
#bar { position: fixed; left: 50%; bottom: 14px; transform: translateX(-50%); display: flex; gap: 8px; align-items: center;
       padding: 8px 10px; background: rgba(28, 29, 33, .85); border: 1px solid #34363d; border-radius: 10px; }
#bar[hidden], #bar [hidden] { display: none; }
#bar select, #bar button { background: #1f2025; color: #e6e6e6; border: 1px solid #34363d; border-radius: 6px; padding: 5px 8px; font: inherit; }
#bar select:hover { border-color: #2f81f7; }
#bar button { background: #2f81f7; border-color: #2f81f7; color: #fff; font-weight: 600; min-width: 64px; cursor: pointer; }
#bar a { color: #8b949e; font-size: 11px; text-decoration: none; margin-left: 4px; }
#bar a:hover { color: #2f81f7; }
#err { position: fixed; inset: 0; display: none; align-items: center; justify-content: center; padding: 24px; text-align: center; color: #ff6b6b; }
)CSS";

const char* kBody = R"HTML(<canvas id="osteon"></canvas>
<div id="bar" hidden>
  <select id="anim" title="Animation"></select>
  <select id="skin" title="Skin"></select>
  <button id="play">Pause</button>
  <a href="https://divyash93.github.io/Osteon2D/" target="_blank" rel="noopener">Made with Osteon2D</a>
</div>
<div id="err"></div>
)HTML";

// Runs after the runtime inside the same function: Player is in scope.
const char* kBoot = R"JS(
var data = JSON.parse(document.getElementById("osteon-data").textContent);
var o = data.options;
function fail(e) {
  var d = document.getElementById("err");
  d.textContent = "This animation cannot be shown: " + (e && e.message || e);
  d.style.display = "flex";
}
Player.fromData(document.getElementById("osteon"), data.skeleton, data.atlas, data.images,
    { animation: o.animation || undefined, skin: o.skin || undefined, loop: o.loop, background: "transparent" }).then(function (p) {
  window.osteonPlayer = p; // for scripts in the page: osteonPlayer.setAnimation("Run")
  if (!o.controls) return;
  var anim = document.getElementById("anim"), skin = document.getElementById("skin"), play = document.getElementById("play");
  function fill(sel, names, current) {
    names.forEach(function (n) { var e = document.createElement("option"); e.textContent = n; e.selected = n === current; sel.appendChild(e); });
    sel.hidden = names.length < 2;
  }
  fill(anim, p.animations, p.animation);
  fill(skin, p.skins, p.skins[p.skeleton.skin]);
  anim.onchange = function () { p.setAnimation(anim.value, o.loop); };
  skin.onchange = function () { p.setSkin(skin.value); };
  function toggle() { p.paused = !p.paused; play.textContent = p.paused ? "Play" : "Pause"; }
  play.onclick = toggle;
  window.addEventListener("keydown", function (e) { if (e.code === "Space") { e.preventDefault(); toggle(); } });
  setInterval(function () { if (p.animation && anim.value !== p.animation) anim.value = p.animation; }, 250);
  document.getElementById("bar").hidden = false;
}).catch(fail);
)JS";

} // namespace

std::string buildWebPage(const std::string& runtimeScript, const std::string& skeletonJson, const std::string& atlasText,
                         const std::vector<std::pair<std::string, std::vector<uint8_t>>>& pages, const WebPageOptions& options) {
    nlohmann::json data;
    data["skeleton"] = nlohmann::json::parse(skeletonJson);
    data["atlas"] = atlasText;
    data["images"] = nlohmann::json::object();
    for (const auto& [file, png] : pages) data["images"][file] = "data:image/png;base64," + base64Encode(png.data(), png.size());
    data["options"] = {{"animation", options.animation}, {"skin", options.skin}, {"loop", options.loop}, {"controls", options.controls}};
    std::string blob = data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    // Inside <script type="application/json">, "</" could close the element; "<\/" is the same string to JSON.
    for (size_t p = 0; (p = blob.find("</", p)) != std::string::npos; p += 3) blob.insert(p + 1, "\\");

    std::string page;
    page.reserve(blob.size() + runtimeScript.size() + 8192);
    page += "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n";
    page += "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n";
    page += std::string("<meta name=\"generator\" content=\"Osteon2D ") + kOsteonVersion + "\">\n";
    page += "<title>" + escapeHtml(options.title) + "</title>\n<style>";
    page += std::string("html, body { background: ") + (options.transparent ? "transparent" : cssColor(options.background)) + "; }";
    page += kStyle;
    page += std::string("</style>\n</head>\n<body") + (options.controls ? " class=\"controls\"" : "") + ">\n";
    page += kBody;
    page += "<script type=\"application/json\" id=\"osteon-data\">" + blob + "</script>\n";
    page += "<script>\n// Osteon2D web runtime (Osteon 2D Community License 1.0)\n(function () {\n\"use strict\";\n";
    page += runtimeScript;
    page += kBoot;
    page += "})();\n</script>\n</body>\n</html>\n";
    return page;
}

} // namespace osteon
