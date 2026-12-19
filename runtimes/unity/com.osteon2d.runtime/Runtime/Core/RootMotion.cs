// Root motion: a walk or run that moves forward plays in place while the game moves the object. Engine independent.
using System;
using System.Collections.Generic;

namespace Osteon2D
{
    /// <summary>
    /// Reads one bone's travel from its translate keys in the exported animation (so it works with any animation), keeps
    /// the bone in place on the chosen axes and reports the movement for the game to apply.
    /// Call <see cref="Update"/> after <c>state.Apply(skeleton)</c> and before <c>skeleton.UpdateWorldTransform()</c>
    /// (with OsteonSkeletonAnimation: its UpdateLocal event, or the OsteonRootMotion component).
    /// </summary>
    public class RootMotion
    {
        public enum Mode
        {
            /// <summary>Only the steady travel moves the object; the bob and the push of each step stay in the pose.</summary>
            Linear,
            /// <summary>All of the bone's motion on the chosen axes moves the object; the bone holds still.</summary>
            All
        }

        public readonly AnimationState state;
        public readonly Skeleton skeleton;
        /// <summary>Bone name; null or empty picks, per animation, the first child of the root whose translate keys move (else the root).</summary>
        public string boneName;
        public bool useX = true, useY = false;
        public Mode mode = Mode.Linear;
        public int track = 0;
        /// <summary>Movement of the last Update, in skeleton units (y up).</summary>
        public float deltaX, deltaY;
        /// <summary>Movement summed since the last Take, in skeleton units (y up).</summary>
        public float pendingX, pendingY;

        struct Part { public AnimationState.Entry entry; public int animation; public float time, share, posX, posY; }
        List<Part> parts = new List<Part>(), seen = new List<Part>(); // this update's and the last one's

        public RootMotion(AnimationState state, Skeleton skeleton, string boneName = null, bool x = true, bool y = false, Mode mode = Mode.Linear)
        {
            this.state = state; this.skeleton = skeleton; this.boneName = boneName; useX = x; useY = y; this.mode = mode;
            if (!string.IsNullOrEmpty(boneName) && state.data.FindBone(boneName) < 0) throw new ArgumentException("Bone not found: " + boneName);
        }

        static bool IsTranslate(TimelineType t) { return t == TimelineType.Translate || t == TimelineType.TranslateX || t == TimelineType.TranslateY; }

        public static int DefaultBone(SkeletonData data, Animation anim)
        {
            Func<int, bool> moves = bone =>
            {
                foreach (var tl in anim.timelines)
                {
                    if (tl.target != bone || tl.keys.Length == 0 || !IsTranslate(tl.type)) continue;
                    foreach (var k in tl.keys)
                        if (Math.Abs(k.v[0] - tl.keys[0].v[0]) > 1e-3f || Math.Abs(k.v[1] - tl.keys[0].v[1]) > 1e-3f) return true;
                }
                return false;
            };
            for (int i = 1; i < data.bones.Count; i++) if (data.bones[i].parent == 0 && moves(i)) return i;
            return data.bones.Count > 0 && moves(0) ? 0 : -1;
        }

        /// <summary>The bone's translate offset at <paramref name="t"/> minus the one at 0, in its parent's space.</summary>
        public static void Travel(Animation anim, int bone, float t, out float x, out float y)
        {
            x = y = 0;
            for (int axis = 0; axis < 2; axis++)
            {
                Timeline src = null; int vi = 0;
                foreach (var tl in anim.timelines)
                {
                    if (tl.target != bone || tl.keys.Length == 0) continue;
                    if (tl.type == TimelineType.Translate) { src = tl; vi = axis; }
                    else if (tl.type == (axis == 0 ? TimelineType.TranslateX : TimelineType.TranslateY)) { src = tl; vi = 0; }
                }
                if (src == null) continue;
                float v = AnimationApply.Value(src, vi, t) - AnimationApply.Value(src, vi, 0);
                if (axis == 0) x = v; else y = v;
            }
        }

        public int BoneFor(int animation)
        {
            if (!string.IsNullOrEmpty(boneName)) return state.data.FindBone(boneName);
            return DefaultBone(state.data, state.data.animations[animation]);
        }

        /// <summary>Travel over one loop of the named animation, with the axes in use.</summary>
        public void Distance(string animation, out float x, out float y)
        {
            x = y = 0;
            int a = state.data.FindAnimation(animation);
            if (a < 0) return;
            int bone = BoneFor(a);
            if (bone < 0) return;
            Travel(state.data.animations[a], bone, state.data.animations[a].duration, out x, out y);
            if (!useX) x = 0;
            if (!useY) y = 0;
        }

        /// <summary>Units per second over one loop.</summary>
        public float Speed(string animation)
        {
            int a = state.data.FindAnimation(animation);
            if (a < 0 || state.data.animations[a].duration <= 0) return 0;
            float x, y;
            Distance(animation, out x, out y);
            return (float)Math.Sqrt(x * x + y * y) / state.data.animations[a].duration;
        }

        // The clips that make up the track's pose now, with their shares: crossfades and blends play several.
        void FindParts()
        {
            parts.Clear();
            float rest = 1;
            for (var e = track < state.tracks.Count ? state.tracks[track] : null; e != null && rest > 0; e = e.from)
            {
                float w = e.from != null && e.mixDuration > 0 ? Math.Min(1f, e.mixTime / e.mixDuration) : 1, share = rest * w * e.alpha;
                rest *= 1 - w;
                if (e.animation < 0 || e.animation >= state.data.animations.Count) continue;
                if (e.blendAnimations == null) { parts.Add(new Part { entry = e, animation = e.animation, time = e.trackTime, share = share }); continue; }
                int a, b; float bw, dur = state.EntryDuration(e);
                AnimationState.BlendClips(e, out a, out b, out bw);
                for (int k = 0; k < (a == b ? 1 : 2); k++)
                {
                    int animation = e.blendAnimations[k == 0 ? a : b];
                    parts.Add(new Part { entry = e, animation = animation, time = dur > 0 ? e.trackTime * state.data.animations[animation].duration / dur : 0, share = share * (k == 0 ? 1 - bw : bw) });
                }
            }
        }

        /// <summary>Keeps the bone in place and measures the movement since the last call (see <see cref="deltaX"/>).</summary>
        public void Update()
        {
            deltaX = deltaY = 0;
            FindParts();
            for (int i = 0; i < parts.Count; i++)
            {
                var p = parts[i];
                var anim = state.data.animations[p.animation];
                int bone = BoneFor(p.animation);
                if (bone < 0) continue;
                float dur = anim.duration, distX, distY, t = p.time, loops = 0, inX, inY;
                Travel(anim, bone, dur, out distX, out distY);
                if (p.entry.loop && dur > 0) { loops = (float)Math.Floor(t / dur); t -= loops * dur; } else t = Math.Min(t, dur);
                if (mode == Mode.Linear) { inX = dur > 0 ? distX * t / dur : 0; inY = dur > 0 ? distY * t / dur : 0; }
                else Travel(anim, bone, t, out inX, out inY);
                p.posX = loops * distX + inX; p.posY = loops * distY + inY;
                parts[i] = p;
                // A new animation starts from its own beginning; a clip that joins a running blend starts where it is.
                float fromX = 0, fromY = 0;
                foreach (var o in seen)
                {
                    if (o.entry != p.entry) continue;
                    if (o.animation == p.animation) { fromX = o.posX; fromY = o.posY; break; }
                    fromX = p.posX; fromY = p.posY;
                }
                float dx = useX ? (p.posX - fromX) * p.share : 0, dy = useY ? (p.posY - fromY) * p.share : 0;
                var b = skeleton.bones[bone];
                if (useX) b.x -= inX * p.share;
                if (useY) b.y -= inY * p.share;
                if (b.parent >= 0)
                {
                    var q = skeleton.bones[b.parent];
                    deltaX += q.a * dx + q.b * dy; deltaY += q.c * dx + q.d * dy;
                }
                else { deltaX += dx * skeleton.scaleX; deltaY += dy * skeleton.scaleY; }
            }
            var old = seen; seen = parts; parts = old;
            pendingX += deltaX; pendingY += deltaY;
        }

        /// <summary>The movement summed since the last call (skeleton units, y up), and starts the sum again.</summary>
        public void Take(out float x, out float y) { x = pendingX; y = pendingY; pendingX = pendingY = 0; }
    }
}
