// Timeline playback and track/crossfade mixing. Engine independent.
using System;
using System.Collections.Generic;

namespace Osteon2D
{
    public enum MixBlend { Setup, First, Replace, Add }

    public class FiredEvent
    {
        public int eventIndex; public string name; public float time; public int intValue; public float floatValue; public string stringValue; public float volume, balance;
    }

    public static class AnimationApply
    {
        public static int KeyBefore(Key[] keys, float time)
        {
            int i = -1;
            for (int k = 0; k < keys.Length; k++) { if (keys[k].time <= time) i = k; else break; }
            return i;
        }

        static double BezierX(double q, double t0, double x1, double x2, double t1) { double u = 1 - q; return u * u * u * t0 + 3 * u * u * q * x1 + 3 * u * q * q * x2 + q * q * q * t1; }

        public static float BezierValue(float time, float t0, float v0, float cx1, float cy1, float cx2, float cy2, float t1, float v1)
        {
            if (time <= t0) return v0;
            if (time >= t1) return v1;
            double s = (time - t0) / (double)(t1 - t0);
            for (int i = 0; i < 8; i++)
            {
                double u = 1 - s;
                double d = 3 * u * u * (cx1 - t0) + 6 * u * s * (cx2 - cx1) + 3 * s * s * (t1 - cx2);
                if (Math.Abs(d) < 1e-9) break;
                double bx0 = u * u * u * t0 + 3 * u * u * s * cx1 + 3 * u * s * s * cx2 + s * s * s * t1;
                double ns = s - (bx0 - time) / d;
                if (ns < 0 || ns > 1) break;
                s = ns;
            }
            if (Math.Abs(BezierX(s, t0, cx1, cx2, t1) - time) > 1e-6)
            {
                double lo = 0, hi = 1;
                for (int i = 0; i < 50; i++) { s = (lo + hi) / 2; if (BezierX(s, t0, cx1, cx2, t1) < time) lo = s; else hi = s; }
            }
            double w = 1 - s;
            return (float)(w * w * w * v0 + 3 * w * w * s * cy1 + 3 * w * s * s * cy2 + s * s * s * v1);
        }

        public static float Value(Timeline tl, int vi, float time)
        {
            var keys = tl.keys;
            if (keys.Length == 0) return 0;
            int i = KeyBefore(keys, time);
            if (i < 0) return keys[0].v[vi];
            var k0 = keys[i];
            if (i + 1 >= keys.Length) return k0.v[vi];
            var k1 = keys[i + 1];
            if (k0.curve == CurveType.Stepped) return k0.v[vi];
            if (k0.curve == CurveType.Bezier && k0.bezier != null && k0.bezier.Length >= vi * 4 + 4)
            {
                int o = vi * 4;
                return BezierValue(time, k0.time, k0.v[vi], k0.bezier[o], k0.bezier[o + 1], k0.bezier[o + 2], k0.bezier[o + 3], k1.time, k1.v[vi]);
            }
            float span = k1.time - k0.time;
            float t = span > 0 ? (time - k0.time) / span : 0;
            return k0.v[vi] + (k1.v[vi] - k0.v[vi]) * t;
        }

        static float CurvePercent(Timeline tl, int i, float time)
        {
            var k0 = tl.keys[i]; var k1 = tl.keys[i + 1];
            if (k0.curve == CurveType.Stepped) return 0;
            float span = k1.time - k0.time;
            if (span <= 0) return 0;
            if (k0.curve == CurveType.Bezier && k0.bezier != null && k0.bezier.Length >= 4)
                return BezierValue(time, k0.time, 0, k0.bezier[0], k0.bezier[1], k0.bezier[2], k0.bezier[3], k1.time, 1);
            return (time - k0.time) / span;
        }

        static void ApplyRotate(Timeline tl, Skeleton sk, float time, float alpha, MixBlend blend)
        {
            var bone = sk.bones[tl.target];
            if (!bone.active) return;
            var bd = sk.data.bones[tl.target];
            if (time < tl.keys[0].time)
            {
                if (blend == MixBlend.Setup) bone.rotation = bd.rotation;
                else if (blend == MixBlend.First) bone.rotation += (bd.rotation - bone.rotation) * alpha;
                return;
            }
            float r = Value(tl, 0, time);
            switch (blend)
            {
                case MixBlend.Setup: bone.rotation = bd.rotation + r * alpha; break;
                case MixBlend.First:
                case MixBlend.Replace: r += bd.rotation - bone.rotation; bone.rotation += r * alpha; break;
                case MixBlend.Add: bone.rotation += r * alpha; break;
            }
        }

        static void Offset(ref float value, float setup, float v, float alpha, MixBlend blend, bool before)
        {
            if (before)
            {
                if (blend == MixBlend.Setup) value = setup;
                else if (blend == MixBlend.First) value += (setup - value) * alpha;
                return;
            }
            switch (blend)
            {
                case MixBlend.Setup: value = setup + v * alpha; break;
                case MixBlend.First:
                case MixBlend.Replace: value += (setup + v - value) * alpha; break;
                case MixBlend.Add: value += v * alpha; break;
            }
        }

        static void Scale(ref float value, float setup, float v, float alpha, MixBlend blend, bool before)
        {
            if (before)
            {
                if (blend == MixBlend.Setup) value = setup;
                else if (blend == MixBlend.First) value += (setup - value) * alpha;
                return;
            }
            float x = v * setup;
            if (alpha == 1)
            {
                if (blend == MixBlend.Add) value += x - setup; else value = x;
                return;
            }
            switch (blend)
            {
                case MixBlend.Setup: value = setup + (x - setup) * alpha; break;
                case MixBlend.First:
                case MixBlend.Replace: value += (x - value) * alpha; break;
                case MixBlend.Add: value += (x - setup) * alpha; break;
            }
        }

        static void ApplyBone(Timeline tl, Skeleton sk, float time, float alpha, MixBlend blend)
        {
            var b = sk.bones[tl.target];
            if (!b.active) return;
            var d = sk.data.bones[tl.target];
            bool before = time < tl.keys[0].time;
            switch (tl.type)
            {
                case TimelineType.Rotate: ApplyRotate(tl, sk, time, alpha, blend); break;
                case TimelineType.Translate:
                    Offset(ref b.x, d.x, before ? 0 : Value(tl, 0, time), alpha, blend, before);
                    Offset(ref b.y, d.y, before ? 0 : Value(tl, 1, time), alpha, blend, before); break;
                case TimelineType.TranslateX: Offset(ref b.x, d.x, before ? 0 : Value(tl, 0, time), alpha, blend, before); break;
                case TimelineType.TranslateY: Offset(ref b.y, d.y, before ? 0 : Value(tl, 0, time), alpha, blend, before); break;
                case TimelineType.Scale:
                    Scale(ref b.scaleX, d.scaleX, before ? 1 : Value(tl, 0, time), alpha, blend, before);
                    Scale(ref b.scaleY, d.scaleY, before ? 1 : Value(tl, 1, time), alpha, blend, before); break;
                case TimelineType.ScaleX: Scale(ref b.scaleX, d.scaleX, before ? 1 : Value(tl, 0, time), alpha, blend, before); break;
                case TimelineType.ScaleY: Scale(ref b.scaleY, d.scaleY, before ? 1 : Value(tl, 0, time), alpha, blend, before); break;
                case TimelineType.Shear:
                    Offset(ref b.shearX, d.shearX, before ? 0 : Value(tl, 0, time), alpha, blend, before);
                    Offset(ref b.shearY, d.shearY, before ? 0 : Value(tl, 1, time), alpha, blend, before); break;
                case TimelineType.ShearX: Offset(ref b.shearX, d.shearX, before ? 0 : Value(tl, 0, time), alpha, blend, before); break;
                case TimelineType.ShearY: Offset(ref b.shearY, d.shearY, before ? 0 : Value(tl, 0, time), alpha, blend, before); break;
                case TimelineType.Inherit:
                    if (before) { if (blend == MixBlend.Setup || blend == MixBlend.First) b.inherit = d.inherit; break; }
                    b.inherit = (Inherit)tl.keys[KeyBefore(tl.keys, time)].intValue;
                    break;
            }
        }

        static void MixColor(ref Color4 c, Color4 setup, Color4 v, float alpha, MixBlend blend, bool rgbOnly)
        {
            if (alpha == 1) { c.r = v.r; c.g = v.g; c.b = v.b; if (!rgbOnly) c.a = v.a; return; }
            if (blend == MixBlend.Setup) { c.r = setup.r; c.g = setup.g; c.b = setup.b; if (!rgbOnly) c.a = setup.a; }
            c.r += (v.r - c.r) * alpha; c.g += (v.g - c.g) * alpha; c.b += (v.b - c.b) * alpha;
            if (!rgbOnly) c.a += (v.a - c.a) * alpha;
        }

        static void ApplySlot(Timeline tl, Skeleton sk, float time, float alpha, MixBlend blend)
        {
            var s = sk.slots[tl.target];
            if (!sk.bones[s.bone].active) return;
            var sd = sk.data.slots[tl.target];
            bool before = time < tl.keys[0].time;
            if (tl.type == TimelineType.Attachment)
            {
                if (before) { if (blend == MixBlend.Setup || blend == MixBlend.First) s.attachment = sd.attachment; return; }
                string name = tl.keys[KeyBefore(tl.keys, time)].str;
                if (s.attachment != name) { s.attachment = name; s.deformFor = null; }
                return;
            }
            if (before)
            {
                if (blend == MixBlend.Setup) { s.color = sd.color; s.dark = sd.dark; }
                else if (blend == MixBlend.First)
                {
                    MixColor(ref s.color, sd.color, sd.color, alpha, blend, false);
                    MixColor(ref s.dark, sd.dark, sd.dark, alpha, blend, true);
                }
                return;
            }
            if (tl.type == TimelineType.Alpha)
            {
                float a = Value(tl, 0, time);
                if (alpha == 1) s.color.a = a;
                else
                {
                    if (blend == MixBlend.Setup) s.color.a = sd.color.a;
                    s.color.a += (a - s.color.a) * alpha;
                }
                return;
            }
            bool hasAlpha = tl.type == TimelineType.RGBA || tl.type == TimelineType.RGBA2;
            var light = new Color4(Value(tl, 0, time), Value(tl, 1, time), Value(tl, 2, time), hasAlpha ? Value(tl, 3, time) : s.color.a);
            MixColor(ref s.color, sd.color, light, alpha, blend, !hasAlpha);
            if (tl.type == TimelineType.RGBA2 || tl.type == TimelineType.RGB2)
            {
                int o = hasAlpha ? 4 : 3;
                MixColor(ref s.dark, sd.dark, new Color4(Value(tl, o, time), Value(tl, o + 1, time), Value(tl, o + 2, time), 1), alpha, blend, true);
            }
        }

        static void ApplyDeform(Timeline tl, Skeleton sk, float time, float alpha, MixBlend blend)
        {
            var s = sk.slots[tl.target];
            if (!sk.bones[s.bone].active) return;
            var cur = sk.AttachmentFor(s);
            if (cur == null) return;
            bool match = cur.name == tl.attachment;
            if (!match && cur.type == AttachmentType.LinkedMesh && cur.inheritTimelines) match = cur.parentMesh == tl.attachment;
            if (!match) return;
            var geom = sk.Geometry(s, cur);
            if (geom == null) return;
            int n = geom.DeformLength;
            if (s.deform.Length != n) s.deform = new float[n];
            else if (s.deformFor != cur.name) Array.Clear(s.deform, 0, n);
            s.deformFor = cur.name;
            float[] ka = null, kb = null; float p = 0;
            if (time >= tl.keys[0].time)
            {
                int i = KeyBefore(tl.keys, time);
                ka = tl.keys[i].deform;
                if (i + 1 < tl.keys.Length) { kb = tl.keys[i + 1].deform; p = CurvePercent(tl, i, time); }
            }
            else if (blend != MixBlend.Setup && blend != MixBlend.First) return;
            for (int j = 0; j < n; j++)
            {
                float target = ka != null && j < ka.Length ? ka[j] : 0;
                if (kb != null) target += ((j < kb.Length ? kb[j] : 0) - target) * p;
                switch (blend)
                {
                    case MixBlend.Setup: s.deform[j] = target * alpha; break;
                    case MixBlend.Add: s.deform[j] += target * alpha; break;
                    default: s.deform[j] += (target - s.deform[j]) * alpha; break;
                }
            }
        }

        static void ApplySequence(Timeline tl, Skeleton sk, float time, MixBlend blend)
        {
            var s = sk.slots[tl.target];
            if (!sk.bones[s.bone].active) return;
            var att = sk.AttachmentFor(s);
            if (att == null || att.seqCount <= 0 || (tl.attachment != null && att.name != tl.attachment)) return;
            if (time < tl.keys[0].time)
            {
                if (blend == MixBlend.Setup || blend == MixBlend.First) s.sequenceIndex = -1;
                return;
            }
            var k = tl.keys[KeyBefore(tl.keys, time)];
            int count = att.seqCount, index = k.intValue;
            string mode = k.str;
            if (mode != "hold" && !string.IsNullOrEmpty(mode) && k.v[0] > 0)
            {
                index += (int)((time - k.time) / k.v[0] + 0.0001f);
                int n = count * 2 - 2;
                if (mode == "once") index = Math.Min(count - 1, index);
                else if (mode == "loop") index %= count;
                else if (mode == "pingpong") { index = n == 0 ? 0 : index % n; if (index >= count) index = n - index; }
                else if (mode == "onceReverse") index = Math.Max(count - 1 - index, 0);
                else if (mode == "loopReverse") index = count - 1 - (index % count);
                else if (mode == "pingpongReverse") { index = n == 0 ? 0 : (index + count - 1) % n; if (index >= count) index = n - index; }
            }
            s.sequenceIndex = Math.Max(0, Math.Min(count - 1, index));
        }

        static void ApplyDrawOrder(Timeline tl, Skeleton sk, float time, MixBlend blend)
        {
            if (time < tl.keys[0].time)
            {
                if (blend == MixBlend.Setup || blend == MixBlend.First) for (int i = 0; i < sk.drawOrder.Length; i++) sk.drawOrder[i] = i;
                return;
            }
            var k = tl.keys[KeyBefore(tl.keys, time)];
            if (k.drawOrder == null || k.drawOrder.Length != sk.drawOrder.Length) for (int i = 0; i < sk.drawOrder.Length; i++) sk.drawOrder[i] = i;
            else Array.Copy(k.drawOrder, sk.drawOrder, k.drawOrder.Length);
        }

        static void FireEvents(Timeline tl, SkeletonData data, float lastTime, float time, List<FiredEvent> output)
        {
            if (output == null) return;
            foreach (var k in tl.keys)
            {
                if (!(k.time > lastTime && k.time <= time)) continue;
                var e = new FiredEvent { eventIndex = data.FindEvent(k.str), name = k.str, time = k.time, intValue = k.intValue, floatValue = k.v[0], volume = k.volume, balance = k.balance, stringValue = "" };
                if (e.eventIndex >= 0)
                {
                    var ed = data.events[e.eventIndex];
                    if (!k.flag1) e.intValue = ed.intValue;
                    if (!k.flag2) e.floatValue = ed.floatValue;
                    e.stringValue = k.flag3 ? k.str2 : ed.stringValue;
                }
                output.Add(e);
            }
        }

        static void ApplyConstraint(Timeline tl, Skeleton sk, float time, float alpha, MixBlend blend)
        {
            bool before = time < tl.keys[0].time;
            if (tl.type == TimelineType.Ik)
            {
                if (tl.target >= sk.ik.Length) return;
                var c = sk.ik[tl.target]; var d = sk.data.ik[tl.target];
                c.mix = MixValue(c.mix, d.mix, before ? 0 : Value(tl, 0, time), before, alpha, blend);
                c.softness = MixValue(c.softness, d.softness, before ? 0 : Value(tl, 1, time), before, alpha, blend);
                if (before)
                {
                    if (blend == MixBlend.Setup || blend == MixBlend.First) { c.bendDirection = d.bendDirection; c.compress = d.compress; c.stretch = d.stretch; }
                }
                else
                {
                    var k = tl.keys[KeyBefore(tl.keys, time)];
                    c.bendDirection = k.flag1 ? 1 : -1; c.compress = k.flag2; c.stretch = k.flag3;
                }
            }
            else if (tl.type == TimelineType.Transform)
            {
                if (tl.target >= sk.transforms.Length) return;
                var c = sk.transforms[tl.target]; var d = sk.data.transforms[tl.target];
                c.mixRotate = MixValue(c.mixRotate, d.mixRotate, (before ? 0 : Value(tl, 0, time)), before, alpha, blend);
                c.mixX = MixValue(c.mixX, d.mixX, (before ? 0 : Value(tl, 1, time)), before, alpha, blend);
                c.mixY = MixValue(c.mixY, d.mixY, (before ? 0 : Value(tl, 2, time)), before, alpha, blend);
                c.mixScaleX = MixValue(c.mixScaleX, d.mixScaleX, (before ? 0 : Value(tl, 3, time)), before, alpha, blend);
                c.mixScaleY = MixValue(c.mixScaleY, d.mixScaleY, (before ? 0 : Value(tl, 4, time)), before, alpha, blend);
                c.mixShearY = MixValue(c.mixShearY, d.mixShearY, (before ? 0 : Value(tl, 5, time)), before, alpha, blend);
            }
        }

        static void MixPhysics(ref float value, float setup, float target, bool before, float alpha, MixBlend blend) { value = MixValue(value, setup, target, before, alpha, blend); }

        static void ApplyPhysics(Timeline tl, Skeleton sk, float lastTime, float time, float alpha, MixBlend blend)
        {
            bool all = tl.target < 0; // the row for all: the constraints that marked the property global
            if (tl.type == TimelineType.PhysicsReset)
            {
                bool hit = false;
                foreach (var k in tl.keys) hit |= lastTime == time ? Math.Abs(k.time - time) < 1e-4f : k.time > lastTime && k.time <= time;
                if (hit) for (int i = 0; i < sk.physics.Length; i++) if (all || i == tl.target) sk.physics[i].reset = true;
                return;
            }
            bool before = time < tl.keys[0].time;
            float v = Value(tl, 0, time);
            for (int i = all ? 0 : tl.target; i < (all ? sk.physics.Length : tl.target + 1); i++)
            {
                if (i >= sk.physics.Length) return;
                var c = sk.physics[i]; var d = sk.data.physics[i];
                if (!c.active || d.global[tl.type - TimelineType.PhysicsInertia] != all) continue;
                switch (tl.type)
                {
                    case TimelineType.PhysicsInertia: MixPhysics(ref c.inertia, d.inertia, v, before, alpha, blend); break;
                    case TimelineType.PhysicsStrength: MixPhysics(ref c.strength, d.strength, v, before, alpha, blend); break;
                    case TimelineType.PhysicsDamping: MixPhysics(ref c.damping, d.damping, v, before, alpha, blend); break;
                    case TimelineType.PhysicsMass: MixPhysics(ref c.massInverse, d.massInverse, v > 1e-6f ? 1 / v : 1e6f, before, alpha, blend); break;
                    case TimelineType.PhysicsWind: MixPhysics(ref c.wind, d.wind, v, before, alpha, blend); break;
                    case TimelineType.PhysicsGravity: MixPhysics(ref c.gravity, d.gravity, v, before, alpha, blend); break;
                    case TimelineType.PhysicsMix: MixPhysics(ref c.mix, d.mix, v, before, alpha, blend); break;
                }
            }
        }

        static float MixValue(float value, float setup, float target, bool before, float alpha, MixBlend blend)
        {
            if (before)
            {
                if (blend == MixBlend.Setup) return setup;
                if (blend == MixBlend.First) return value + (setup - value) * alpha;
                return value;
            }
            if (blend == MixBlend.Setup) return setup + (target - setup) * alpha;
            return value + (target - value) * alpha;
        }

        /// <summary>A mask for <see cref="Apply"/>: true for each named bone and, with <paramref name="children"/>, every bone below it.
        /// Only those bones and the slots on them are animated; draw order and constraint keys are left out.</summary>
        public static bool[] BoneMask(SkeletonData data, ICollection<string> names, bool children)
        {
            var m = new bool[data.bones.Count];
            for (int i = 0; i < m.Length; i++) m[i] = names.Contains(data.bones[i].name) || (children && data.bones[i].parent >= 0 && m[data.bones[i].parent]);
            return m;
        }

        /// <summary>Applies <paramref name="anim"/> to the skeleton's local pose. Events passed by the playhead go to <paramref name="events"/>.</summary>
        public static void Apply(Animation anim, Skeleton sk, float lastTime, float time, bool loop, List<FiredEvent> events, float alpha, MixBlend blend, bool[] mask = null)
        {
            float duration = anim.duration;
            if (loop && duration > 0)
            {
                time = time % duration;
                if (lastTime > 0) lastTime = lastTime % duration;
            }
            foreach (var tl in anim.timelines)
            {
                if (tl.keys.Length == 0) continue;
                if (mask != null && tl.type != TimelineType.Event)
                {
                    if (tl.type > TimelineType.Sequence) continue;
                    if (!mask[tl.type >= TimelineType.Attachment ? sk.slots[tl.target].bone : tl.target]) continue;
                }
                switch (tl.type)
                {
                    case TimelineType.Event:
                        if (lastTime > time) { FireEvents(tl, sk.data, lastTime, duration, events); FireEvents(tl, sk.data, -1, time, events); }
                        else FireEvents(tl, sk.data, lastTime, time, events);
                        break;
                    case TimelineType.Rotate: case TimelineType.Translate: case TimelineType.TranslateX: case TimelineType.TranslateY:
                    case TimelineType.Scale: case TimelineType.ScaleX: case TimelineType.ScaleY: case TimelineType.Shear:
                    case TimelineType.ShearX: case TimelineType.ShearY: case TimelineType.Inherit:
                        if (tl.target >= 0 && tl.target < sk.bones.Length) ApplyBone(tl, sk, time, alpha, blend);
                        break;
                    case TimelineType.Attachment: case TimelineType.RGBA: case TimelineType.RGB: case TimelineType.Alpha:
                    case TimelineType.RGBA2: case TimelineType.RGB2:
                        if (tl.target >= 0 && tl.target < sk.slots.Length) ApplySlot(tl, sk, time, alpha, blend);
                        break;
                    case TimelineType.Deform:
                        if (tl.target >= 0 && tl.target < sk.slots.Length) ApplyDeform(tl, sk, time, alpha, blend);
                        break;
                    case TimelineType.Sequence:
                        if (tl.target >= 0 && tl.target < sk.slots.Length) ApplySequence(tl, sk, time, blend);
                        break;
                    case TimelineType.DrawOrder:
                        if (alpha >= 0.5f || blend == MixBlend.Setup) ApplyDrawOrder(tl, sk, time, blend);
                        break;
                    case TimelineType.Ik: case TimelineType.Transform: ApplyConstraint(tl, sk, time, alpha, blend); break;
                    default: ApplyPhysics(tl, sk, lastTime, time, alpha, blend); break;
                }
            }
        }
    }

    /// <summary>Everything an animation can change on a skeleton, for mixing whole poses. The arrays are kept between frames.</summary>
    sealed class SkeletonPose
    {
        struct SlotPose { public Color4 color, dark; public string attachment, deformFor; public float[] deform; public int sequenceIndex; }

        float[] bones = new float[0], ik = new float[0], transforms = new float[0], physics = new float[0];
        Inherit[] inherit = new Inherit[0];
        IkConstraint[] ikFlags = new IkConstraint[0];
        bool[] resets = new bool[0];
        SlotPose[] slots = new SlotPose[0];
        int[] drawOrder = new int[0];

        void Fit(Skeleton sk)
        {
            if (inherit.Length != sk.bones.Length) { inherit = new Inherit[sk.bones.Length]; bones = new float[sk.bones.Length * 7]; }
            if (slots.Length != sk.slots.Length) { slots = new SlotPose[sk.slots.Length]; drawOrder = new int[sk.slots.Length]; }
            if (ikFlags.Length != sk.ik.Length)
            {
                ikFlags = new IkConstraint[sk.ik.Length]; ik = new float[sk.ik.Length * 2];
                for (int i = 0; i < ikFlags.Length; i++) ikFlags[i] = new IkConstraint();
            }
            if (transforms.Length != sk.transforms.Length * 6) transforms = new float[sk.transforms.Length * 6];
            if (resets.Length != sk.physics.Length) { resets = new bool[sk.physics.Length]; physics = new float[sk.physics.Length * 7]; }
        }

        public void Save(Skeleton sk)
        {
            Fit(sk);
            int o = 0;
            for (int i = 0; i < sk.bones.Length; i++)
            {
                var b = sk.bones[i];
                bones[o++] = b.x; bones[o++] = b.y; bones[o++] = b.rotation; bones[o++] = b.scaleX; bones[o++] = b.scaleY; bones[o++] = b.shearX; bones[o++] = b.shearY;
                inherit[i] = b.inherit;
            }
            for (int i = 0; i < sk.slots.Length; i++)
            {
                var s = sk.slots[i];
                slots[i].color = s.color; slots[i].dark = s.dark; slots[i].attachment = s.attachment; slots[i].deformFor = s.deformFor; slots[i].sequenceIndex = s.sequenceIndex;
                if (s.deformFor == null) continue;
                if (slots[i].deform == null || slots[i].deform.Length != s.deform.Length) slots[i].deform = new float[s.deform.Length];
                Array.Copy(s.deform, slots[i].deform, s.deform.Length);
            }
            Array.Copy(sk.drawOrder, drawOrder, drawOrder.Length);
            for (int i = 0; i < sk.ik.Length; i++)
            {
                var c = sk.ik[i]; var f = ikFlags[i];
                ik[i * 2] = c.mix; ik[i * 2 + 1] = c.softness; f.bendDirection = c.bendDirection; f.compress = c.compress; f.stretch = c.stretch;
            }
            o = 0;
            for (int i = 0; i < sk.transforms.Length; i++)
            {
                var c = sk.transforms[i];
                transforms[o++] = c.mixRotate; transforms[o++] = c.mixX; transforms[o++] = c.mixY; transforms[o++] = c.mixScaleX; transforms[o++] = c.mixScaleY; transforms[o++] = c.mixShearY;
            }
            o = 0;
            for (int i = 0; i < sk.physics.Length; i++)
            {
                var c = sk.physics[i];
                physics[o++] = c.inertia; physics[o++] = c.strength; physics[o++] = c.damping; physics[o++] = c.massInverse; physics[o++] = c.wind; physics[o++] = c.gravity; physics[o++] = c.mix;
                resets[i] = c.reset;
            }
        }

        public void Restore(Skeleton sk)
        {
            int o = 0;
            for (int i = 0; i < sk.bones.Length; i++)
            {
                var b = sk.bones[i];
                b.x = bones[o++]; b.y = bones[o++]; b.rotation = bones[o++]; b.scaleX = bones[o++]; b.scaleY = bones[o++]; b.shearX = bones[o++]; b.shearY = bones[o++];
                b.inherit = inherit[i];
            }
            for (int i = 0; i < sk.slots.Length; i++)
            {
                var s = sk.slots[i];
                s.color = slots[i].color; s.dark = slots[i].dark; s.attachment = slots[i].attachment; s.deformFor = slots[i].deformFor; s.sequenceIndex = slots[i].sequenceIndex;
                if (s.deformFor == null) continue;
                if (s.deform.Length != slots[i].deform.Length) s.deform = new float[slots[i].deform.Length];
                Array.Copy(slots[i].deform, s.deform, s.deform.Length);
            }
            Array.Copy(drawOrder, sk.drawOrder, drawOrder.Length);
            for (int i = 0; i < sk.ik.Length; i++)
            {
                var c = sk.ik[i]; var f = ikFlags[i];
                c.mix = ik[i * 2]; c.softness = ik[i * 2 + 1]; c.bendDirection = f.bendDirection; c.compress = f.compress; c.stretch = f.stretch;
            }
            Mix(sk, 0); // the numbers of transform and physics constraints: all of this pose
        }

        static float Mix(float to, float from, float w) { return from + (to - from) * w; }

        void Mix(Skeleton sk, float w)
        {
            int o = 0;
            for (int i = 0; i < sk.transforms.Length; i++)
            {
                var c = sk.transforms[i];
                c.mixRotate = Mix(c.mixRotate, transforms[o++], w); c.mixX = Mix(c.mixX, transforms[o++], w); c.mixY = Mix(c.mixY, transforms[o++], w);
                c.mixScaleX = Mix(c.mixScaleX, transforms[o++], w); c.mixScaleY = Mix(c.mixScaleY, transforms[o++], w); c.mixShearY = Mix(c.mixShearY, transforms[o++], w);
            }
            o = 0;
            for (int i = 0; i < sk.physics.Length; i++)
            {
                var c = sk.physics[i];
                c.inertia = Mix(c.inertia, physics[o++], w); c.strength = Mix(c.strength, physics[o++], w); c.damping = Mix(c.damping, physics[o++], w);
                c.massInverse = Mix(c.massInverse, physics[o++], w); c.wind = Mix(c.wind, physics[o++], w); c.gravity = Mix(c.gravity, physics[o++], w); c.mix = Mix(c.mix, physics[o++], w);
                c.reset |= resets[i];
            }
        }

        /// <summary>sk = this pose + (sk - this pose) * w. Rotations take the short way; <paramref name="turns"/> remembers the way
        /// chosen at the start so it does not flip half way. Things that cannot be mixed (attachments, draw order) are sk's.</summary>
        public void MixInto(Skeleton sk, float w, ref float[] turns)
        {
            if (turns == null || turns.Length != sk.bones.Length) turns = new float[sk.bones.Length];
            int o = 0;
            for (int i = 0; i < sk.bones.Length; i++, o += 7)
            {
                var b = sk.bones[i];
                b.x = Mix(b.x, bones[o], w); b.y = Mix(b.y, bones[o + 1], w);
                float turn = b.rotation - bones[o + 2];
                turn -= (float)Math.Round((turn - turns[i]) / 360f, MidpointRounding.AwayFromZero) * 360f;
                turns[i] = turn;
                b.rotation = bones[o + 2] + turn * w;
                b.scaleX = Mix(b.scaleX, bones[o + 3], w); b.scaleY = Mix(b.scaleY, bones[o + 4], w);
                b.shearX = Mix(b.shearX, bones[o + 5], w); b.shearY = Mix(b.shearY, bones[o + 6], w);
            }
            for (int i = 0; i < sk.slots.Length; i++)
            {
                var s = sk.slots[i]; Color4 c = slots[i].color, d = slots[i].dark;
                s.color.r = Mix(s.color.r, c.r, w); s.color.g = Mix(s.color.g, c.g, w); s.color.b = Mix(s.color.b, c.b, w); s.color.a = Mix(s.color.a, c.a, w);
                s.dark.r = Mix(s.dark.r, d.r, w); s.dark.g = Mix(s.dark.g, d.g, w); s.dark.b = Mix(s.dark.b, d.b, w);
                if (s.attachment != slots[i].attachment) continue;
                bool here = s.deformFor != null, there = slots[i].deformFor != null;
                if (!here && !there) continue;
                if (here && there && (s.deform.Length != slots[i].deform.Length || s.deformFor != slots[i].deformFor)) continue;
                if (!here) // no deform is a deform of zeros
                {
                    if (s.deform.Length != slots[i].deform.Length) s.deform = new float[slots[i].deform.Length]; else Array.Clear(s.deform, 0, s.deform.Length);
                    s.deformFor = slots[i].deformFor;
                }
                for (int k = 0; k < s.deform.Length; k++) s.deform[k] = Mix(s.deform[k], there ? slots[i].deform[k] : 0, w);
            }
            for (int i = 0; i < sk.ik.Length; i++) { var c = sk.ik[i]; c.mix = Mix(c.mix, ik[i * 2], w); c.softness = Mix(c.softness, ik[i * 2 + 1], w); }
            Mix(sk, w);
        }
    }

    /// <summary>One clip of a 1D blend: the animation plays alone when the blend's value is <see cref="at"/>.</summary>
    [Serializable]
    public struct BlendClip
    {
        public string animation; public float at;
        public BlendClip(string animation, float at) { this.animation = animation; this.at = at; }
    }

    /// <summary>Track based playback with crossfades.</summary>
    public class AnimationState
    {
        public class Entry
        {
            public int animation = -1; public bool loop = true;
            public float trackTime, lastTime = -1, timeScale = 1, alpha = 1, mixTime, mixDuration, delay, animationStart, animationEnd;
            public Entry from, next;
            /// <summary>A 1D blend's animations (null for a normal entry), sorted by <see cref="blendAt"/>. See SetBlend.</summary>
            public int[] blendAnimations; public float[] blendAt; public float blendValue;
            internal float[] mixTurns, blendTurns; internal int blendPair = -1; internal bool started;
        }

        struct Options { public bool additive; public bool[] mask; }

        public readonly SkeletonData data;
        public float timeScale = 1, defaultMix = 0.2f;
        public readonly Dictionary<long, float> mixes = new Dictionary<long, float>();
        public readonly List<Entry> tracks = new List<Entry>();
        public Action<int, FiredEvent> onEvent;
        /// <summary>Called when a track's animation reaches its end: once for an animation that does not loop, every pass for one that does.</summary>
        public Action<int, Entry> onComplete;

        readonly List<Options> options = new List<Options>();
        readonly List<Entry> chain = new List<Entry>();
        readonly List<FiredEvent> events = new List<FiredEvent>();
        SkeletonPose basePose, mixed, blendStart, blendLow;

        public AnimationState(SkeletonData data) { this.data = data; }

        static long Key(int from, int to) { return ((long)from << 32) | (uint)to; }
        public void SetMix(string from, string to, float duration) { mixes[Key(data.FindAnimation(from), data.FindAnimation(to))] = duration; }
        public float MixDuration(int from, int to) { float v; return mixes.TryGetValue(Key(from, to), out v) ? v : defaultMix; }

        public Entry SetAnimation(int track, string name, bool loop)
        {
            int a = data.FindAnimation(name);
            if (a < 0) throw new ArgumentException("Animation not found: " + name);
            return SetAnimation(track, a, loop);
        }

        public Entry SetAnimation(int track, int animation, bool loop)
        {
            while (tracks.Count <= track) tracks.Add(null);
            var e = new Entry { animation = animation, loop = loop };
            if (animation >= 0) e.animationEnd = data.animations[animation].duration;
            var cur = tracks[track];
            if (cur != null)
            {
                e.mixDuration = MixDuration(cur.animation, animation);
                cur.next = null;
                while (cur.from != null && cur.mixTime <= 0 && cur.mixDuration > 0) cur = cur.from; // a crossfade that has not advanced does not show
                e.from = cur;
            }
            tracks[track] = e;
            return e;
        }

        public Entry AddAnimation(int track, string name, bool loop, float delay)
        {
            int animation = data.FindAnimation(name);
            if (animation < 0) throw new ArgumentException("Animation not found: " + name);
            if (tracks.Count <= track || tracks[track] == null) return SetAnimation(track, animation, loop);
            var last = tracks[track];
            while (last.next != null) last = last.next;
            var e = new Entry { animation = animation, loop = loop, animationEnd = data.animations[animation].duration };
            if (delay <= 0)
            {
                float d = last.animationEnd - last.animationStart;
                delay = Math.Max(0f, d + delay - MixDuration(last.animation, animation));
            }
            e.delay = delay;
            last.next = e;
            return e;
        }

        /// <summary>Fades the track out over <paramref name="mix"/> seconds, back to the pose of the tracks below it (the setup pose for track 0).</summary>
        public Entry SetEmpty(int track, float mix)
        {
            var e = SetAnimation(track, -1, false);
            e.mixDuration = Math.Max(0f, mix);
            if (e.mixDuration <= 0) e.from = null;
            return e;
        }

        /// <summary>Plays a 1D blend, for example idle at 0, walk at 1 and run at 3. The two clips around <paramref name="value"/>
        /// are mixed and kept in step. Change the value with <see cref="SetBlendValue"/>.</summary>
        public Entry SetBlend(int track, IList<BlendClip> clips, float value, bool loop = true)
        {
            var anims = new List<int>(); var at = new List<float>();
            for (int i = 0; i < clips.Count; i++)
            {
                int a = data.FindAnimation(clips[i].animation);
                if (a < 0) continue;
                int pos = at.Count;
                while (pos > 0 && at[pos - 1] > clips[i].at) pos--;
                anims.Insert(pos, a); at.Insert(pos, clips[i].at);
            }
            var e = SetAnimation(track, anims.Count > 0 ? anims[0] : -1, loop);
            if (anims.Count > 0) { e.blendAnimations = anims.ToArray(); e.blendAt = at.ToArray(); }
            e.blendValue = value;
            e.animationEnd = EntryDuration(e);
            return e;
        }

        /// <summary>Moves a blend to another value, keeping its place in the cycle.</summary>
        public void SetBlendValue(Entry e, float value)
        {
            if (e == null || e.blendAnimations == null || e.blendValue == value) return;
            float before = EntryDuration(e);
            e.blendValue = value;
            float after = EntryDuration(e);
            if (before > 0 && after > 0) { e.trackTime *= after / before; if (e.lastTime > 0) e.lastTime *= after / before; }
            e.animationEnd = after;
        }

        /// <summary>How long one pass of the entry lasts now, in seconds.</summary>
        public float EntryDuration(Entry e)
        {
            if (e.blendAnimations == null) return e.animation >= 0 && e.animation < data.animations.Count ? data.animations[e.animation].duration : 0;
            int a, b; float w;
            BlendClips(e, out a, out b, out w);
            float da = data.animations[e.blendAnimations[a]].duration;
            return da + (data.animations[e.blendAnimations[b]].duration - da) * w;
        }

        internal static void BlendClips(Entry e, out int a, out int b, out float w) // w: the weight of the second
        {
            int n = e.blendAt.Length;
            b = 0; w = 0;
            while (b < n && e.blendAt[b] <= e.blendValue) b++;
            if (b == 0) { a = 0; return; }
            if (b == n) { a = b = n - 1; return; }
            a = b - 1;
            float span = e.blendAt[b] - e.blendAt[a];
            w = span > 0 ? (e.blendValue - e.blendAt[a]) / span : 0;
        }

        Options Option(int track) { while (options.Count <= track) options.Add(new Options()); return options[track]; }
        /// <summary>An additive track adds its animations to the tracks below instead of replacing them (breathing, recoil).</summary>
        public void SetTrackAdditive(int track, bool additive) { var o = Option(track); o.additive = additive; options[track] = o; }
        /// <summary>Limits a track to some bones and the slots on them: SetTrackMask(1, "arm") animates the arm and everything below it.
        /// No names means all bones. It stays when the track's animation changes.</summary>
        public void SetTrackMask(int track, params string[] bones) { var o = Option(track); o.mask = bones != null && bones.Length > 0 ? AnimationApply.BoneMask(data, bones, true) : null; options[track] = o; }

        public void ClearTrack(int track) { if (track < tracks.Count) tracks[track] = null; }
        public void ClearTracks() { tracks.Clear(); }

        public void Update(float delta)
        {
            delta *= timeScale;
            for (int i = 0; i < tracks.Count; i++)
            {
                var t = tracks[i];
                if (t == null) continue;
                // Every clip still fading out keeps its own speed; crossfades run in real time whatever the clips' speeds are.
                for (var e = t; e != null; e = e.from)
                {
                    e.lastTime = e.trackTime;
                    e.trackTime += delta * e.timeScale;
                    if (e.from == null) break;
                    e.mixTime += delta;
                    if (e.mixTime >= e.mixDuration) e.from = null;
                }
                float length = EntryDuration(t);
                bool ended = length > 0 ? (t.loop ? Math.Floor(t.trackTime / length) > Math.Floor(t.lastTime / length) : t.lastTime < length && t.trackTime >= length)
                                        : !t.loop && !t.started && t.animation >= 0;
                t.started = true;
                if (t.next != null)
                {
                    float dur = t.animationEnd - t.animationStart;
                    if (t.trackTime >= t.next.delay || (!t.loop && t.trackTime >= dur && t.next.delay <= t.trackTime))
                    {
                        var n = t.next;
                        n.from = t;
                        n.mixDuration = MixDuration(t.animation, n.animation);
                        t.next = null;
                        tracks[i] = n;
                    }
                }
                if (ended && onComplete != null) onComplete(i, t);
            }
        }

        // scale: this clip's seconds per second of the entry
        void ApplyClip(Entry t, int animation, float scale, Skeleton sk, MixBlend blend, bool[] mask, List<FiredEvent> output)
        {
            var a = data.animations[animation];
            float dur = a.duration, track = t.trackTime * scale, last = t.lastTime < 0 ? -1 : t.lastTime * scale;
            AnimationApply.Apply(a, sk, last < 0 ? -1 : (t.loop ? last : Math.Min(last, dur)), t.loop ? track : Math.Min(track, dur), t.loop, output, t.alpha, blend, mask);
        }

        float ClipScale(Entry t, int i, float duration) { return duration > 0 ? data.animations[t.blendAnimations[i]].duration / duration : 1; }

        void ApplyEntry(Entry t, Skeleton sk, MixBlend blend, bool[] mask, List<FiredEvent> output)
        {
            if (t.animation < 0 || t.animation >= data.animations.Count) return;
            if (t.blendAnimations == null) { ApplyClip(t, t.animation, 1, sk, blend, mask, output); return; }
            int a, b; float w, dur = EntryDuration(t);
            BlendClips(t, out a, out b, out w);
            if (a == b || w <= 0) { ApplyClip(t, t.blendAnimations[a], ClipScale(t, a, dur), sk, blend, mask, output); return; }
            if (t.blendPair != a) { t.blendPair = a; if (t.blendTurns != null) Array.Clear(t.blendTurns, 0, t.blendTurns.Length); }
            if (blendStart == null) { blendStart = new SkeletonPose(); blendLow = new SkeletonPose(); }
            blendStart.Save(sk);
            ApplyClip(t, t.blendAnimations[a], ClipScale(t, a, dur), sk, blend, mask, w < 0.5f ? output : null); // the stronger clip's events
            blendLow.Save(sk);
            blendStart.Restore(sk);
            ApplyClip(t, t.blendAnimations[b], ClipScale(t, b, dur), sk, blend, mask, w < 0.5f ? null : output);
            blendLow.MixInto(sk, w, ref t.blendTurns);
        }

        public void Apply(Skeleton sk)
        {
            for (int ti = 0; ti < tracks.Count; ti++)
            {
                var t = tracks[ti];
                if (t == null) continue;
                bool additive = ti < options.Count && options[ti].additive;
                bool[] mask = ti < options.Count ? options[ti].mask : null;
                var blend = additive ? MixBlend.Add : ti == 0 ? MixBlend.First : MixBlend.Replace;
                events.Clear();
                if (t.from == null) ApplyEntry(t, sk, blend, mask, events);
                else
                {
                    // A crossfade mixes whole poses, each clip applied on its own to the pose below the track. So a bone that only the
                    // old clip moves glides back, and a crossfade that is cut short goes on from the pose it had reached.
                    if (basePose == null) { basePose = new SkeletonPose(); mixed = new SkeletonPose(); }
                    chain.Clear();
                    for (var e = t; e != null; e = e.from) chain.Add(e);
                    basePose.Save(sk);
                    for (int i = chain.Count - 1; i >= 0; i--)
                    {
                        var e = chain[i]; bool oldest = i == chain.Count - 1;
                        if (!oldest) { mixed.Save(sk); basePose.Restore(sk); }
                        ApplyEntry(e, sk, blend, mask, i == 0 ? events : null);
                        if (!oldest) mixed.MixInto(sk, e.mixDuration > 0 ? Math.Min(1f, e.mixTime / e.mixDuration) : 1f, ref e.mixTurns);
                    }
                }
                if (onEvent != null) for (int i = 0; i < events.Count; i++) onEvent(ti, events[i]);
            }
        }
    }
}
