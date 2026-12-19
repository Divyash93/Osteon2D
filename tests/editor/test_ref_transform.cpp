// The transform box of a reference layer.
#include "../Test.h"
#include "RefTransform.h"

using namespace osteon;
using Layer = Document::ReferenceLayer;
using Kind = RefHandle::Kind;

static bool near2(float a, float b) { return std::fabs(a - b) < 0.02f; }
static bool same(Vec2 a, Vec2 b) { return near2(a.x, b.x) && near2(a.y, b.y); }

static Layer layer() { Layer r; r.x = 50; r.y = -20; r.scale = 0.5f; r.rotation = 30; return r; }
static const float W = 400, H = 200;

TEST(ref_corner_keeps_proportions_and_the_opposite_corner) {
    const Layer a = layer();
    const Vec2 from = refPoint(a, W, H, 1, 1), still = refPoint(a, W, H, -1, -1);
    const Vec2 to{still.x + (from.x - still.x) * 2, still.y + (from.y - still.y) * 2};
    const Layer b = dragReference(a, W, H, {Kind::Resize, 1, 1}, from, to, {}, 1);
    CHECK(near2(b.scale, 1.0f) && b.stretch == a.stretch && b.rotation == a.rotation);
    CHECK(same(refPoint(b, W, H, -1, -1), still));
    CHECK(same(refPoint(b, W, H, 1, 1), to));
}

TEST(ref_free_corner_and_sides_stretch) {
    const Layer a = layer();
    const Vec2 from = refPoint(a, W, H, -1, 1), still = refPoint(a, W, H, 1, -1), to{from.x - 37, from.y + 12};
    const Layer b = dragReference(a, W, H, {Kind::Resize, -1, 1}, from, to, {true, false}, 1);
    CHECK(same(refPoint(b, W, H, -1, 1), to) && same(refPoint(b, W, H, 1, -1), still)); // the free corner follows the mouse
    // The right side: only the width changes, the left side stays.
    const Vec2 f2 = refPoint(a, W, H, 1, 0), left = refPoint(a, W, H, -1, 0);
    const Layer c = dragReference(a, W, H, {Kind::Resize, 1, 0}, f2, {f2.x + 40, f2.y + 90}, {}, 1);
    CHECK(near2(H * c.scale * c.stretch, H * a.scale * a.stretch) && c.scale > a.scale);
    CHECK(same(refPoint(c, W, H, -1, 0), left));
    // Alt: the centre stays, the opposite side follows.
    const Layer d = dragReference(a, W, H, {Kind::Resize, 1, 0}, f2, {f2.x + 40, f2.y}, {false, true}, 1);
    CHECK(d.x == a.x && d.y == a.y && d.scale > c.scale - 1);
    CHECK(near2(W * d.scale - W * a.scale, 2 * 40 * std::cos(30 * 3.14159265f / 180)));
}

TEST(ref_box_never_turns_inside_out) {
    const Layer a = layer();
    for (int sx = -1; sx <= 1; sx++)
        for (int sy = -1; sy <= 1; sy++) {
            if (!sx && !sy) continue;
            for (bool shift : {false, true}) {
                const Vec2 from = refPoint(a, W, H, (float)sx, (float)sy), past = refPoint(a, W, H, -5.0f * sx, -5.0f * sy);
                const Layer b = dragReference(a, W, H, {Kind::Resize, sx, sy}, from, past, {shift, false}, 8);
                CHECK(W * b.scale >= 7.9f && H * b.scale * b.stretch >= 7.9f);
            }
        }
}

TEST(ref_move_and_rotate) {
    const Layer a = layer();
    const Layer m = dragReference(a, W, H, {Kind::Move}, {0, 0}, {7, -3}, {}, 1);
    CHECK(near2(m.x, 57) && near2(m.y, -23) && m.scale == a.scale);
    const Layer k = dragReference(a, W, H, {Kind::Move}, {0, 0}, {7, -3}, {true, false}, 1);
    CHECK(near2(k.x, 57) && k.y == a.y);
    const Layer q = dragReference(a, W, H, {Kind::Rotate}, {a.x + 10, a.y}, {a.x, a.y + 10}, {}, 1);
    CHECK(near2(q.rotation, 120) && q.x == a.x && q.y == a.y);
    const Layer s = dragReference(a, W, H, {Kind::Rotate}, {a.x + 10, a.y}, {a.x + 10, a.y + 2}, {true, false}, 1);
    CHECK(near2(std::remainder(s.rotation, 15.0f), 0));
}
