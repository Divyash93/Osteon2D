// Root motion: a walk or run that moves forward plays in place while the game moves the object. Engine independent.
using System;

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

        AnimationState.Entry entry;
        float posX, posY;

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
            float[] o = new float[2];
            for (int axis = 0; axis < 2; axis++)
            {
                Timeline src = null; int vi = 0;
                foreach (var tl in anim.timelines)
                {
                    if (tl.target != bone || tl.keys.Length == 0) continue;
                    if (tl.type == TimelineType.Translate) { src = tl; vi = axis; }
                    else if (tl.type == (axis == 0 ? TimelineType.TranslateX : TimelineType.TranslateY)) { src = tl; vi = 0; }
                }
                if (src != null) o[axis] = AnimationApply.Value(src, vi, t) - AnimationApply.Value(src, vi, 0);
            }
            x = o[0]; y = o[1];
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

        /// <summary>Keeps the bone in place and measures the movement since the last call (see <see cref="deltaX"/>).</summary>
        public void Update()
        {
            deltaX = deltaY = 0;
            var e = track < state.tracks.Count ? state.tracks[track] : null;
            if (e == null || e.animation < 0 || e.animation >= state.data.animations.Count) { entry = null; return; }
            var anim = state.data.animations[e.animation];
            int bone = BoneFor(e.animation);
            if (bone < 0) { entry = null; return; }
            float dur = anim.duration, distX, distY;
            Travel(anim, bone, dur, out distX, out distY);
            float t = e.trackTime, loops = 0;
            if (e.loop && dur > 0) { loops = (float)Math.Floor(t / dur); t -= loops * dur; } else t = Math.Min(t, dur);
            float inX, inY;
            if (mode == Mode.Linear) { inX = dur > 0 ? distX * t / dur : 0; inY = dur > 0 ? distY * t / dur : 0; }
            else Travel(anim, bone, t, out inX, out inY);
            float px = loops * distX + inX, py = loops * distY + inY;
            if (e != entry) { entry = e; posX = posY = 0; }
            float dx = useX ? px - posX : 0, dy = useY ? py - posY : 0;
            posX = px; posY = py;
            var b = skeleton.bones[bone];
            if (useX) b.x -= inX;
            if (useY) b.y -= inY;
            if (b.parent >= 0)
            {
                var p = skeleton.bones[b.parent];
                deltaX = p.a * dx + p.b * dy; deltaY = p.c * dx + p.d * dy;
            }
            else { deltaX = dx * skeleton.scaleX; deltaY = dy * skeleton.scaleY; }
            pendingX += deltaX; pendingY += deltaY;
        }

        /// <summary>The movement summed since the last call (skeleton units, y up), and starts the sum again.</summary>
        public void Take(out float x, out float y) { x = pendingX; y = pendingY; pendingX = pendingY = 0; }
    }
}
