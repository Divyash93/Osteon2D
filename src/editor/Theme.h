// Osteon's colour system. Every surface, border, text and control state in the editor comes from here, so a new panel or
// control only picks a role and stays consistent. Greys lean slightly blue and step evenly; one accent blue marks what is
// selected, active or focused. Colours that carry a meaning (bones, kinds of keys, warnings) stay with the code that draws them.
// The k... values are the Dark theme. toLight() gives the Light theme's partner of each; custom-drawn colours use it through uiG() (Icons.h).
#pragma once
#include "imgui.h"

namespace osteon::theme {

constexpr ImU32 hex(unsigned rgb, unsigned a = 255) { return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, a); }
inline ImVec4 vec(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

// Surfaces
constexpr unsigned kAppBg = 0x1C1D20;     // main application background, canvases behind panels (docking gaps, timeline grid)
constexpr unsigned kPanel = 0x26282C;     // every panel, toolbar, menu bar and popup
constexpr unsigned kField = 0x1F2024;     // input fields, text boxes, sliders' tracks
constexpr unsigned kRaised = 0x303238;    // buttons, tiles and cards
// Lines
constexpr unsigned kBorder = 0x34363C;    // panel borders and component strokes
constexpr unsigned kEdge = 0x151618;      // the thin dark line around docked panels and windows
constexpr unsigned kStroke = 0x3E4148;    // button outlines
constexpr unsigned kDivider = 0x2D2F34;   // subtle dividers between rows
constexpr unsigned kTick = 0x5A5E68;      // ruler ticks and other fine marks
// Text
constexpr unsigned kText = 0xE9EAED;      // primary
constexpr unsigned kTextSecondary = 0xA8ACB4;
constexpr unsigned kTextDisabled = 0x6C7079;
// Control states
constexpr unsigned kFieldHover = 0x24262A; // an input field under the pointer
constexpr unsigned kHover = 0x393C43;
constexpr unsigned kPressed = 0x222428;
constexpr unsigned kTabHover = 0x2E3035;
constexpr unsigned kRowHover = 0x2F3136;   // list / tree row under the pointer
// The accent
constexpr unsigned kSelectedBg = 0x2F69E0; // active / selected, with white text on it
constexpr unsigned kSelectedHi = 0x4A82F2; // the same under the pointer
constexpr unsigned kAccentSoft = 0x68A0FF; // thin lines and text in the accent colour (playhead, selection boxes, titles)
constexpr unsigned kDanger = 0xEC6464;     // delete and remove

// Corners, before the UI scale: rows and small marks, buttons and fields, windows and cards.
constexpr float kRoundS = 4, kRoundM = 6, kRoundL = 10;

// The viewport's checkerboard.
constexpr unsigned kCanvasA = 0x393B40, kCanvasB = 0x3E4045;
constexpr unsigned kCanvasLightA = 0xBCBFC5, kCanvasLightB = 0xC8CBD1;

struct LightPair { unsigned dark, light; };
constexpr LightPair kLight[] = {
    {kAppBg, 0xD3D6DC}, {kPanel, 0xF1F2F5}, {kField, 0xE0E3E8}, {kRaised, 0xE1E4EA}, {kBorder, 0xC3C7CF}, {kEdge, 0x9A9FA9}, {kStroke, 0xBCC1CA},
    {kDivider, 0xC9CDD4}, {kTick, 0x8A8F9A}, {kText, 0x1B1C20}, {kTextSecondary, 0x565B65}, {kTextDisabled, 0x8A8F99}, {kFieldHover, 0xD8DBE2}, {kHover, 0xD0D5DE},
    {kPressed, 0xC4CAD5}, {kTabHover, 0xE6E8ED}, {kRowHover, 0xDFE4EE}, {kAccentSoft, kSelectedBg}, {kDanger, 0xC93A3A}};

/** The Light theme's partner of a palette colour (0xRRGGBB); 0xFFFFFFFF when it is not one of the roles that change. */
constexpr unsigned toLight(unsigned rgb) {
    for (const LightPair& p : kLight) if (p.dark == rgb) return p.light;
    return 0xFFFFFFFFu;
}

} // namespace osteon::theme
