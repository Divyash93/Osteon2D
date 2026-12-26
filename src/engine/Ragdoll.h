// Ragdoll: turns a posed skeleton into falling, swinging body parts, and back.
//
// Nothing here belongs to a game engine. The settings (RagdollData) name bones, so they survive changes to the rig, and are
// written as plain JSON (<name>.ragdoll.json next to the exported skeleton). The simulation (Ragdoll) is a small solver of
// its own: fixed steps of 1/60 second with a few sub-steps, position based, no random numbers and no engine physics. Every
// runtime (C#, GDScript, JavaScript, C) contains the same solver line by line, so a fall looks the same everywhere.
//
// How it works. Each body part is a capsule, box or circle fixed to a bone, joined to the nearest part above it at the bone's
// origin. A part is either loose (simulated) or follows the animation. In every update the animated pose is read, the loose
// parts are moved, and the result is handed to the skeleton as bone overrides; bones that are not body parts (fingers, hair,
// capes) keep their own animation and physics and hang from the parts. A weight blends between animation and simulation.
//
//     Ragdoll rag(data, settings);             // once
//     rag.start(sk);                           // the character goes limp
//     every frame: state.apply(sk); rag.update(sk, delta); sk.updateWorldTransform(Physics::Update);
//     rag.getUp(0.4f);                         // blend back into the animation
#pragma once
#include "Skeleton.h"
#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace osteon {

enum class RagdollShape { Capsule, Box, Circle };

/** One body part. The shape lies in the bone's own space: centre, turn, length along it and width across (a circle: width). */
struct RagdollBodyData {
    std::string bone;
    RagdollShape shape = RagdollShape::Capsule;
    float x = 0, y = 0, rotation = 0, length = 50, width = 20;
    float mass = 1;        // only the proportions between the parts matter
    float friction = 0.2f; // 0 = ice
    float bounce = 0.05f;  // 0..1
    float strength = 0;    // muscle: 0 limp .. 1 stiff, pulls the joint toward the animated pose
    bool limited = true;   // the joint only turns between min and max, degrees from the setup pose
    float minAngle = -45, maxAngle = 45;
    bool operator==(const RagdollBodyData&) const = default;
};

struct RagdollData {
    float gravity = 1000;     // units per second squared, down
    float airDrag = 0.1f;     // how fast movement dies in the air, per second
    float jointDamping = 3;   // how fast joints stop swinging, per second
    int substeps = 8;         // more = stiffer joints, slower
    std::vector<RagdollBodyData> bodies;
    bool empty() const { return bodies.empty(); }
    int find(const std::string& bone) const;
    bool operator==(const RagdollData&) const = default;
};

const char* ragdollShapeName(RagdollShape s); // "capsule", "box", "circle"
std::string writeRagdoll(const RagdollData& r, bool pretty = true);
/** Refuses bad data (`out` is left unchanged) and says why. */
bool readRagdoll(const std::string& json, RagdollData& out, std::string& error);
void scaleRagdoll(RagdollData& r, float scale);

/** Makes body parts, weights and joint limits for a rig: hips, torso, head, arms and legs when they are found, else the
 *  bigger bones. Hair, capes, control bones and details are left out. False with a reason when there is nothing to use. */
bool autoRagdoll(const SkeletonData& data, RagdollData& out, std::string& error);
/** A body part that fits what is drawn on `bone` in the setup pose. */
RagdollBodyData ragdollBodyFor(const SkeletonData& data, int bone);

/** Something solid, in the skeleton's world space. Ground: everything on the far side of the line through (x, y) that
 *  faces (nx, ny). Box: centre, size and turn. Circle: centre and radius (w). */
struct RagdollCollider {
    enum class Type { Ground, Box, Circle };
    Type type = Type::Ground;
    float x = 0, y = 0;
    float nx = 0, ny = 1;       // ground
    float w = 0, h = 0, angle = 0; // box; circle: w is the radius
};

class Ragdoll {
public:
    Ragdoll() = default;
    Ragdoll(const SkeletonData& data, const RagdollData& settings) { configure(data, settings); }

    /** Takes new settings. A running simulation goes on when the parts are the same. */
    void configure(const SkeletonData& data, const RagdollData& settings);

    // ---- solid things ----
    std::vector<RagdollCollider> colliders;
    /** Asks the game what is within `radius` of a point (world space): fill the surface facing it (normal and offset: nx * x + ny * y
     *  = d) and return true, or return false. Called once per point and step. */
    std::function<bool(int body, double x, double y, double radius, double& nx, double& ny, double& d)> collide;

    // ---- control ----
    /** Lets the whole body go limp from the pose `sk` shows, moving at (vx, vy) units per second. */
    void start(Skeleton& sk, float vx = 0, float vy = 0);
    /** Lets one part and everything below it go limp; the rest stays animated. Call it again for more parts. */
    bool startPart(Skeleton& sk, const std::string& bone);
    /** Hit reaction: knocks a part (and what is joined to it above the hips) with a speed, and lets it spring back into the
     *  animation. While the whole body is limp it is only the knock. */
    bool hit(Skeleton& sk, const std::string& bone, float vx, float vy, float duration = 0.25f, float blend = 0.35f, float stiffness = 0.3f);
    /** Freezes the fallen pose and blends it into the animation. */
    void getUp(float duration = 0.4f);
    /** Blends into the animation while the simulation goes on (0: at once). */
    void stop(float duration = 0);

    /** Changes a part's speed; with a point (world space) it also spins. */
    void push(int body, float vx, float vy);
    void pushAt(int body, float px, float py, float vx, float vy);
    void grab(int body, float x, float y);
    void moveGrab(float x, float y);
    void release();
    int grabbed() const { return grabBody; }

    /** Muscles of all parts: -1 = as set for each part, else 0 limp .. 1 stiff. */
    float strength = -1;
    float gravityScale = 1;
    float gravityX = 0, gravityY = -1; // which way is down, for a character that is turned

    /** The character moved by (dx, dy) in the world: keeps the parts where they are. */
    void translate(float dx, float dy);
    void wake() { asleep = false; restTime = settle = 0; }

    /** After the animation was applied and before the world transforms are computed. */
    void update(Skeleton& sk, float delta);

    // ---- what it does now ----
    bool active() const { return on; }
    /** The whole body is loose, not only a part of it. */
    bool full() const { return on && whole; }
    /** Only limp: the animation shows nowhere, so it can wait. */
    bool limp() const;
    /** Lies still (for half a second). */
    bool resting() const { return on && asleep; }
    float weight() const { return (float)mixWeight; }
    int bodyCount() const { return (int)parts.size(); }
    int bodyBone(int body) const { return parts[body].bone; }
    /** The part of a bone, or of the nearest bone above it that has one; -1 for none. */
    int bodyFor(int bone) const;
    int bodyFor(const std::string& bone) const;
    /** The part at a point (world space), or -1. The one listed last wins where they overlap. */
    int bodyAt(float x, float y, float slop = 0) const;
    bool bodyLoose(int body) const { return parts[body].loose; }
    /** Centre and turn (degrees) of a part, world space. */
    void bodyTransform(int body, float& x, float& y, float& degrees) const;

    static constexpr double kStep = 1.0 / 60;

private:
    struct Part {
        int bone = -1, parent = -1; // parent: the part it is joined to
        RagdollBodyData set;
        double ref = 0, sign = 1, lo = 0, hi = 0; // joint: angle in the setup pose; limits in radians, simulation side
        bool loose = false;
        double im = 0, ii = 0;     // inverse mass and inertia
        double cx = 0, cy = 0;     // centre from the bone's origin, in the part's frame
        double jx = 0, jy = 0;     // joint point from the centre, in this part's frame
        double kx = 0, ky = 0;     // joint point in the parent's frame
        double slackLo = 0, slackHi = 0;
        double x = 0, y = 0, a = 0, vx = 0, vy = 0, va = 0; // state
        double sx = 0, sy = 0, sa = 0;                      // at the start of the sub-step
        double ox = 0, oy = 0, oa = 0;                      // one step ago, for smooth drawing
        double tx = 0, ty = 0, ta = 0;                      // where the animation has it
        double la = 1, lb = 0, lc = 0, ld = 1, bx = 0, by = 0; // the bone's animated matrix
        double fa = 0;                                      // the angle shown
        double pull = 0, damp = 0;                          // muscle, per sub-step
    };
    struct Point {
        int part = 0;
        double x = 0, y = 0, r = 0;
        int planes = 0;
        double nx[2] = {}, ny[2] = {}, d[2] = {};
        double slack = 0;
        bool fresh = true;
        bool hit[2] = {};                    // touched in this sub-step, where, and how fast it came
        double cx[2] = {}, cy[2] = {}, vn[2] = {};
    };
    void readPose(Skeleton& sk);
    void shape(Part& p);
    void begin(Skeleton& sk);
    void loosen(int part, double vx, double vy);
    void joints();
    void findPlanes();
    void addPlane(Point& pt, double sep, double nx, double ny, double d);
    void step();
    void substep(double h, double drag, double spin);
    void write(Skeleton& sk);
    double snap(double v) const { return std::floor(v * grid + 0.381966) / grid; }
    void toSim(double wx, double wy, double& x, double& y) const { x = (wx - offX) / scX; y = (wy - offY) / scY; }

    std::vector<Part> parts;
    std::vector<Point> points;
    std::vector<std::string> boneNames;
    std::vector<int> partOfBone; // the nearest part at or above each bone
    double gravity = 0, airDrag = 0, jointDamping = 0, unit = 1, grid = 64;
    int substeps = 8;
    bool on = false, whole = false, asleep = false, frozen = false;
    double restTime = 0, settle = 0, clock = 0, mixWeight = 0, mixRate = 0, hold = -1, fade = 0, hitStrength = -1;
    double scX = 1, scY = 1, offX = 0, offY = 0;
    float lastStrength = -1, lastGravity = 1;
    int grabBody = -1;
    double grabX = 0, grabY = 0, grabTx = 0, grabTy = 0;
};

} // namespace osteon
