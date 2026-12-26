using System;
using UnityEngine;

namespace Osteon2D
{
    /// <summary>
    /// Lets an <see cref="OsteonSkeletonAnimation"/> go limp and fall on the level's 2D colliders, react to hits and get up again.
    /// The body parts, weights and joint limits come from the Skeleton Data asset (name.ragdoll.json, made in Osteon2D).
    /// Velocities and points are in world space.
    /// </summary>
    [RequireComponent(typeof(OsteonSkeletonAnimation))]
    [AddComponentMenu("Osteon2D/Ragdoll")]
    public class OsteonRagdoll : MonoBehaviour
    {
        [Tooltip("What a falling body lands on. Colliders of this object, its parents and its children are left out.")]
        public LayerMask collisionMask = -1;
        [Tooltip("Muscles of all parts: -1 as set in Osteon2D, else 0 limp .. 1 stiff.")]
        [Range(-1f, 1f)] public float strength = -1f;
        public float gravityScale = 1f;

        /// <summary>A fallen body lies still.</summary>
        public event Action Rested;
        /// <summary>The ragdoll is over: the animation has the body back.</summary>
        public event Action Ended;

        /// <summary>The ragdoll itself, or null when the asset has none.</summary>
        public Ragdoll Ragdoll { get; private set; }
        public bool Active { get { return Ragdoll != null && Ragdoll.Active; } }

        OsteonSkeletonAnimation anim;
        Skeleton builtFor;
        readonly Collider2D[] found = new Collider2D[16];
        ContactFilter2D filter;
        Vector3 lastPosition;
        bool wasResting;
        float worldRadius = 1; // world units in one skeleton unit

        void OnEnable()
        {
            anim = GetComponent<OsteonSkeletonAnimation>();
            anim.BeforeWorldTransform += OnBeforeWorldTransform;
        }

        void OnDisable()
        {
            if (anim == null) return;
            anim.BeforeWorldTransform -= OnBeforeWorldTransform;
            anim.holdAnimation = false;
            if (anim.Skeleton != null) anim.Skeleton.overrides = null;
            Ragdoll = null; builtFor = null;
        }

        bool Ready()
        {
            if (anim == null || anim.Skeleton == null) return false;
            if (builtFor != anim.Skeleton)
            {
                builtFor = anim.Skeleton;
                var settings = anim.skeletonDataAsset.GetRagdoll();
                Ragdoll = settings != null ? new Ragdoll(anim.Skeleton.data, settings) { collide = Surface } : null;
                if (Ragdoll == null) Debug.LogWarning("[Osteon2D] '" + anim.skeletonDataAsset.name + "' has no ragdoll. Make one in Osteon2D and export again.");
            }
            return Ragdoll != null;
        }

        /// <summary>The whole body goes limp and falls. Pass the character's own velocity so it keeps its speed. The animation waits until <see cref="GetUp"/>.</summary>
        public void StartRagdoll(Vector2 velocity = default(Vector2))
        {
            if (!Ready()) return;
            Begin();
            var v = ToSkeletonVector(velocity);
            Ragdoll.Start(anim.Skeleton, v.x, v.y);
        }

        /// <summary>One part and everything below it goes limp (a broken arm); the rest stays animated.</summary>
        public void StartPart(string bone) { if (Ready()) { Begin(); Ragdoll.StartPart(anim.Skeleton, bone); } }

        /// <summary>Hit reaction: the part is knocked and the body springs back into the animation. In a fall it is only the knock.</summary>
        public void Hit(string bone, Vector2 velocity, float duration = 0.25f, float blend = 0.35f, float stiffness = 0.3f)
        {
            if (!Ready()) return;
            Begin();
            var v = ToSkeletonVector(velocity);
            Ragdoll.Hit(anim.Skeleton, bone, v.x, v.y, duration, blend, stiffness);
        }

        /// <summary>Blends the fallen pose into the animation. To get up where the body lies, first move the character to <see cref="BodyPosition"/>.</summary>
        public void GetUp(float duration = 0.4f) { if (Ragdoll != null) Ragdoll.GetUp(duration); }

        /// <summary>Ends the ragdoll; with a duration the body keeps moving while it blends into the animation.</summary>
        public void StopRagdoll(float duration = 0) { if (Ragdoll != null) Ragdoll.Stop(duration); }

        /// <summary>Where the fallen body is: the part that carries the others, usually the hips.</summary>
        public Vector2 BodyPosition
        {
            get
            {
                if (Ragdoll == null || Ragdoll.BodyCount == 0) return new Vector2(transform.position.x, transform.position.y);
                var b = anim.Skeleton.bones[Ragdoll.BodyBone(0)];
                return ToWorld(b.worldX, b.worldY);
            }
        }

        /// <summary>Takes hold of the body part at a point, for example the mouse. False when nothing loose is there. slop is in world units.</summary>
        public bool Grab(Vector2 point, float slop = 0.1f)
        {
            if (!Active) return false;
            Measure();
            var p = ToSkeleton(point);
            Ragdoll.Grab(Ragdoll.BodyAt(p.x, p.y, slop / worldRadius), p.x, p.y);
            return Ragdoll.Grabbed >= 0;
        }
        public void MoveGrab(Vector2 point) { if (Ragdoll != null) { var p = ToSkeleton(point); Ragdoll.MoveGrab(p.x, p.y); } }
        public void Release() { if (Ragdoll != null) Ragdoll.Release(); }

        void Begin() { if (!Ragdoll.Active) { lastPosition = transform.position; wasResting = false; } }

        float Scale { get { return anim.skeletonDataAsset.scale; } }
        Vector2 ToWorld(double x, double y) { var p = transform.TransformPoint(new Vector3((float)x * Scale, (float)y * Scale, 0)); return new Vector2(p.x, p.y); }
        Vector2 ToSkeleton(Vector2 p) { var l = transform.InverseTransformPoint(new Vector3(p.x, p.y, transform.position.z)); return new Vector2(l.x / Scale, l.y / Scale); }
        Vector2 ToSkeletonVector(Vector2 v) { var l = transform.InverseTransformVector(new Vector3(v.x, v.y, 0)); return new Vector2(l.x / Scale, l.y / Scale); }

        void Measure()
        {
            Vector2 o = ToWorld(0, 0), x = ToWorld(1, 0), y = ToWorld(0, 1);
            worldRadius = Mathf.Sqrt(Mathf.Abs((x.x - o.x) * (y.y - o.y) - (x.y - o.y) * (y.x - o.x)));
            if (worldRadius < 1e-9f) worldRadius = 1e-9f;
        }

        void OnBeforeWorldTransform(OsteonSkeletonAnimation a, float delta)
        {
            if (Ragdoll == null || builtFor != a.Skeleton) { a.holdAnimation = false; return; }
            bool was = Ragdoll.Active;
            if (was)
            {
                var position = transform.position;
                var moved = position - lastPosition;
                lastPosition = position;
                var step = ToSkeletonVector(new Vector2(moved.x, moved.y));
                Ragdoll.Translate(step.x, step.y);
                Measure();
                filter = new ContactFilter2D { useTriggers = false };
                filter.SetLayerMask(collisionMask);
                var down = ToSkeletonVector(new Vector2(0, -1));
                float l = Mathf.Sqrt(down.x * down.x + down.y * down.y);
                if (l > 0) { Ragdoll.gravityX = down.x / l; Ragdoll.gravityY = down.y / l; }
                Ragdoll.strength = strength; Ragdoll.gravityScale = gravityScale;
            }
            Ragdoll.Update(a.Skeleton, delta);
            a.holdAnimation = Ragdoll.Limp;
            if (was && !Ragdoll.Active && Ended != null) Ended();
            bool rests = Ragdoll.Resting;
            if (rests && !wasResting && Rested != null) Rested();
            wasResting = rests;
        }

        // The nearest surface of the level within `radius` of a point, for the ragdoll.
        bool Surface(int body, double x, double y, double radius, out double nx, out double ny, out double d)
        {
            nx = 0; ny = 1; d = 0;
            Vector2 centre = ToWorld(x, y);
            float reach = Mathf.Max(1e-4f, (float)radius * worldRadius), best = float.MaxValue;
            int count = Physics2D.OverlapCircle(centre, reach, filter, found);
            Vector2 on = centre, away = new Vector2(0, 1);
            for (int i = 0; i < count; i++)
            {
                var c = found[i];
                if (transform.IsChildOf(c.transform) || c.transform.IsChildOf(transform)) continue; // the character itself
                Vector2 p = Physics2D.ClosestPoint(centre, c);
                float dx = centre.x - p.x, dy = centre.y - p.y, distance = Mathf.Sqrt(dx * dx + dy * dy);
                if (distance > 1e-5f)
                {
                    if (distance < best) { best = distance; on = p; away = new Vector2(dx / distance, dy / distance); }
                    continue;
                }
                // The point is inside: look back at it from outside and take the nearest side.
                for (int k = 0; k < 16; k++)
                {
                    float turn = k * Mathf.PI / 8, far = reach * (k % 2 == 0 ? 2 : 6);
                    var from = new Vector2(centre.x + Mathf.Cos(turn) * far, centre.y + Mathf.Sin(turn) * far);
                    p = Physics2D.ClosestPoint(from, c);
                    float ox = from.x - p.x, oy = from.y - p.y, o = Mathf.Sqrt(ox * ox + oy * oy);
                    if (o < 1e-5f) continue;
                    float deep = -Mathf.Sqrt((p.x - centre.x) * (p.x - centre.x) + (p.y - centre.y) * (p.y - centre.y));
                    if (best >= 0 || deep > best) { best = deep; on = p; away = new Vector2(ox / o, oy / o); }
                }
            }
            if (best == float.MaxValue) return false;
            // The surface as a line in skeleton space: two of its points decide the normal, whatever the object's scale.
            Vector2 a = ToSkeleton(on), b = ToSkeleton(new Vector2(on.x - away.y * reach, on.y + away.x * reach)), outside = ToSkeleton(new Vector2(on.x + away.x * reach, on.y + away.y * reach));
            double ex = b.x - a.x, ey = b.y - a.y, length = Math.Sqrt(ex * ex + ey * ey);
            if (length < 1e-12) return false;
            nx = ey / length; ny = -ex / length;
            if (nx * (outside.x - a.x) + ny * (outside.y - a.y) < 0) { nx = -nx; ny = -ny; }
            d = nx * a.x + ny * a.y;
            return true;
        }
    }
}
