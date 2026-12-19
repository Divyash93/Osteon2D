#include "HitboxOps.h"
#include "RigTemplates.h"
#include <algorithm>
#include <cmath>

namespace osteon {

int addBoxOnBone(Document& doc, int bone, BoxKind kind) {
    SkeletonData& d = doc.data;
    if (bone < 0 || bone >= (int)d.bones.size()) return -1;
    doc.updatePose(); // the images' current placement, before the new slot changes the skeleton's shape
    // The extent of the images on the bone, in the bone's space.
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    if (bone < (int)doc.sk.bones.size()) {
        const Bone& b = doc.sk.bones[bone];
        std::vector<float> v;
        auto grow = [&](size_t i) {
            Vec2 l = b.worldToLocal({v[i * 2], v[i * 2 + 1]});
            x0 = std::min(x0, l.x); x1 = std::max(x1, l.x);
            y0 = std::min(y0, l.y); y1 = std::max(y1, l.y);
        };
        // Weighted meshes, on any slot: the part that mostly follows this bone. Then the images on the bone's own slots.
        for (const bool weighted : {true, false}) {
            for (const Slot& s : doc.sk.slots) {
                if (!weighted && s.bone != bone) continue;
                const Attachment* a = doc.sk.attachmentFor(s);
                if (!a || !(a->type == AttachmentType::Region || a->type == AttachmentType::Mesh || a->type == AttachmentType::LinkedMesh)) continue;
                const Attachment* g = a->type == AttachmentType::LinkedMesh ? d.findAttachment(d.findSkin(a->parentSkin), (int)(&s - doc.sk.slots.data()), a->parentMesh) : a;
                if (weighted != (g && g->isWeighted()) && (weighted || x1 > x0)) continue;
                if (!doc.sk.worldVertices(s, *a, v)) continue;
                std::vector<float> share;
                if (weighted) share = vertexWeightsFor(*g, {bone}, s.bone);
                for (size_t i = 0; i * 2 + 1 < v.size(); i++)
                    if (!weighted || (i < share.size() && share[i] >= 0.5f)) grow(i);
            }
        }
    }
    if (!(x1 - x0 > 0.5f && y1 - y0 > 0.5f)) { // no images: along the bone, or a square on a bone without length
        float len = d.bones[bone].length;
        if (len > 1) { float h = std::max(len * 0.2f, 8.0f); x0 = 0; x1 = len; y0 = -h; y1 = h; }
        else { x0 = y0 = -25; x1 = y1 = 25; }
    }

    doc.checkpoint(std::string("New ") + boxKindLabel(kind));
    int si = doc.createSlot(bone, boxKindPrefix(kind) + d.bones[bone].name);
    Attachment a;
    a.type = AttachmentType::BoundingBox;
    a.name = d.slots[si].name; // carries the prefix: the slot name is unique, so is the attachment name on it
    a.color = boxKindColor(kind);
    a.vertices = {x0, y0, x0, y1, x1, y1, x1, y0};
    a.worldVerticesLength = 8;
    Skin& target = doc.skin >= 0 && doc.skin < (int)d.skins.size() ? d.skins[doc.skin] : d.defaultSkin();
    target.set(si, a);
    d.slots[si].attachment = a.name;
    doc.selection = {{SelType::Attachment, si, a.name}};
    doc.dirty = true;
    return si;
}

static int frameOf(float t, float fps) { return (int)std::lround(t * fps); }

bool setBoxActiveFrames(Document& doc, int si, const std::string& att, int first, int last) {
    Animation* anim = doc.currentAnimation();
    if (!anim || si < 0 || si >= (int)doc.data.slots.size() || att.empty()) return false;
    const float fps = doc.data.fps > 0 ? doc.data.fps : 30;
    first = std::max(0, first);
    last = std::max(first, last);
    const int endFrame = frameOf(anim->duration(), fps);
    doc.checkpoint("Active frames");
    Timeline& tl = anim->get(TimelineType::Attachment, si);
    const float eps = 0.25f / fps;
    const float tOn = first / fps, tOff = (last + 1) / fps;
    std::erase_if(tl.keys, [&](const Key& k) { return k.time > tOn - eps && k.time < tOff + eps; });
    const bool earlierKey = std::any_of(tl.keys.begin(), tl.keys.end(), [&](const Key& k) { return k.time < tOn - eps; });
    if (first > 0 && !earlierKey) tl.setKey(0).str.clear();
    tl.setKey(tOn).str = att;
    if (endFrame <= 0 || last + 1 <= endFrame) tl.setKey(tOff).str.clear();
    doc.dirty = true;
    return true;
}

bool boxActiveFrames(Document& doc, int si, const std::string& att, int& first, int& last) {
    Animation* anim = doc.currentAnimation();
    if (!anim) return false;
    const Timeline* tl = anim->find(TimelineType::Attachment, si);
    if (!tl) return false;
    const float fps = doc.data.fps > 0 ? doc.data.fps : 30;
    for (size_t i = 0; i < tl->keys.size(); i++) {
        if (tl->keys[i].str != att) continue;
        first = frameOf(tl->keys[i].time, fps);
        last = std::max(first, frameOf(anim->duration(), fps));
        for (size_t j = i + 1; j < tl->keys.size(); j++)
            if (tl->keys[j].str != att) { last = std::max(first, frameOf(tl->keys[j].time, fps) - 1); break; }
        return true;
    }
    return false;
}

} // namespace osteon
