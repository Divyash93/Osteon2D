// Ragdoll: turns a posed skeleton into falling body parts and back. Engine independent.
// The same small solver as in the Osteon editor and every other runtime: fixed steps, no physics engine, the same fall everywhere.
using System;
using System.Collections.Generic;

namespace Osteon2D
{
    /// <summary>The ragdoll settings Osteon exports as name.ragdoll.json: body parts by bone name, their weights and joint limits.</summary>
    public class RagdollData
    {
        public class Body
        {
            public string bone = "", shape = "capsule"; // capsule, box, circle
            public float x, y, rotation, length = 50, width = 20;
            public float mass = 1, friction = 0.2f, bounce = 0.05f, strength;
            public bool limited = true;
            public float min = -45, max = 45;
        }
        public float gravity = 1000, airDrag = 0.1f, jointDamping = 3;
        public int substeps = 8;
        public readonly List<Body> bodies = new List<Body>();

        public static RagdollData FromJson(string json) { return FromObject(MiniJson.Obj(MiniJson.Parse(json))); }

        public static RagdollData FromObject(Dictionary<string, object> j)
        {
            object v;
            var list = j != null && j.TryGetValue("bodies", out v) ? MiniJson.Arr(v) : null;
            if (list == null) throw new FormatException("Not a ragdoll file");
            if (MiniJson.Int(j, "osteonRagdoll", 1) > 1) throw new NotSupportedException("This ragdoll was made by a newer Osteon2D; update the runtime");
            var r = new RagdollData();
            r.gravity = MiniJson.Num(j, "gravity", r.gravity); r.airDrag = MiniJson.Num(j, "airDrag", r.airDrag);
            r.jointDamping = MiniJson.Num(j, "jointDamping", r.jointDamping); r.substeps = MiniJson.Int(j, "substeps", r.substeps);
            foreach (var o in list)
            {
                var b = MiniJson.Obj(o);
                if (b == null) continue;
                r.bodies.Add(new Body
                {
                    bone = MiniJson.Str(b, "bone", ""), shape = MiniJson.Str(b, "shape", "capsule"), x = MiniJson.Num(b, "x", 0), y = MiniJson.Num(b, "y", 0),
                    rotation = MiniJson.Num(b, "rotation", 0), length = MiniJson.Num(b, "length", 50), width = MiniJson.Num(b, "width", 20), mass = MiniJson.Num(b, "mass", 1),
                    friction = MiniJson.Num(b, "friction", 0.2f), bounce = MiniJson.Num(b, "bounce", 0.05f), strength = MiniJson.Num(b, "strength", 0),
                    limited = MiniJson.Bool(b, "limited", true), min = MiniJson.Num(b, "min", -45), max = MiniJson.Num(b, "max", 45)
                });
            }
            return r;
        }
    }

    /// <summary>Something solid, in the skeleton's world space. Ground: everything on the far side of the line through (x, y) that
    /// faces (nx, ny). Box: centre, size and turn. Circle: centre and radius (w).</summary>
    public struct RagdollCollider
    {
        public enum Kind { Ground, Box, Circle }
        public Kind type;
        public float x, y, nx, ny, w, h, angle;
        public static RagdollCollider Ground(float x, float y, float nx = 0, float ny = 1) { return new RagdollCollider { type = Kind.Ground, x = x, y = y, nx = nx, ny = ny }; }
        public static RagdollCollider Box(float x, float y, float w, float h, float angle = 0) { return new RagdollCollider { type = Kind.Box, x = x, y = y, w = w, h = h, angle = angle }; }
        public static RagdollCollider Circle(float x, float y, float radius) { return new RagdollCollider { type = Kind.Circle, x = x, y = y, w = radius }; }
    }

    /// <summary>The surface within radius of a point (world space): normal and offset, nx * x + ny * y = d. False for none.</summary>
    public delegate bool RagdollCollide(int body, double x, double y, double radius, out double nx, out double ny, out double d);

    /// <summary>
    /// var rag = new Ragdoll(data, RagdollData.FromJson(text)); rag.colliders.Add(RagdollCollider.Ground(0, 0));
    /// rag.Start(skeleton) lets the character go limp. Every frame: skeleton.Update(dt); skeleton.SetToSetupPose();
    /// state.Apply(skeleton); rag.Update(skeleton, dt); skeleton.UpdateWorldTransform(). rag.GetUp() blends back into the animation.
    /// </summary>
    public class Ragdoll
    {
        const double Step = 1.0 / 60, RestSeconds = 0.5, LimitReturn = 6, Muscle = 60, Grip = 120, Rad = Math.PI / 180;
        const int MaxSteps = 5;

        class Part
        {
            public int bone, parent = -1;
            public RagdollData.Body set;
            public double refAngle, sign = 1, lo, hi; public bool loose; public double im, ii;
            public double cx, cy, jx, jy, kx, ky, slackLo, slackHi;
            public double x, y, a, vx, vy, va, sx, sy, sa, ox, oy, oa, tx, ty, ta;
            public double la = 1, lb, lc, ld = 1, bx, by, fa, pull, damp;
            public double shownX, shownY, shownA;
        }
        struct Plane { public double nx, ny, d, cx, cy, vn; public bool hit; }
        class Point { public int part, planes; public double x, y, r, slack; public bool fresh = true; public Plane p0, p1; }

        public readonly List<RagdollCollider> colliders = new List<RagdollCollider>();
        /// <summary>Asks the game what is near a round point. Called once per point and step.</summary>
        public RagdollCollide collide;
        /// <summary>Muscles of all parts: -1 as set for each part, else 0 limp .. 1 stiff.</summary>
        public float strength = -1;
        public float gravityScale = 1;
        /// <summary>Which way is down, for a character that is turned.</summary>
        public float gravityX = 0, gravityY = -1;

        Part[] parts = new Part[0];
        readonly List<Point> points = new List<Point>();
        BoneOverride[] shown;
        int[] partOfBone = new int[0];
        SkeletonData data;
        double gravity, airDrag, jointDamping, unit = 1, grid = 64;
        int substeps = 8;
        bool on, whole, asleep, frozen;
        double restTime, settle, clock, mixWeight, mixRate, hold = -1, fade, hitStrength = -1;
        double scX = 1, scY = 1, offX, offY;
        float lastStrength = -1, lastGravity = 1;
        int grabBody = -1;
        double grabX, grabY, grabTx, grabTy;

        public Ragdoll(SkeletonData data, RagdollData settings) { Configure(data, settings); }

        static double Wrap(double a) { return a - 2 * Math.PI * Math.Floor((a + Math.PI) / (2 * Math.PI)); }
        // Not 0.5: round numbers stay off the edge.
        static double SnapTo(double v, double g) { return Math.Floor(v * g + 0.381966) / g; }
        static double SnapAngle(double v) { return SnapTo(v, 1024); }
        static double SnapArea(double v) { return SnapTo(v, 4096); }
        double Snap(double v) { return SnapTo(v, grid); }
        static double Clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
        static double Hypot(double x, double y) { return Math.Sqrt(x * x + y * y); }

        /// <summary>Takes new settings (stops a running ragdoll).</summary>
        public void Configure(SkeletonData skeletonData, RagdollData s)
        {
            data = skeletonData; points.Clear(); on = false;
            gravity = s.gravity; airDrag = Math.Max(0, s.airDrag); jointDamping = Math.Max(0, s.jointDamping);
            substeps = Math.Max(1, Math.Min(32, s.substeps));
            int nb = data.bones.Count;
            partOfBone = new int[nb];
            shown = new BoneOverride[nb];
            var list = new List<Part>();
            for (int b = 0; b < nb; b++)
            {
                partOfBone[b] = -1;
                string name = data.bones[b].name;
                var set = s.bodies.Find(v => v.bone == name);
                if (set != null) { partOfBone[b] = list.Count; list.Add(new Part { bone = b, set = set }); }
            }
            parts = list.ToArray();
            var setup = new Skeleton(data);
            setup.UpdateWorldTransform(false);
            unit = 0;
            foreach (var p in parts)
            {
                for (int b2 = data.bones[p.bone].parent; b2 >= 0 && p.parent < 0; b2 = data.bones[b2].parent) p.parent = partOfBone[b2];
                var b = setup.bones[p.bone];
                if (p.parent >= 0)
                {
                    var q = setup.bones[parts[p.parent].bone];
                    p.refAngle = SnapAngle(Wrap(Math.Atan2(b.c, b.a) - Math.Atan2(q.c, q.a)));
                }
                if (b.parent >= 0)
                {
                    var q = setup.bones[b.parent];
                    if (q.a * q.d - q.b * q.c < 0) p.sign = -1; // in a mirrored limb the angles count the other way
                }
                p.lo = SnapAngle(Math.Min(p.set.min, p.set.max) * Rad);
                p.hi = SnapAngle(Math.Max(p.set.min, p.set.max) * Rad);
                unit += Math.Max(p.set.length, p.set.width) * Math.Sqrt(Math.Abs((double)b.a * b.d - (double)b.b * b.c));
            }
            unit = Math.Max(unit, 1e-3);
            // Start values are rounded, so languages that calculate with other precisions begin at the very same numbers.
            grid = Math.Pow(2, 13 - Math.Floor(Math.Log(unit, 2)));
            unit = Snap(unit);
            for (int b = 0; b < nb; b++) if (partOfBone[b] < 0 && data.bones[b].parent >= 0) partOfBone[b] = partOfBone[data.bones[b].parent];
        }

        static double Inertia(RagdollData.Body s, double mass, double s2)
        {
            double len = Math.Max(1e-3, Math.Abs(s.length)), wid = Math.Max(1e-3, Math.Abs(s.width));
            return Math.Max(s.shape == "circle" ? mass * wid * wid * s2 / 8 : mass * (len * len + wid * wid) * s2 / 12, 1e-9);
        }

        void AddPoint(int part, double along, double across, double radius, double rc, double rs, double ma, double mb, double mc, double md, double scale)
        {
            double lx = rc * along - rs * across, ly = rs * along + rc * across;
            points.Add(new Point { part = part, x = Snap(ma * lx + mb * ly), y = Snap(mc * lx + md * ly), r = Snap(radius * scale) });
        }

        // Mass, centre and round points of a part, from its settings and the bone's animated matrix.
        void Shape(int index)
        {
            var p = parts[index]; var s = p.set;
            double cs = Math.Cos(p.ta), sn = Math.Sin(p.ta);
            double ma = cs * p.la + sn * p.lc, mb = cs * p.lb + sn * p.ld, mc = cs * p.lc - sn * p.la, md = cs * p.ld - sn * p.lb;
            double s2 = SnapArea(Math.Abs(ma * md - mb * mc)), scale = Math.Sqrt(s2);
            p.cx = Snap(ma * s.x + mb * s.y); p.cy = Snap(mc * s.x + md * s.y);
            p.tx = p.bx + cs * p.cx - sn * p.cy; p.ty = p.by + sn * p.cx + cs * p.cy;
            double len = Math.Max(1e-3, Math.Abs(s.length)), wid = Math.Max(1e-3, Math.Abs(s.width)), mass = Math.Max(1e-3, s.mass);
            p.im = p.loose ? 1 / mass : 0;
            p.ii = p.loose ? 1 / Inertia(s, mass, s2) : 0;
            double rc = Math.Cos(s.rotation * Rad), rs = Math.Sin(s.rotation * Rad);
            if (s.shape == "circle") AddPoint(index, 0, 0, wid / 2, rc, rs, ma, mb, mc, md, scale);
            else if (s.shape == "box") { for (int k = 0; k < 9; k++) if (k != 4) AddPoint(index, (k % 3 - 1) * len / 2, (k / 3 - 1) * wid / 2, 0, rc, rs, ma, mb, mc, md, scale); }
            else
            {
                double r = Math.Min(wid, len) / 2, half = len / 2 - r;
                int n = half < 1e-3 ? 1 : (int)Clamp(1 + Math.Ceiling(half / r - 1e-3), 2, 4);
                for (int k = 0; k < n; k++) AddPoint(index, n == 1 ? 0 : -half + 2 * half * k / (n - 1), 0, r, rc, rs, ma, mb, mc, md, scale);
            }
        }

        // Where the animation has every part. Physics constraints do not run: they follow the pose that is shown.
        void ReadPose(Skeleton sk)
        {
            var was = sk.overrides;
            sk.overrides = null;
            sk.UpdateWorldTransform(false);
            sk.overrides = was;
            bool moved = false;
            foreach (var p in parts)
            {
                var b = sk.bones[p.bone];
                p.la = b.a / scX; p.lb = b.b / scX; p.lc = b.c / scY; p.ld = b.d / scY;
                p.bx = (b.worldX - offX) / scX; p.by = (b.worldY - offY) / scY;
                double turn = Wrap(Math.Atan2(p.lc, p.la) - p.ta);
                p.ta += turn;
                if (Math.Abs(turn) > 1e-3) moved = true;
                double cs = Math.Cos(p.ta), sn = Math.Sin(p.ta);
                p.tx = p.bx + cs * p.cx - sn * p.cy; p.ty = p.by + sn * p.cx + cs * p.cy;
            }
            if (moved) Wake();
        }

        void Joints()
        {
            foreach (var p in parts)
            {
                if (p.parent < 0) continue;
                var q = parts[p.parent];
                double cs = Math.Cos(q.ta), sn = Math.Sin(q.ta), dx = p.bx - q.tx, dy = p.by - q.ty;
                p.jx = -p.cx; p.jy = -p.cy;
                p.kx = Snap(cs * dx + sn * dy); p.ky = Snap(cs * dy - sn * dx);
            }
        }

        void Place(Skeleton sk)
        {
            scX = Math.Abs(sk.scaleX) > 1e-6 ? sk.scaleX : 1; scY = Math.Abs(sk.scaleY) > 1e-6 ? sk.scaleY : 1;
            offX = sk.x; offY = sk.y;
        }

        static double Near(Part p, double angle, double parentAngle) // whole turns: the joint's angle starts inside its limits when it can
        {
            double middle = p.set.limited ? (p.lo + p.hi) / 2 : 0;
            return parentAngle + p.refAngle + p.sign * (middle + Wrap(p.sign * (angle - parentAngle - p.refAngle) - middle));
        }

        // Reads the pose that is shown and makes it the state of every part that is not already simulated.
        void Begin(Skeleton sk)
        {
            Place(sk);
            bool go = on && !frozen && mixWeight >= 1; // goes on where it is
            foreach (var p in parts)
            {
                var b = sk.bones[p.bone];
                p.shownX = (b.worldX - offX) / scX; p.shownY = (b.worldY - offY) / scY; p.shownA = Math.Atan2(b.c / scY, b.a / scX);
                if (!on) p.loose = false;
            }
            ReadPose(sk);
            points.Clear();
            for (int i = 0; i < parts.Length; i++)
            {
                var p = parts[i];
                if (!go) p.ta = p.parent < 0 ? Wrap(p.ta) : Near(p, p.ta, parts[p.parent].ta);
                Shape(i);
                if (go && p.loose) continue;
                p.a = SnapAngle(p.parent < 0 ? p.shownA : Near(p, p.shownA, parts[p.parent].a));
                double cs = Math.Cos(p.a), sn = Math.Sin(p.a);
                p.x = Snap(p.shownX + cs * p.cx - sn * p.cy); p.y = Snap(p.shownY + sn * p.cx + cs * p.cy);
                p.ox = p.x; p.oy = p.y; p.oa = p.a;
                p.vx = p.vy = p.va = 0;
                p.slackLo = p.slackHi = 0;
                if (p.parent >= 0 && p.set.limited)
                {
                    double rel = p.sign * (p.a - parts[p.parent].a - p.refAngle);
                    p.slackLo = Math.Max(0, p.lo - rel); p.slackHi = Math.Max(0, rel - p.hi);
                }
            }
            Joints();
            if (!go) { clock = 0; whole = false; }
            on = true; frozen = false;
            hold = -1; mixRate = 0; mixWeight = 1; hitStrength = -1;
            Wake();
        }

        void Loosen(int index, double vx, double vy)
        {
            var p = parts[index];
            if (p.loose) return;
            p.loose = true;
            p.vx += vx; p.vy += vy;
            double mass = Math.Max(1e-3, p.set.mass);
            p.im = 1 / mass;
            p.ii = 1 / Inertia(p.set, mass, SnapArea(Math.Abs(p.la * p.ld - p.lb * p.lc)));
        }

        /// <summary>Lets the whole body go limp from the pose the skeleton shows, moving at (vx, vy) units per second.</summary>
        public void Start(Skeleton sk, float vx = 0, float vy = 0)
        {
            if (parts.Length == 0) return;
            Begin(sk);
            for (int i = 0; i < parts.Length; i++) Loosen(i, vx / scX, vy / scY);
            whole = true;
        }

        /// <summary>Lets one part and everything below it go limp; the rest stays animated. Call it again for more parts.</summary>
        public bool StartPart(Skeleton sk, string bone)
        {
            int i = BodyFor(bone);
            if (i < 0) return false;
            if (on && whole && !frozen && mixWeight >= 1) return true;
            Begin(sk);
            whole = true;
            for (int k = 0; k < parts.Length; k++)
            {
                if (k == i || (k > i && parts[k].parent >= 0 && parts[parts[k].parent].loose)) Loosen(k, 0, 0);
                whole = whole && parts[k].loose;
            }
            return true;
        }

        /// <summary>Hit reaction: knocks a part with a speed and lets the body above the hips spring back into the animation. While the
        /// whole body is limp it is only the knock.</summary>
        public bool Hit(Skeleton sk, string bone, float vx, float vy, float duration = 0.25f, float blend = 0.35f, float stiffness = 0.3f)
        {
            int i = BodyFor(bone);
            if (i < 0) return false;
            if (on && !frozen && hitStrength < 0 && mixWeight >= 1 && parts[i].loose) { Push(i, vx, vy); return true; }
            Begin(sk);
            int top = i;
            while (parts[top].parent >= 0 && parts[parts[top].parent].parent >= 0) top = parts[top].parent;
            for (int k = 0; k < parts.Length; k++) { int up = parts[k].parent; if (up >= 0 && (k == top || up == top || parts[up].loose)) Loosen(k, 0, 0); }
            for (int k = 0; k < parts.Length; k++) if (k == i || (parts[i].parent < 0 && parts[k].parent == i)) Push(k, vx, vy);
            hold = Math.Max(0, duration); fade = Math.Max(0, blend); hitStrength = Clamp(stiffness, 0, 1);
            whole = false;
            return true;
        }

        /// <summary>Freezes the fallen pose and blends it into the animation.</summary>
        public void GetUp(float duration = 0.4f)
        {
            if (!on) return;
            double t = clock / Step;
            foreach (var p in parts)
            {
                p.x = p.ox + (p.x - p.ox) * t; p.y = p.oy + (p.y - p.oy) * t; p.a = p.oa + (p.a - p.oa) * t;
                p.ox = p.x; p.oy = p.y; p.oa = p.a; p.vx = p.vy = p.va = 0;
            }
            clock = 0;
            Release();
            frozen = true;
            Stop(duration);
        }

        /// <summary>Blends into the animation while the simulation goes on (0: at once).</summary>
        public void Stop(float duration = 0)
        {
            if (!on) return;
            hold = -1;
            if (duration > 0) mixRate = 1.0 / duration;
            else { on = false; Release(); }
        }

        /// <summary>Changes a part's speed.</summary>
        public void Push(int body, float vx, float vy)
        {
            if (body < 0 || body >= parts.Length || !parts[body].loose) return;
            parts[body].vx += vx / scX; parts[body].vy += vy / scY;
            Wake();
        }

        /// <summary>The same at a point (world space): the part also spins.</summary>
        public void PushAt(int body, float px, float py, float vx, float vy)
        {
            if (body < 0 || body >= parts.Length || !parts[body].loose) return;
            var p = parts[body];
            double x = (px - offX) / scX, y = (py - offY) / scY, jx = vx / scX / p.im, jy = vy / scY / p.im;
            p.vx += jx * p.im; p.vy += jy * p.im;
            p.va += ((x - p.x) * jy - (y - p.y) * jx) * p.ii;
            Wake();
        }

        /// <summary>Holds a part at a point (world space), like the mouse does; MoveGrab pulls it along, Release lets go.</summary>
        public void Grab(int body, float x, float y)
        {
            if (!on || body < 0 || body >= parts.Length || !parts[body].loose) return;
            var p = parts[body];
            double wx = (x - offX) / scX, wy = (y - offY) / scY, cs = Math.Cos(p.a), sn = Math.Sin(p.a), dx = wx - p.x, dy = wy - p.y;
            grabBody = body;
            grabX = Snap(cs * dx + sn * dy); grabY = Snap(cs * dy - sn * dx);
            grabTx = Snap(wx); grabTy = Snap(wy);
            Wake();
        }
        public void MoveGrab(float x, float y)
        {
            if (grabBody < 0) return;
            grabTx = Snap((x - offX) / scX); grabTy = Snap((y - offY) / scY);
            Wake();
        }
        public void Release() { grabBody = -1; Wake(); }
        public int Grabbed { get { return grabBody; } }

        /// <summary>The character moved by (dx, dy) in the world: keeps the parts where they are.</summary>
        public void Translate(float dx, float dy)
        {
            if (dx == 0 && dy == 0) return;
            double x = dx / scX, y = dy / scY;
            foreach (var p in parts) { p.x -= x; p.y -= y; p.ox -= x; p.oy -= y; }
            Wake();
        }
        /// <summary>Call it when solid things changed while the body lies still.</summary>
        public void Wake() { asleep = false; restTime = settle = 0; }

        public bool Active { get { return on; } }
        /// <summary>The whole body is loose, not only a part of it.</summary>
        public bool Full { get { return on && whole; } }
        /// <summary>Only limp: the animation shows nowhere, so it can wait.</summary>
        public bool Limp
        {
            get
            {
                if (!on || !whole || frozen || mixRate > 0 || hold >= 0 || mixWeight < 1 || strength > 0) return false;
                if (strength < 0) foreach (var p in parts) if (p.set.strength > 0) return false;
                return true;
            }
        }
        /// <summary>Lies still (for half a second).</summary>
        public bool Resting { get { return on && asleep; } }
        public float Weight { get { return (float)mixWeight; } }
        public int BodyCount { get { return parts.Length; } }
        public int BodyBone(int body) { return parts[body].bone; }
        public bool BodyLoose(int body) { return parts[body].loose; }
        /// <summary>The part of a bone, or of the nearest bone above it that has one; -1 for none.</summary>
        public int BodyFor(int bone) { return bone >= 0 && bone < partOfBone.Length ? partOfBone[bone] : -1; }
        public int BodyFor(string bone) { return BodyFor(data.FindBone(bone)); }

        /// <summary>Centre and turn (degrees) of a part, world space.</summary>
        public void BodyTransform(int body, out float x, out float y, out float degrees)
        {
            var p = parts[body]; double t = clock / Step, a = p.oa + (p.a - p.oa) * t;
            x = (float)((p.ox + (p.x - p.ox) * t) * scX + offX); y = (float)((p.oy + (p.y - p.oy) * t) * scY + offY);
            degrees = (float)(Math.Atan2(Math.Sin(a) * scY, Math.Cos(a) * scX) / Rad);
        }

        /// <summary>The part at a point (world space), or -1. The one listed last wins where they overlap.</summary>
        public int BodyAt(float wx, float wy, float slop = 0)
        {
            double x = (wx - offX) / scX, y = (wy - offY) / scY, bestAway = slop;
            int best = -1;
            for (int i = 0; i < parts.Length; i++)
            {
                var p = parts[i]; var s = p.set;
                double cs = Math.Cos(p.a - p.ta), sn = Math.Sin(p.a - p.ta), dx = x - p.x, dy = y - p.y;
                double ux = cs * dx + sn * dy, uy = cs * dy - sn * dx, det = p.la * p.ld - p.lb * p.lc;
                if (Math.Abs(det) < 1e-12) continue;
                double bx = (p.ld * ux - p.lb * uy) / det, by = (p.la * uy - p.lc * ux) / det, rc = Math.Cos(s.rotation * Rad), rs = Math.Sin(s.rotation * Rad);
                double px = Math.Abs(rc * bx + rs * by), py = Math.Abs(rc * by - rs * bx), len = Math.Abs(s.length), wid = Math.Abs(s.width), away;
                if (s.shape == "circle") away = Hypot(px, py) - wid / 2;
                else if (s.shape == "box") away = Math.Max(px - len / 2, py - wid / 2);
                else { double r = Math.Min(wid, len) / 2; away = Hypot(Math.Max(0, px - (len / 2 - r)), py) - r; }
                away = Math.Max(0, away * Math.Sqrt(Math.Abs(det)));
                if (away <= bestAway) { bestAway = away; best = i; }
            }
            return best;
        }

        // ---- the solver ----

        // Two lines are enough for a point (floor and wall): the farther one makes room.
        void AddPlane(Point pt, double sep, double x, double y, double nx, double ny, double d)
        {
            var plane = new Plane { nx = nx, ny = ny, d = d };
            if (pt.planes < 2) { if (pt.planes++ == 0) pt.p0 = plane; else pt.p1 = plane; return; }
            double s0 = pt.p0.nx * x + pt.p0.ny * y - pt.p0.d - pt.r, s1 = pt.p1.nx * x + pt.p1.ny * y - pt.p1.d - pt.r;
            if (sep >= Math.Max(s0, s1)) return;
            if (s0 > s1) pt.p0 = plane; else pt.p1 = plane;
        }

        // A line in world space near a point, taken into the simulation's space.
        void World(Point pt, double x, double y, double reach, double nx, double ny, double d)
        {
            double sx = nx * scX, sy = ny * scY, sd = d - nx * offX - ny * offY, l = Hypot(sx, sy);
            if (l < 1e-12) return;
            sx /= l; sy /= l; sd /= l;
            double sep = sx * x + sy * y - sd - pt.r;
            if (sep < reach) AddPlane(pt, sep, x, y, sx, sy, sd);
        }

        // The surfaces near every point, once per step; the sub-steps work with these lines.
        void FindPlanes()
        {
            double grow = Math.Sqrt(Math.Abs(scX * scY));
            foreach (var pt in points)
            {
                pt.planes = 0;
                var p = parts[pt.part];
                if (!p.loose) continue;
                double cs = Math.Cos(p.a), sn = Math.Sin(p.a), rx = cs * pt.x - sn * pt.y, ry = sn * pt.x + cs * pt.y;
                double x = p.x + rx, y = p.y + ry, wx = x * scX + offX, wy = y * scY + offY;
                double speed = Hypot(p.vx - p.va * ry, p.vy + p.va * rx) + Math.Abs(gravity * gravityScale) * Step;
                double reach = speed * Step * 1.5 + 0.002 * unit;
                for (int ci = 0; ci < colliders.Count; ci++)
                {
                    var c = colliders[ci];
                    if (c.type == RagdollCollider.Kind.Circle)
                    {
                        double dx = wx - c.x, dy = wy - c.y, l = Hypot(dx, dy);
                        if (l > 1e-9) World(pt, x, y, reach, dx / l, dy / l, (dx * c.x + dy * c.y) / l + c.w);
                    }
                    else if (c.type == RagdollCollider.Kind.Box)
                    {
                        double turn = c.angle * Rad, bc = Math.Cos(turn), bs = Math.Sin(turn), dx = wx - c.x, dy = wy - c.y;
                        double lx = bc * dx + bs * dy, ly = bc * dy - bs * dx, hw = Math.Abs((double)c.w) / 2, hh = Math.Abs((double)c.h) / 2, nx, ny, px, py;
                        if (Math.Abs(lx) < hw && Math.Abs(ly) < hh)
                        {
                            if (hw - Math.Abs(lx) < hh - Math.Abs(ly)) { nx = lx < 0 ? -1 : 1; ny = 0; px = nx * hw; py = ly; }
                            else { nx = 0; ny = ly < 0 ? -1 : 1; px = lx; py = ny * hh; }
                        }
                        else
                        {
                            px = Clamp(lx, -hw, hw); py = Clamp(ly, -hh, hh);
                            nx = lx - px; ny = ly - py;
                            double l = Hypot(nx, ny);
                            if (l < 1e-9) { nx = 0; ny = 1; } else { nx /= l; ny /= l; }
                        }
                        double gx = bc * nx - bs * ny, gy = bs * nx + bc * ny;
                        World(pt, x, y, reach, gx, gy, gx * (c.x + bc * px - bs * py) + gy * (c.y + bs * px + bc * py));
                    }
                    else
                    {
                        double gx = c.nx, gy = c.ny, l = Hypot(gx, gy);
                        if (l > 1e-9) World(pt, x, y, reach, gx / l, gy / l, (gx * c.x + gy * c.y) / l);
                    }
                }
                double hx, hy, hd;
                if (collide != null && collide(pt.part, wx, wy, (pt.r + reach) * grow, out hx, out hy, out hd)) World(pt, x, y, reach, hx, hy, hd);
                if (pt.fresh) // what starts inside the ground comes out slowly instead of being shot out
                {
                    pt.fresh = false;
                    pt.slack = 0;
                    if (pt.planes > 0) pt.slack = Math.Max(pt.slack, pt.p0.d + pt.r - pt.p0.nx * x - pt.p0.ny * y);
                    if (pt.planes > 1) pt.slack = Math.Max(pt.slack, pt.p1.d + pt.r - pt.p1.nx * x - pt.p1.ny * y);
                }
                pt.slack = Math.Max(0, pt.slack - 0.2 * unit * Step);
            }
        }

        // Push out, and hold still what friction can hold.
        static void Touch(Point pt, Part p, ref Plane c)
        {
            c.hit = false;
            double cs = Math.Cos(p.a), sn = Math.Sin(p.a), nx = c.nx, ny = c.ny;
            double cx = cs * pt.x - sn * pt.y - nx * pt.r, cy = sn * pt.x + cs * pt.y - ny * pt.r; // the touching point, from the centre
            double depth = nx * (p.x + cx) + ny * (p.y + cy) - c.d + pt.slack;
            if (depth >= 0) return;
            c.hit = true;
            c.cx = cx; c.cy = cy;
            c.vn = nx * (p.vx - p.va * cy) + ny * (p.vy + p.va * cx);
            double rn = cx * ny - cy * nx, push = -depth / (p.im + p.ii * rn * rn);
            p.x += p.im * push * nx; p.y += p.im * push * ny; p.a += p.ii * rn * push;
            double turn = p.sa - p.a, tc = Math.Cos(turn), ts = Math.Sin(turn); // the same point at the start of the sub-step
            double wasX = p.sx + tc * cx - ts * cy, wasY = p.sy + ts * cx + tc * cy;
            double slide = -ny * (p.x + cx - wasX) + nx * (p.y + cy - wasY), rt = cx * nx + cy * ny;
            double most = Math.Max(0, p.set.friction) * push, held = Clamp(-slide / (p.im + p.ii * rt * rt), -most, most);
            p.x -= p.im * held * ny; p.y += p.im * held * nx; p.a += p.ii * rt * held;
        }

        // Bounce, and no speed left over from being pushed out.
        void Bounce(Part p, ref Plane c)
        {
            if (!c.hit) return;
            double vn = c.nx * (p.vx - p.va * c.cy) + c.ny * (p.vy + p.va * c.cx), rn = c.cx * c.ny - c.cy * c.nx;
            double want = c.vn < -0.1 * unit ? -Clamp(p.set.bounce, 0, 1) * c.vn : 0;
            double j = (want - vn) / (p.im + p.ii * rn * rn);
            p.vx += p.im * j * c.nx; p.vy += p.im * j * c.ny; p.va += p.ii * rn * j;
        }

        void Substep(double h, double drag, double spin)
        {
            double g = gravity * gravityScale * (hitStrength >= 0 ? 0 : 1), gx = g * gravityX / scX, gy = g * gravityY / scY;
            foreach (var p in parts) // joints lose their swing
            {
                if (p.parent < 0) continue;
                var q = parts[p.parent]; double w = p.ii + q.ii;
                if (w <= 0) continue;
                double dv = (p.va - q.va) * p.damp / w;
                p.va -= dv * p.ii; q.va += dv * q.ii;
            }
            double fastest = 12 * unit;
            foreach (var p in parts)
            {
                if (p.loose)
                {
                    p.vx += gx * h; p.vy += gy * h;
                    p.vx *= drag; p.vy *= drag; p.va *= spin;
                    double v = Hypot(p.vx, p.vy);
                    if (v > fastest) { p.vx *= fastest / v; p.vy *= fastest / v; }
                    p.va = Clamp(p.va, -60, 60);
                }
                p.sx = p.x; p.sy = p.y; p.sa = p.a;
                p.x += p.vx * h; p.y += p.vy * h; p.a += p.va * h;
            }
            if (grabBody >= 0)
            {
                var p = parts[grabBody];
                double cs = Math.Cos(p.a), sn = Math.Sin(p.a), rx = cs * grabX - sn * grabY, ry = sn * grabX + cs * grabY;
                double k = 1 / (1 + 1 / (Grip * h * Grip * h)), dx = (grabTx - p.x - rx) * k, dy = (grabTy - p.y - ry) * k;
                double a = p.im + p.ii * ry * ry, b = -p.ii * rx * ry, c = p.im + p.ii * rx * rx, det = a * c - b * b;
                double lx = (c * dx - b * dy) / det, ly = (a * dy - b * dx) / det;
                p.x += p.im * lx; p.y += p.im * ly; p.a += p.ii * (rx * ly - ry * lx);
            }
            // The joints, from the body outward and back again: a pull at one end reaches the other in the same sub-step.
            int count = parts.Length;
            for (int k = 0; k < 2 * count; k++)
            {
                var p = parts[k < count ? k : 2 * count - 1 - k];
                if (p.parent < 0) continue;
                var q = parts[p.parent]; double w = p.ii + q.ii, m = p.im + q.im;
                if (m <= 0) continue;
                if (p.pull > 0 && k < count)
                {
                    double e = Wrap((p.a - q.a) - (p.ta - q.ta)) * p.pull / w;
                    p.a -= e * p.ii; q.a += e * q.ii;
                }
                if (p.set.limited)
                {
                    double rel = p.sign * (p.a - q.a - p.refAngle), lo = p.lo - p.slackLo, hi = p.hi + p.slackHi, over = rel < lo ? rel - lo : rel > hi ? rel - hi : 0;
                    if (over != 0) { double e = p.sign * over / w; p.a -= e * p.ii; q.a += e * q.ii; }
                }
                double pc = Math.Cos(p.a), ps = Math.Sin(p.a), qc = Math.Cos(q.a), qs = Math.Sin(q.a);
                double rx = pc * p.jx - ps * p.jy, ry = ps * p.jx + pc * p.jy, ux = qc * p.kx - qs * p.ky, uy = qs * p.kx + qc * p.ky;
                double dx = q.x + ux - p.x - rx, dy = q.y + uy - p.y - ry;
                double a = m + p.ii * ry * ry + q.ii * uy * uy, b = -p.ii * rx * ry - q.ii * ux * uy, c = m + p.ii * rx * rx + q.ii * ux * ux;
                double det = a * c - b * b, lx = (c * dx - b * dy) / det, ly = (a * dy - b * dx) / det;
                p.x += p.im * lx; p.y += p.im * ly; p.a += p.ii * (rx * ly - ry * lx);
                q.x -= q.im * lx; q.y -= q.im * ly; q.a -= q.ii * (ux * ly - uy * lx);
            }
            foreach (var pt in points)
            {
                if (pt.planes > 0) Touch(pt, parts[pt.part], ref pt.p0);
                if (pt.planes > 1) Touch(pt, parts[pt.part], ref pt.p1);
            }
            foreach (var p in parts) if (p.loose) { p.vx = (p.x - p.sx) / h; p.vy = (p.y - p.sy) / h; p.va = (p.a - p.sa) / h; }
            foreach (var pt in points)
            {
                if (pt.planes > 0) Bounce(parts[pt.part], ref pt.p0);
                if (pt.planes > 1) Bounce(parts[pt.part], ref pt.p1);
            }
        }

        void DoStep()
        {
            foreach (var p in parts) { p.ox = p.x; p.oy = p.y; p.oa = p.a; }
            if (asleep) return;
            FindPlanes();
            double h = Step / substeps;
            foreach (var p in parts)
            {
                double s = Clamp(hitStrength >= 0 ? hitStrength : strength >= 0 ? strength : p.set.strength, 0, 1) * Muscle;
                p.pull = s > 0 ? 1 / (1 + 1 / (s * h * s * h)) : 0;
                p.damp = 1 - Math.Exp(-(jointDamping + 1.4 * s) * h);
                p.slackLo = Math.Max(0, p.slackLo - LimitReturn * Step);
                p.slackHi = Math.Max(0, p.slackHi - LimitReturn * Step);
            }
            // A body that touches something and hardly moves comes to rest soon, instead of an arm that swings on for half a minute.
            double thick = airDrag + Clamp((settle - 0.3) * 4, 0, 6), drag = Math.Exp(-thick * h), spin = Math.Exp(-(thick + 0.5) * h);
            for (int i = 0; i < substeps; i++) Substep(h, drag, spin);
            bool calm = whole && grabBody < 0, slow = false;
            foreach (var pt in points) slow = slow || pt.planes > 0;
            slow = slow && calm;
            foreach (var p in parts)
            {
                if (p.loose) // Rounded far below what can be seen: languages whose sin and cos differ in the last digit stay together for good.
                {
                    p.x = SnapTo(p.x, 65536); p.y = SnapTo(p.y, 65536); p.a = SnapTo(p.a, 67108864);
                    p.vx = SnapTo(p.vx, 4096); p.vy = SnapTo(p.vy, 4096); p.va = SnapTo(p.va, 65536);
                }
                double speed = Hypot(p.vx, p.vy);
                calm = calm && speed < 0.02 * unit && Math.Abs(p.va) < 0.3;
                slow = slow && speed < 0.15 * unit;
            }
            settle = slow ? settle + Step : 0;
            restTime = calm ? restTime + Step : 0;
            if (restTime >= RestSeconds)
            {
                asleep = true;
                foreach (var p in parts) p.vx = p.vy = p.va = 0;
            }
        }

        // Hands the parts to the skeleton: a loose part gets its angle, and its place when nothing carries it.
        void Write(Skeleton sk)
        {
            sk.overrides = shown;
            double t = clock / Step, w = mixWeight;
            foreach (var p in parts)
            {
                if (!p.loose) { p.fa = p.ta; shown[p.bone].on = false; continue; }
                double a = p.oa + (p.a - p.oa) * t;
                if (p.parent < 0) p.fa = p.ta + Wrap(a - p.ta) * (w < 1 ? w : 1);
                else
                {
                    var q = parts[p.parent]; double qa = q.loose ? q.oa + (q.a - q.oa) * t : q.ta, animated = p.ta - q.ta;
                    p.fa = q.fa + animated + Wrap(a - qa - animated) * w;
                }
                double turn = p.fa - p.ta, cs = Math.Cos(turn), sn = Math.Sin(turn);
                var o = new BoneOverride { on = true, placed = p.parent < 0 };
                o.a = (float)((cs * p.la - sn * p.lc) * scX); o.b = (float)((cs * p.lb - sn * p.ld) * scX);
                o.c = (float)((sn * p.la + cs * p.lc) * scY); o.d = (float)((sn * p.lb + cs * p.ld) * scY);
                if (o.placed)
                {
                    double ac = Math.Cos(a), sa = Math.Sin(a);
                    double x = p.ox + (p.x - p.ox) * t - ac * p.cx + sa * p.cy, y = p.oy + (p.y - p.oy) * t - sa * p.cx - ac * p.cy;
                    o.x = (float)((p.bx + (x - p.bx) * w) * scX + offX); o.y = (float)((p.by + (y - p.by) * w) * scY + offY);
                }
                shown[p.bone] = o;
            }
        }

        /// <summary>After the animation was applied and before <see cref="Skeleton.UpdateWorldTransform"/>.</summary>
        public void Update(Skeleton sk, float delta)
        {
            if (!on) { sk.overrides = null; return; }
            Place(sk);
            if (strength != lastStrength || gravityScale != lastGravity) { lastStrength = strength; lastGravity = gravityScale; Wake(); }
            // A body that is only limp needs no animated pose: half the work.
            if (!Limp) ReadPose(sk);
            if (!frozen)
            {
                clock += Math.Max(0, delta);
                int n = (int)Math.Floor(clock / Step + 1e-3);
                if (n > MaxSteps) { n = MaxSteps; clock = n * Step; }
                clock = Math.Max(0, clock - n * Step);
                if (n > 0) foreach (var p in parts)
                {
                    if (p.loose) continue;
                    p.vx = (p.tx - p.x) / (n * Step); p.vy = (p.ty - p.y) / (n * Step); p.va = (p.ta - p.a) / (n * Step);
                }
                for (int i = 0; i < n; i++) DoStep();
            }
            if (hold >= 0)
            {
                hold -= delta;
                if (hold < 0) { hold = -1; mixRate = fade > 0 ? 1 / fade : 1e9; }
            }
            else if (mixRate > 0)
            {
                mixWeight -= mixRate * delta;
                if (mixWeight <= 0) { on = false; sk.overrides = null; Release(); return; }
            }
            Write(sk);
        }
    }
}
