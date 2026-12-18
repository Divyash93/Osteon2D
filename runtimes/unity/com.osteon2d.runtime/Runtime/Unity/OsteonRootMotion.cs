using UnityEngine;

namespace Osteon2D
{
    /// <summary>
    /// Root motion for an <see cref="OsteonSkeletonAnimation"/>: the animation plays in place and this component moves
    /// the GameObject by the bone's travel instead. Turn moveTransform off to read <see cref="Take"/> yourself, for
    /// example to move a Rigidbody2D or feed a character controller.
    /// </summary>
    [RequireComponent(typeof(OsteonSkeletonAnimation))]
    public class OsteonRootMotion : MonoBehaviour
    {
        [Tooltip("Bone that carries the body (hips or root). Empty: the first child of the root that moves.")]
        public string boneName = "";
        public bool useX = true, useY = false;
        public RootMotion.Mode mode = RootMotion.Mode.Linear;
        public int track = 0;
        [Tooltip("Move this transform every frame. Off: read Take() and move the object yourself.")]
        public bool moveTransform = true;

        OsteonSkeletonAnimation anim;
        RootMotion motion;
        float pendingX, pendingY;

        void OnEnable()
        {
            anim = GetComponent<OsteonSkeletonAnimation>();
            anim.UpdateLocal += OnUpdateLocal;
        }

        void OnDisable() { if (anim != null) anim.UpdateLocal -= OnUpdateLocal; motion = null; }

        void OnUpdateLocal(OsteonSkeletonAnimation a)
        {
            if (a.Skeleton == null || a.State == null) return;
            if (motion == null || motion.skeleton != a.Skeleton || motion.state != a.State)
                motion = new RootMotion(a.State, a.Skeleton, string.IsNullOrEmpty(boneName) ? null : boneName, useX, useY, mode);
            motion.boneName = string.IsNullOrEmpty(boneName) ? null : boneName;
            motion.useX = useX; motion.useY = useY; motion.mode = mode; motion.track = track;
            motion.Update();
            float s = a.skeletonDataAsset != null ? a.skeletonDataAsset.scale : 1;
            Vector3 a0 = transform.TransformPoint(new Vector3(0, 0, 0)), a1 = transform.TransformPoint(new Vector3(motion.deltaX * s, motion.deltaY * s, 0));
            float dx = a1.x - a0.x, dy = a1.y - a0.y;
            if (moveTransform) { var p = transform.position; p.x += dx; p.y += dy; transform.position = p; }
            else { pendingX += dx; pendingY += dy; }
        }

        /// <summary>The movement (world units) summed since the last call when moveTransform is off, and starts the sum again.</summary>
        public Vector2 Take() { var p = new Vector2(pendingX, pendingY); pendingX = pendingY = 0; return p; }
    }
}
