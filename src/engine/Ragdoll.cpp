// The ragdoll simulation (Ragdoll.h). runtimes/web/osteon.js, runtimes/c/osteon.h, the Unity and the Godot runtime hold the
// same solver: change them together, and run runtimes/tests/check_runtimes.ps1.
#include "Ragdoll.h"
#include <algorithm>
#include <cmath>

namespace osteon {

namespace {

constexpr double kPi = 3.14159265358979323846, kRad = kPi / 180;
constexpr int kMaxSteps = 5;           // per update: a long pause does not turn into a long calculation
constexpr double kRestSeconds = 0.5;
constexpr double kLimitReturn = 6;     // radians per second: a pose outside the limits is eased back, not snapped
constexpr double kMuscle = 60;         // radians per second at strength 1
constexpr double kGrab = 120;          // how firmly the mouse holds

double wrap(double a) { return a - 2 * kPi * std::floor((a + kPi) / (2 * kPi)); }
// Start values are rounded, so languages that calculate with other precisions begin at the very same numbers.
double snapAngle(double v) { return std::floor(v * 1024 + 0.381966) / 1024; } // not 0.5: round numbers stay off the edge
double fine(double v, double g) { return std::floor(v * g + 0.381966) / g; }
double snapArea(double v) { return std::floor(v * 4096 + 0.381966) / 4096; }
double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

} // namespace

int RagdollData::find(const std::string& bone) const {
    for (size_t i = 0; i < bodies.size(); i++) if (bodies[i].bone == bone) return (int)i;
    return -1;
}

void Ragdoll::configure(const SkeletonData& data, const RagdollData& s) {
    std::vector<Part> old = std::move(parts);
    parts.clear();
    gravity = s.gravity; airDrag = std::max(0.0f, s.airDrag); jointDamping = std::max(0.0f, s.jointDamping);
    substeps = std::clamp(s.substeps, 1, 32);
    const int nb = (int)data.bones.size();
    for (int b = 0; b < nb; b++)
        for (const RagdollBodyData& bd : s.bodies)
            if (bd.bone == data.bones[b].name) { Part p; p.bone = b; p.set = bd; parts.push_back(p); break; }
    partOfBone.assign(nb, -1);
    boneNames.clear();
    for (const BoneData& b : data.bones) boneNames.push_back(b.name);
    for (int i = 0; i < (int)parts.size(); i++) partOfBone[parts[i].bone] = i;
    Skeleton setup(data);
    setup.updateWorldTransform(Physics::None);
    auto up = [&](int b) { return data.bones[b].parent; };
    unit = 0;
    for (int i = 0; i < (int)parts.size(); i++) {
        Part& p = parts[i];
        for (int b = up(p.bone); b >= 0 && p.parent < 0; b = up(b)) p.parent = partOfBone[b];
        const Bone& b = setup.bones[p.bone];
        const double angle = std::atan2((double)b.c, (double)b.a);
        if (p.parent >= 0) {
            const Bone& q = setup.bones[parts[p.parent].bone];
            p.ref = snapAngle(wrap(angle - std::atan2((double)q.c, (double)q.a)));
        }
        if (b.parent >= 0) {
            const Bone& q = setup.bones[b.parent];
            if (q.a * q.d - q.b * q.c < 0) p.sign = -1; // in a mirrored limb the angles count the other way
        }
        p.lo = snapAngle(std::min(p.set.minAngle, p.set.maxAngle) * kRad);
        p.hi = snapAngle(std::max(p.set.minAngle, p.set.maxAngle) * kRad);
        unit += std::max(p.set.length, p.set.width) * std::sqrt(std::fabs((double)b.a * b.d - (double)b.b * b.c));
    }
    unit = std::max(unit, 1e-3);
    // Start values are rounded, so languages that calculate with other precisions begin at the very same numbers. The grid is
    // finer than a pixel: 1/8 for a body whose parts are 1024 units long together.
    grid = std::pow(2.0, 13 - std::floor(std::log2(unit)));
    unit = snap(unit);
    // The bones between the parts belong to the part above them. Bones are listed parents first.
    for (int b = 0; b < nb; b++)
        if (partOfBone[b] < 0 && up(b) >= 0) partOfBone[b] = partOfBone[up(b)];

    bool same = old.size() == parts.size();
    for (size_t i = 0; same && i < parts.size(); i++) same = old[i].bone == parts[i].bone;
    points.clear();
    if (!on) return;
    if (!same) { on = false; return; }
    for (size_t i = 0; i < parts.size(); i++) {
        Part& p = parts[i];
        const Part& o = old[i];
        p.loose = o.loose;
        p.la = o.la; p.lb = o.lb; p.lc = o.lc; p.ld = o.ld; p.bx = o.bx; p.by = o.by; p.ta = o.ta;
        shape(p);
        const double cs = std::cos(o.a), sn = std::sin(o.a), dx = p.cx - o.cx, dy = p.cy - o.cy;
        p.a = o.a; p.oa = o.oa; p.va = o.va; p.vx = o.vx; p.vy = o.vy;
        p.x = o.x + cs * dx - sn * dy; p.y = o.y + sn * dx + cs * dy;
        // Where it was one step ago too: what is drawn lies between the two and must not jump.
        const double co = std::cos(o.oa), so = std::sin(o.oa);
        p.ox = o.ox + co * dx - so * dy; p.oy = o.oy + so * dx + co * dy;
    }
    for (Point& pt : points) pt.fresh = false;
    joints();
    wake();
}

// Mass, centre and round points of a part, from its settings and the bone's animated matrix.
void Ragdoll::shape(Part& p) {
    const RagdollBodyData& s = p.set;
    const double cs = std::cos(p.ta), sn = std::sin(p.ta);
    // Bone space to the part's frame: the bone's matrix without its turn.
    const double ma = cs * p.la + sn * p.lc, mb = cs * p.lb + sn * p.ld, mc = cs * p.lc - sn * p.la, md = cs * p.ld - sn * p.lb;
    const double s2 = snapArea(std::fabs(ma * md - mb * mc)), scale = std::sqrt(s2);
    p.cx = snap(ma * s.x + mb * s.y); p.cy = snap(mc * s.x + md * s.y);
    p.tx = p.bx + cs * p.cx - sn * p.cy; p.ty = p.by + sn * p.cx + cs * p.cy;
    const double len = std::max(1e-3, (double)std::fabs(s.length)), wid = std::max(1e-3, (double)std::fabs(s.width));
    const double mass = std::max(1e-3, (double)s.mass);
    const double inertia = s.shape == RagdollShape::Circle ? mass * wid * wid * s2 / 8 : mass * (len * len + wid * wid) * s2 / 12;
    p.im = p.loose ? 1 / mass : 0;
    p.ii = p.loose ? 1 / std::max(inertia, 1e-9) : 0;
    const double rc = std::cos(s.rotation * kRad), rs = std::sin(s.rotation * kRad);
    const int index = (int)(&p - parts.data());
    auto add = [&](double along, double across, double radius) {
        Point pt;
        const double lx = rc * along - rs * across, ly = rs * along + rc * across;
        pt.part = index;
        pt.x = snap(ma * lx + mb * ly); pt.y = snap(mc * lx + md * ly); pt.r = snap(radius * scale);
        points.push_back(pt);
    };
    if (s.shape == RagdollShape::Circle) add(0, 0, wid / 2);
    else if (s.shape == RagdollShape::Capsule) {
        const double r = std::min(wid, len) / 2, half = len / 2 - r;
        const int n = half < 1e-3 ? 1 : std::clamp(1 + (int)std::ceil(half / r - 1e-3), 2, 4);
        for (int k = 0; k < n; k++) add(n == 1 ? 0 : -half + 2 * half * k / (n - 1), 0, r);
    } else {
        for (int k = 0; k < 9; k++)
            if (k != 4) add((k % 3 - 1) * len / 2, (k / 3 - 1) * wid / 2, 0);
    }
}

// Where the animation has every part. Physics constraints do not run: they follow the pose that is shown.
void Ragdoll::readPose(Skeleton& sk) {
    std::vector<BoneOverride> shown;
    shown.swap(sk.overrides);
    sk.updateWorldTransform(Physics::None);
    shown.swap(sk.overrides);
    bool moved = false;
    for (Part& p : parts) {
        const Bone& b = sk.bones[p.bone];
        p.la = b.a / scX; p.lb = b.b / scX; p.lc = b.c / scY; p.ld = b.d / scY;
        toSim(b.worldX, b.worldY, p.bx, p.by);
        const double turn = wrap(std::atan2(p.lc, p.la) - p.ta);
        p.ta += turn;
        if (std::fabs(turn) > 1e-3) moved = true;
        const double cs = std::cos(p.ta), sn = std::sin(p.ta);
        p.tx = p.bx + cs * p.cx - sn * p.cy; p.ty = p.by + sn * p.cx + cs * p.cy;
    }
    if (moved) wake();
}

// Joint points, from the animated pose: the child's bone origin seen from both parts.
void Ragdoll::joints() {
    for (Part& p : parts) {
        if (p.parent < 0) continue;
        const Part& q = parts[p.parent];
        p.jx = -p.cx; p.jy = -p.cy;
        const double cs = std::cos(q.ta), sn = std::sin(q.ta), dx = p.bx - q.tx, dy = p.by - q.ty;
        p.kx = snap(cs * dx + sn * dy); p.ky = snap(cs * dy - sn * dx);
    }
}

// Reads the pose that is shown and makes it the state of every part that is not already simulated.
void Ragdoll::begin(Skeleton& sk) {
    scX = std::fabs(sk.scaleX) > 1e-6f ? sk.scaleX : 1; scY = std::fabs(sk.scaleY) > 1e-6f ? sk.scaleY : 1;
    offX = sk.x; offY = sk.y;
    const bool go = on && !frozen && mixWeight >= 1; // goes on where it is
    std::vector<double> ax(parts.size()), ay(parts.size()), aa(parts.size());
    for (size_t i = 0; i < parts.size(); i++) {
        const Bone& b = sk.bones[parts[i].bone];
        toSim(b.worldX, b.worldY, ax[i], ay[i]);
        aa[i] = std::atan2(b.c / scY, b.a / scX);
    }
    if (!on) for (Part& p : parts) p.loose = false;
    readPose(sk);
    points.clear();
    for (size_t i = 0; i < parts.size(); i++) {
        Part& p = parts[i];
        // Whole turns: the joint's angle starts inside its limits when it can.
        auto near = [&](double angle, double parentAngle) {
            const double middle = p.set.limited ? (p.lo + p.hi) / 2 : 0;
            return parentAngle + p.ref + p.sign * (middle + wrap(p.sign * (angle - parentAngle - p.ref) - middle));
        };
        if (!go) p.ta = p.parent < 0 ? wrap(p.ta) : near(p.ta, parts[p.parent].ta);
        shape(p);
        if (go && p.loose) continue;
        p.a = snapAngle(p.parent < 0 ? aa[i] : near(aa[i], parts[p.parent].a));
        const double cs = std::cos(p.a), sn = std::sin(p.a);
        p.x = snap(ax[i] + cs * p.cx - sn * p.cy); p.y = snap(ay[i] + sn * p.cx + cs * p.cy);
        p.ox = p.x; p.oy = p.y; p.oa = p.a;
        p.vx = p.vy = p.va = 0;
        p.slackLo = p.slackHi = 0;
        if (p.parent >= 0 && p.set.limited) {
            const double rel = p.sign * (p.a - parts[p.parent].a - p.ref);
            p.slackLo = std::max(0.0, p.lo - rel); p.slackHi = std::max(0.0, rel - p.hi);
        }
    }
    joints();
    if (!go) { clock = 0; whole = false; }
    on = true; frozen = false;
    hold = -1; mixRate = 0; mixWeight = 1; hitStrength = -1;
    wake();
}

void Ragdoll::loosen(int part, double vx, double vy) {
    Part& p = parts[part];
    if (p.loose) return;
    p.loose = true;
    p.vx += vx; p.vy += vy;
    const double wid = std::max(1e-3, (double)std::fabs(p.set.width)), len = std::max(1e-3, (double)std::fabs(p.set.length)), mass = std::max(1e-3, (double)p.set.mass);
    const double s2 = snapArea(std::fabs(p.la * p.ld - p.lb * p.lc));
    p.im = 1 / mass;
    p.ii = 1 / std::max(p.set.shape == RagdollShape::Circle ? mass * wid * wid * s2 / 8 : mass * (len * len + wid * wid) * s2 / 12, 1e-9);
}

void Ragdoll::start(Skeleton& sk, float vx, float vy) {
    if (parts.empty()) return;
    begin(sk);
    for (int i = 0; i < (int)parts.size(); i++) loosen(i, vx / scX, vy / scY);
    whole = true;
}

bool Ragdoll::startPart(Skeleton& sk, const std::string& bone) {
    const int i = bodyFor(bone);
    if (i < 0) return false;
    if (on && whole && !frozen && mixWeight >= 1) return true;
    begin(sk);
    for (int k = i; k < (int)parts.size(); k++) // parents come first
        if (k == i || (parts[k].parent >= 0 && parts[parts[k].parent].loose)) loosen(k, 0, 0);
    whole = parts[0].loose && std::all_of(parts.begin(), parts.end(), [](const Part& p) { return p.loose; });
    return true;
}

bool Ragdoll::hit(Skeleton& sk, const std::string& bone, float vx, float vy, float duration, float blend, float stiffness) {
    const int i = bodyFor(bone);
    if (i < 0) return false;
    const bool limp = on && !frozen && hitStrength < 0 && mixWeight >= 1;
    if (limp && parts[i].loose) { push(i, vx, vy); return true; }
    begin(sk);
    int top = i;
    while (parts[top].parent >= 0 && parts[parts[top].parent].parent >= 0) top = parts[top].parent;
    for (int k = 0; k < (int)parts.size(); k++) {
        const int up = parts[k].parent;
        if (up >= 0 && (k == top || up == top || parts[up].loose)) loosen(k, 0, 0);
    }
    for (int k = 0; k < (int)parts.size(); k++)
        if (k == i || (parts[i].parent < 0 && parts[k].parent == i)) push(k, vx, vy);
    hold = std::max(0.0f, duration); fade = std::max(0.0f, blend); hitStrength = clampd(stiffness, 0, 1);
    whole = false;
    return true;
}

void Ragdoll::getUp(float duration) {
    if (!on) return;
    const double t = clock / kStep;
    for (Part& p : parts) {
        p.x = p.ox + (p.x - p.ox) * t; p.y = p.oy + (p.y - p.oy) * t; p.a = p.oa + (p.a - p.oa) * t;
        p.ox = p.x; p.oy = p.y; p.oa = p.a; p.vx = p.vy = p.va = 0;
    }
    clock = 0;
    release();
    frozen = true;
    stop(duration);
}

void Ragdoll::stop(float duration) {
    if (!on) return;
    hold = -1;
    if (duration > 0) mixRate = 1 / (double)duration;
    else { on = false; release(); }
}

void Ragdoll::push(int body, float vx, float vy) {
    if (body < 0 || body >= (int)parts.size() || !parts[body].loose) return;
    parts[body].vx += vx / scX; parts[body].vy += vy / scY;
    wake();
}

void Ragdoll::pushAt(int body, float px, float py, float vx, float vy) {
    if (body < 0 || body >= (int)parts.size() || !parts[body].loose) return;
    Part& p = parts[body];
    double x, y;
    toSim(px, py, x, y);
    const double jx = vx / scX / p.im, jy = vy / scY / p.im;
    p.vx += jx * p.im; p.vy += jy * p.im;
    p.va += ((x - p.x) * jy - (y - p.y) * jx) * p.ii;
    wake();
}

void Ragdoll::grab(int body, float x, float y) {
    if (!on || body < 0 || body >= (int)parts.size() || !parts[body].loose) return;
    const Part& p = parts[body];
    double wx, wy;
    toSim(x, y, wx, wy);
    const double cs = std::cos(p.a), sn = std::sin(p.a), dx = wx - p.x, dy = wy - p.y;
    grabBody = body;
    grabX = snap(cs * dx + sn * dy); grabY = snap(cs * dy - sn * dx);
    grabTx = snap(wx); grabTy = snap(wy);
    wake();
}

void Ragdoll::moveGrab(float x, float y) {
    if (grabBody < 0) return;
    toSim(x, y, grabTx, grabTy);
    grabTx = snap(grabTx); grabTy = snap(grabTy);
    wake();
}

void Ragdoll::release() { grabBody = -1; wake(); }

void Ragdoll::translate(float dx, float dy) {
    const double x = dx / scX, y = dy / scY;
    for (Part& p : parts) { p.x -= x; p.y -= y; p.ox -= x; p.oy -= y; }
    if (dx != 0 || dy != 0) wake();
}

int Ragdoll::bodyFor(int bone) const { return bone >= 0 && bone < (int)partOfBone.size() ? partOfBone[bone] : -1; }

int Ragdoll::bodyFor(const std::string& bone) const {
    for (int b = 0; b < (int)boneNames.size(); b++) if (boneNames[b] == bone) return partOfBone[b];
    return -1;
}

void Ragdoll::bodyTransform(int body, float& x, float& y, float& degrees) const {
    const Part& p = parts[body];
    const double t = clock / kStep;
    x = (float)((p.ox + (p.x - p.ox) * t) * scX + offX);
    y = (float)((p.oy + (p.y - p.oy) * t) * scY + offY);
    const double a = p.oa + (p.a - p.oa) * t;
    degrees = (float)(std::atan2(std::sin(a) * scY, std::cos(a) * scX) / kRad);
}

int Ragdoll::bodyAt(float wx, float wy, float slop) const {
    double x, y;
    toSim(wx, wy, x, y);
    int best = -1;
    double bestAway = slop;
    for (int i = 0; i < (int)parts.size(); i++) {
        const Part& p = parts[i];
        const RagdollBodyData& s = p.set;
        // Into the bone's space, where the shape is simple.
        const double cs = std::cos(p.a - p.ta), sn = std::sin(p.a - p.ta), dx = x - p.x, dy = y - p.y;
        const double ux = cs * dx + sn * dy, uy = cs * dy - sn * dx, det = p.la * p.ld - p.lb * p.lc;
        if (std::fabs(det) < 1e-12) continue;
        const double bx = (p.ld * ux - p.lb * uy) / det, by = (p.la * uy - p.lc * ux) / det;
        const double rc = std::cos(s.rotation * kRad), rs = std::sin(s.rotation * kRad);
        const double px = std::fabs(rc * bx + rs * by), py = std::fabs(rc * by - rs * bx);
        const double len = std::fabs(s.length), wid = std::fabs(s.width);
        double away;
        if (s.shape == RagdollShape::Circle) away = std::hypot(px, py) - wid / 2;
        else if (s.shape == RagdollShape::Capsule) {
            const double r = std::min(wid, len) / 2;
            away = std::hypot(std::max(0.0, px - (len / 2 - r)), py) - r;
        } else away = std::max(px - len / 2, py - wid / 2);
        away = std::max(0.0, away * std::sqrt(std::fabs(det)));
        if (away <= bestAway) { bestAway = away; best = i; }
    }
    return best;
}

// ---- the solver ----

void Ragdoll::addPlane(Point& pt, double sep, double nx, double ny, double d) {
    if (pt.planes < 2) {
        pt.nx[pt.planes] = nx; pt.ny[pt.planes] = ny; pt.d[pt.planes] = d;
        pt.planes++;
    } else {
        // Two are enough (floor and wall): the farther one makes room.
        const Part& p = parts[pt.part];
        const double cs = std::cos(p.a), sn = std::sin(p.a), x = p.x + cs * pt.x - sn * pt.y, y = p.y + sn * pt.x + cs * pt.y;
        const double s0 = pt.nx[0] * x + pt.ny[0] * y - pt.d[0] - pt.r, s1 = pt.nx[1] * x + pt.ny[1] * y - pt.d[1] - pt.r;
        const int far = s0 > s1 ? 0 : 1;
        if (sep >= std::max(s0, s1)) return;
        pt.nx[far] = nx; pt.ny[far] = ny; pt.d[far] = d;
    }
}

// The surfaces near every point, once per step; the sub-steps work with these lines.
void Ragdoll::findPlanes() {
    const double grow = std::sqrt(std::fabs(scX * scY));
    for (Point& pt : points) {
        pt.planes = 0;
        const Part& p = parts[pt.part];
        if (!p.loose) continue;
        const double cs = std::cos(p.a), sn = std::sin(p.a);
        const double rx = cs * pt.x - sn * pt.y, ry = sn * pt.x + cs * pt.y;
        const double x = p.x + rx, y = p.y + ry, wx = x * scX + offX, wy = y * scY + offY;
        const double speed = std::hypot(p.vx - p.va * ry, p.vy + p.va * rx) + std::fabs(gravity * gravityScale) * kStep;
        const double reach = speed * kStep * 1.5 + 0.002 * unit;
        auto world = [&](double nx, double ny, double d) { // a line in world space, taken into the simulation's space
            double sx = nx * scX, sy = ny * scY, sd = d - nx * offX - ny * offY;
            const double l = std::hypot(sx, sy);
            if (l < 1e-12) return;
            sx /= l; sy /= l; sd /= l;
            const double sep = sx * x + sy * y - sd - pt.r;
            if (sep < reach) addPlane(pt, sep, sx, sy, sd);
        };
        for (const RagdollCollider& c : colliders) {
            if (c.type == RagdollCollider::Type::Ground) {
                const double l = std::hypot((double)c.nx, (double)c.ny);
                if (l > 1e-9) world(c.nx / l, c.ny / l, (c.nx * (double)c.x + c.ny * (double)c.y) / l);
            } else if (c.type == RagdollCollider::Type::Circle) {
                const double dx = wx - c.x, dy = wy - c.y, l = std::hypot(dx, dy);
                if (l > 1e-9) world(dx / l, dy / l, (dx * c.x + dy * c.y) / l + c.w);
            } else {
                const double bc = std::cos(c.angle * kRad), bs = std::sin(c.angle * kRad), dx = wx - c.x, dy = wy - c.y;
                const double lx = bc * dx + bs * dy, ly = bc * dy - bs * dx, hw = std::fabs(c.w) / 2, hh = std::fabs(c.h) / 2;
                double nx, ny, px, py; // normal and a point of the surface, in the box's space
                if (std::fabs(lx) < hw && std::fabs(ly) < hh) {
                    if (hw - std::fabs(lx) < hh - std::fabs(ly)) { nx = lx < 0 ? -1 : 1; ny = 0; px = nx * hw; py = ly; }
                    else { nx = 0; ny = ly < 0 ? -1 : 1; px = lx; py = ny * hh; }
                } else {
                    px = clampd(lx, -hw, hw); py = clampd(ly, -hh, hh);
                    nx = lx - px; ny = ly - py;
                    const double l = std::hypot(nx, ny);
                    if (l < 1e-9) { nx = 0; ny = 1; } else { nx /= l; ny /= l; }
                }
                const double gx = bc * nx - bs * ny, gy = bs * nx + bc * ny;
                world(gx, gy, gx * (c.x + bc * px - bs * py) + gy * (c.y + bs * px + bc * py));
            }
        }
        double nx, ny, d;
        if (collide && collide(pt.part, wx, wy, (pt.r + reach) * grow, nx, ny, d)) world(nx, ny, d);
        if (pt.fresh) {
            // What starts inside the ground comes out slowly instead of being shot out.
            pt.fresh = false;
            pt.slack = 0;
            for (int k = 0; k < pt.planes; k++) pt.slack = std::max(pt.slack, pt.d[k] + pt.r - pt.nx[k] * x - pt.ny[k] * y);
        }
        pt.slack = std::max(0.0, pt.slack - 0.2 * unit * kStep);
    }
}

void Ragdoll::substep(double h, double drag, double spin) {
    const double g = gravity * gravityScale * (hitStrength >= 0 ? 0 : 1), gx = g * gravityX / scX, gy = g * gravityY / scY;
    // Joints lose their swing.
    for (Part& p : parts) {
        if (p.parent < 0) continue;
        Part& q = parts[p.parent];
        const double w = p.ii + q.ii;
        if (w <= 0) continue;
        const double dv = (p.va - q.va) * p.damp / w;
        p.va -= dv * p.ii; q.va += dv * q.ii;
    }
    const double fastest = 12 * unit;
    for (Part& p : parts) {
        if (p.loose) {
            p.vx += gx * h; p.vy += gy * h;
            p.vx *= drag; p.vy *= drag; p.va *= spin;
            const double v = std::hypot(p.vx, p.vy);
            if (v > fastest) { p.vx *= fastest / v; p.vy *= fastest / v; }
            p.va = clampd(p.va, -60, 60);
        }
        p.sx = p.x; p.sy = p.y; p.sa = p.a;
        p.x += p.vx * h; p.y += p.vy * h; p.a += p.va * h;
    }
    if (grabBody >= 0) {
        Part& p = parts[grabBody];
        const double cs = std::cos(p.a), sn = std::sin(p.a), rx = cs * grabX - sn * grabY, ry = sn * grabX + cs * grabY;
        const double k = 1 / (1 + 1 / (kGrab * h * kGrab * h)), dx = (grabTx - p.x - rx) * k, dy = (grabTy - p.y - ry) * k;
        const double a = p.im + p.ii * ry * ry, b = -p.ii * rx * ry, c = p.im + p.ii * rx * rx, det = a * c - b * b;
        const double lx = (c * dx - b * dy) / det, ly = (a * dy - b * dx) / det;
        p.x += p.im * lx; p.y += p.im * ly; p.a += p.ii * (rx * ly - ry * lx);
    }
    // The joints, from the body outward and back again: a pull at one end reaches the other in the same sub-step.
    const int count = (int)parts.size();
    for (int k = 0; k < 2 * count; k++) {
        Part& p = parts[k < count ? k : 2 * count - 1 - k];
        if (p.parent < 0) continue;
        Part& q = parts[p.parent];
        const double w = p.ii + q.ii, m = p.im + q.im;
        if (m <= 0) continue;
        if (p.pull > 0 && k < count) {
            const double e = wrap((p.a - q.a) - (p.ta - q.ta)) * p.pull / w;
            p.a -= e * p.ii; q.a += e * q.ii;
        }
        if (p.set.limited) {
            const double rel = p.sign * (p.a - q.a - p.ref), lo = p.lo - p.slackLo, hi = p.hi + p.slackHi;
            const double over = rel < lo ? rel - lo : rel > hi ? rel - hi : 0;
            if (over != 0) { const double e = p.sign * over / w; p.a -= e * p.ii; q.a += e * q.ii; }
        }
        const double pc = std::cos(p.a), ps = std::sin(p.a), qc = std::cos(q.a), qs = std::sin(q.a);
        const double rx = pc * p.jx - ps * p.jy, ry = ps * p.jx + pc * p.jy, ux = qc * p.kx - qs * p.ky, uy = qs * p.kx + qc * p.ky;
        const double dx = q.x + ux - p.x - rx, dy = q.y + uy - p.y - ry;
        const double a = m + p.ii * ry * ry + q.ii * uy * uy, b = -p.ii * rx * ry - q.ii * ux * uy, c = m + p.ii * rx * rx + q.ii * ux * ux;
        const double det = a * c - b * b, lx = (c * dx - b * dy) / det, ly = (a * dy - b * dx) / det;
        p.x += p.im * lx; p.y += p.im * ly; p.a += p.ii * (rx * ly - ry * lx);
        q.x -= q.im * lx; q.y -= q.im * ly; q.a -= q.ii * (ux * ly - uy * lx);
    }
    // Surfaces: push out, and hold still what friction can hold.
    for (Point& pt : points) {
        pt.hit[0] = pt.hit[1] = false;
        for (int k = 0; k < pt.planes; k++) {
            Part& p = parts[pt.part];
            const double cs = std::cos(p.a), sn = std::sin(p.a), nx = pt.nx[k], ny = pt.ny[k];
            const double cx = cs * pt.x - sn * pt.y - nx * pt.r, cy = sn * pt.x + cs * pt.y - ny * pt.r; // the touching point, from the centre
            const double depth = nx * (p.x + cx) + ny * (p.y + cy) - pt.d[k] + pt.slack;
            if (depth >= 0) continue;
            pt.hit[k] = true;
            pt.cx[k] = cx; pt.cy[k] = cy;
            pt.vn[k] = nx * (p.vx - p.va * cy) + ny * (p.vy + p.va * cx);
            const double rn = cx * ny - cy * nx, push = -depth / (p.im + p.ii * rn * rn);
            p.x += p.im * push * nx; p.y += p.im * push * ny; p.a += p.ii * rn * push;
            const double turn = p.sa - p.a, tc = std::cos(turn), ts = std::sin(turn); // the same point at the start of the sub-step
            const double wasX = p.sx + tc * cx - ts * cy, wasY = p.sy + ts * cx + tc * cy;
            const double slide = -ny * (p.x + cx - wasX) + nx * (p.y + cy - wasY), rt = cx * nx + cy * ny;
            const double most = std::max(0.0f, p.set.friction) * push, hold_ = clampd(-slide / (p.im + p.ii * rt * rt), -most, most);
            p.x -= p.im * hold_ * ny; p.y += p.im * hold_ * nx; p.a += p.ii * rt * hold_;
        }
    }
    for (Part& p : parts) {
        if (!p.loose) continue;
        p.vx = (p.x - p.sx) / h; p.vy = (p.y - p.sy) / h; p.va = (p.a - p.sa) / h;
    }
    // Bounce, and no speed left over from being pushed out.
    for (Point& pt : points)
        for (int k = 0; k < pt.planes; k++) {
            if (!pt.hit[k]) continue;
            Part& p = parts[pt.part];
            const double nx = pt.nx[k], ny = pt.ny[k], cx = pt.cx[k], cy = pt.cy[k];
            const double vn = nx * (p.vx - p.va * cy) + ny * (p.vy + p.va * cx), rn = cx * ny - cy * nx;
            const double want = pt.vn[k] < -0.1 * unit ? -clampd(p.set.bounce, 0, 1) * pt.vn[k] : 0;
            const double j = (want - vn) / (p.im + p.ii * rn * rn);
            p.vx += p.im * j * nx; p.vy += p.im * j * ny; p.va += p.ii * rn * j;
        }
}

void Ragdoll::step() {
    for (Part& p : parts) { p.ox = p.x; p.oy = p.y; p.oa = p.a; }
    if (asleep) return;
    findPlanes();
    const double h = kStep / substeps;
    for (Part& p : parts) {
        const double s = clampd(hitStrength >= 0 ? hitStrength : strength >= 0 ? strength : p.set.strength, 0, 1) * kMuscle;
        p.pull = s > 0 ? 1 / (1 + 1 / (s * h * s * h)) : 0;
        p.damp = 1 - std::exp(-(jointDamping + 1.4 * s) * h);
        p.slackLo = std::max(0.0, p.slackLo - kLimitReturn * kStep);
        p.slackHi = std::max(0.0, p.slackHi - kLimitReturn * kStep);
    }
    // A body that touches something and hardly moves comes to rest soon, instead of an arm that swings on for half a minute.
    const double thick = airDrag + clampd((settle - 0.3) * 4, 0, 6), drag = std::exp(-thick * h), spin = std::exp(-(thick + 0.5) * h);
    for (int i = 0; i < substeps; i++) substep(h, drag, spin);
    // Rounded far below what can be seen: languages whose sin and cos differ in the last digit stay together for good.
    for (Part& p : parts) {
        if (!p.loose) continue;
        p.x = fine(p.x, 65536); p.y = fine(p.y, 65536); p.a = fine(p.a, 67108864);
        p.vx = fine(p.vx, 4096); p.vy = fine(p.vy, 4096); p.va = fine(p.va, 65536);
    }
    bool calm = whole && grabBody < 0, slow = false;
    for (const Point& pt : points) slow = slow || pt.planes > 0;
    slow = slow && calm;
    for (const Part& p : parts) slow = slow && std::hypot(p.vx, p.vy) < 0.15 * unit;
    settle = slow ? settle + kStep : 0;
    for (const Part& p : parts) calm = calm && std::hypot(p.vx, p.vy) < 0.02 * unit && std::fabs(p.va) < 0.3;
    restTime = calm ? restTime + kStep : 0;
    if (restTime >= kRestSeconds) {
        asleep = true;
        for (Part& p : parts) p.vx = p.vy = p.va = 0;
    }
}

// Hands the parts to the skeleton: a loose part gets its angle, and its place when nothing carries it.
void Ragdoll::write(Skeleton& sk) {
    sk.overrides.assign(sk.bones.size(), BoneOverride());
    const double t = clock / kStep, w = mixWeight;
    for (Part& p : parts) {
        if (!p.loose) { p.fa = p.ta; continue; }
        const double a = p.oa + (p.a - p.oa) * t;
        if (p.parent < 0) p.fa = p.ta + wrap(a - p.ta) * (w < 1 ? w : 1);
        else {
            const Part& q = parts[p.parent];
            const double qa = q.loose ? q.oa + (q.a - q.oa) * t : q.ta, animated = p.ta - q.ta;
            p.fa = q.fa + animated + wrap(a - qa - animated) * w;
        }
        BoneOverride& o = sk.overrides[p.bone];
        const double turn = p.fa - p.ta, cs = std::cos(turn), sn = std::sin(turn);
        o.on = true;
        o.a = (float)((cs * p.la - sn * p.lc) * scX); o.b = (float)((cs * p.lb - sn * p.ld) * scX);
        o.c = (float)((sn * p.la + cs * p.lc) * scY); o.d = (float)((sn * p.lb + cs * p.ld) * scY);
        if (p.parent < 0) {
            const double ac = std::cos(a), as = std::sin(a);
            const double x = p.ox + (p.x - p.ox) * t - ac * p.cx + as * p.cy, y = p.oy + (p.y - p.oy) * t - as * p.cx - ac * p.cy;
            o.placed = true;
            o.x = (float)((p.bx + (x - p.bx) * w) * scX + offX); o.y = (float)((p.by + (y - p.by) * w) * scY + offY);
        }
    }
}

bool Ragdoll::limp() const {
    if (!on || !whole || frozen || mixRate > 0 || hold >= 0 || mixWeight < 1 || strength > 0) return false;
    if (strength < 0) for (const Part& p : parts) if (p.set.strength > 0) return false;
    return true;
}

void Ragdoll::update(Skeleton& sk, float delta) {
    if (!on) { sk.overrides.clear(); return; }
    scX = std::fabs(sk.scaleX) > 1e-6f ? sk.scaleX : 1; scY = std::fabs(sk.scaleY) > 1e-6f ? sk.scaleY : 1;
    offX = sk.x; offY = sk.y;
    if (strength != lastStrength || gravityScale != lastGravity) { lastStrength = strength; lastGravity = gravityScale; wake(); }
    // A body that is only limp needs no animated pose: half the work.
    if (!limp()) readPose(sk);
    if (!frozen) {
        clock += std::max(0.0f, delta);
        int n = (int)std::floor(clock / kStep + 1e-3);
        if (n > kMaxSteps) { n = kMaxSteps; clock = n * kStep; }
        clock = std::max(0.0, clock - n * kStep);
        if (n > 0) for (Part& p : parts) {
            if (p.loose) continue;
            p.vx = (p.tx - p.x) / (n * kStep); p.vy = (p.ty - p.y) / (n * kStep); p.va = (p.ta - p.a) / (n * kStep);
        }
        for (int i = 0; i < n; i++) step();
    }
    if (hold >= 0) {
        hold -= delta;
        if (hold < 0) { hold = -1; mixRate = fade > 0 ? 1 / fade : 1e9; }
    } else if (mixRate > 0) {
        mixWeight -= mixRate * delta;
        if (mixWeight <= 0) { on = false; sk.overrides.clear(); release(); return; }
    }
    write(sk);
}

} // namespace osteon
