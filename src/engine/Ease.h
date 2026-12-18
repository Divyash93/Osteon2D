// Ease presets: named Bezier curves (time and value both 0..1 from one key to the next) applied to keys.
#pragma once
#include "Model.h"
#include <string>
#include <vector>

namespace osteon {

struct EasePreset {
    std::string name;
    float x1 = 1.0f / 3, y1 = 0, x2 = 2.0f / 3, y2 = 1; // the two handles; y may leave 0..1 to overshoot
};

/** The built-in presets: the usual in / out / in-out families (sine, quad, cubic, expo, back). */
const std::vector<EasePreset>& builtInEases();

/** The preset's value (0..1, or past it for overshoots) at time t (0..1). */
float easeValue(const EasePreset& e, float t);

/** Gives key `key` the preset's curve to the next key, for every value of the timeline. False when the key is the last
 *  one or the timeline has no curves (attachment, draw order, events). */
bool applyEase(Timeline& tl, int key, const EasePreset& e);

/** The curve from key `key` to the next one as a preset (from the value that changes most). False when it is not a
 *  Bezier curve or the values do not change. */
bool easeOfKey(const Timeline& tl, int key, EasePreset& out);

/** Saved presets as JSON text, and back (bad entries are skipped). */
std::string easePresetsToJson(const std::vector<EasePreset>& presets);
std::vector<EasePreset> easePresetsFromJson(const std::string& json);

} // namespace osteon
