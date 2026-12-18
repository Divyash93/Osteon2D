#include "Hitboxes.h"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace osteon {

const char* boxKindPrefix(BoxKind k) {
    switch (k) {
    case BoxKind::Hit: return "hit_";
    case BoxKind::Hurt: return "hurt_";
    case BoxKind::Push: return "push_";
    default: return "";
    }
}

const char* boxKindLabel(BoxKind k) {
    switch (k) {
    case BoxKind::Hit: return "Hitbox";
    case BoxKind::Hurt: return "Hurtbox";
    case BoxKind::Push: return "Pushbox";
    default: return "Box";
    }
}

Color boxKindColor(BoxKind k) {
    switch (k) {
    case BoxKind::Hit: return Color(1, 0.2f, 0.2f, 1);   // ff3333ff
    case BoxKind::Hurt: return Color(0.2f, 0.6f, 1, 1);  // 3399ffff
    case BoxKind::Push: return Color(1, 0.8f, 0.2f, 1);  // ffcc33ff
    default: return Color(0.38f, 0.94f, 0, 1);
    }
}

static bool startsWithNoCase(const std::string& s, const std::string& prefix) {
    if (prefix.size() > s.size()) return false;
    for (size_t i = 0; i < prefix.size(); i++)
        if (std::tolower((unsigned char)s[i]) != std::tolower((unsigned char)prefix[i])) return false;
    return true;
}

BoxKind boxKindFromName(const std::string& name) {
    for (BoxKind k : {BoxKind::Hit, BoxKind::Hurt, BoxKind::Push})
        if (startsWithNoCase(name, boxKindPrefix(k))) return k;
    return BoxKind::None;
}

BoxKind boxKindOf(const std::string& attachmentName, const std::string& slotName) {
    BoxKind k = boxKindFromName(attachmentName);
    return k != BoxKind::None ? k : boxKindFromName(slotName);
}

std::vector<WorldBox> activeBoxes(const Skeleton& sk, const std::string& prefix) {
    std::vector<WorldBox> out;
    if (!sk.data) return out;
    for (const Slot& slot : sk.slots) {
        if (slot.attachment.empty() || slot.bone < 0 || slot.bone >= (int)sk.bones.size() || !sk.bones[slot.bone].active) continue;
        const Attachment* a = sk.attachmentFor(slot);
        if (!a || a->type != AttachmentType::BoundingBox) continue;
        const std::string& slotName = sk.data->slots[slot.index].name;
        if (!prefix.empty() && !startsWithNoCase(a->name, prefix) && !startsWithNoCase(slotName, prefix)) continue;
        WorldBox b;
        b.name = a->name;
        b.slot = slot.index;
        b.kind = boxKindOf(a->name, slotName);
        if (!sk.worldVertices(slot, *a, b.polygon) || b.polygon.size() < 6) continue;
        out.push_back(std::move(b));
    }
    return out;
}

// Projects a polygon on the axis (ax, ay): its min and max.
static void project(const std::vector<float>& p, float ax, float ay, float& mn, float& mx) {
    mn = mx = p[0] * ax + p[1] * ay;
    for (size_t i = 2; i + 1 < p.size(); i += 2) {
        float d = p[i] * ax + p[i + 1] * ay;
        mn = std::min(mn, d); mx = std::max(mx, d);
    }
}

// True when an edge normal of `p` separates the two polygons.
static bool separatedBy(const std::vector<float>& p, const std::vector<float>& a, const std::vector<float>& b) {
    size_t n = p.size() / 2;
    for (size_t i = 0; i < n; i++) {
        size_t j = (i + 1) % n;
        float ex = p[j * 2] - p[i * 2], ey = p[j * 2 + 1] - p[i * 2 + 1];
        float ax = -ey, ay = ex;
        if (ax == 0 && ay == 0) continue;
        float amn, amx, bmn, bmx;
        project(a, ax, ay, amn, amx);
        project(b, ax, ay, bmn, bmx);
        if (amx < bmn || bmx < amn) return true;
    }
    return false;
}

bool polygonsOverlap(const std::vector<float>& a, const std::vector<float>& b) {
    if (a.size() < 6 || b.size() < 6) return false;
    return !separatedBy(a, a, b) && !separatedBy(b, a, b);
}

} // namespace osteon
