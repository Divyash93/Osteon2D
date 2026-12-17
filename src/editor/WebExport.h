// File > Export > Web page: one self-contained .html file (web runtime, skeleton, atlas and images inside) that plays
// the animation in any browser, opened with a double click or put on a website.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace osteon {

struct WebPageOptions {
    std::string title = "Osteon2D animation";
    std::string animation;        // played first; empty = the first animation
    std::string skin;             // empty = the default skin
    bool loop = true;
    bool controls = true;         // animation / skin pickers and a play button
    bool transparent = false;     // transparent page (for <iframe> embedding) instead of `background`
    float background[3] = {0.11f, 0.114f, 0.129f};
};

/** Joins ES modules into one classic script: import lines are dropped and the export keywords removed. */
std::string modulesToScript(const std::vector<std::string>& modules);

std::string base64Encode(const uint8_t* data, size_t size);

/** The page. pages: atlas page file name -> PNG file bytes. runtimeScript: from modulesToScript. */
std::string buildWebPage(const std::string& runtimeScript, const std::string& skeletonJson, const std::string& atlasText,
                         const std::vector<std::pair<std::string, std::vector<uint8_t>>>& pages, const WebPageOptions& options);

} // namespace osteon
