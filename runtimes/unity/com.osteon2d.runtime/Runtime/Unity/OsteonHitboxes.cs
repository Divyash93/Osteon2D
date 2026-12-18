using System.Collections.Generic;
using UnityEngine;

namespace Osteon2D
{
    /// <summary>Hitboxes / hurtboxes of an <see cref="OsteonSkeletonAnimation"/> in Unity world space (see <see cref="Boxes"/>).</summary>
    public static class OsteonHitboxes
    {
        /// <summary>The boxes the skeleton shows now whose attachment or slot name starts with `prefix` ("hit_", "hurt_", ...; ""
        /// for all), with each polygon (x, y pairs) moved into Unity world space by the component's scale and transform.</summary>
        public static List<WorldBox> GetWorldBoxes(this OsteonSkeletonAnimation anim, string prefix = "")
        {
            var boxes = anim.Skeleton != null ? Boxes.GetBoxes(anim.Skeleton, prefix) : new List<WorldBox>();
            float s = anim.skeletonDataAsset != null ? anim.skeletonDataAsset.scale : 1;
            foreach (var b in boxes)
                for (int i = 0; i + 1 < b.polygon.Length; i += 2)
                {
                    Vector3 w = anim.transform.TransformPoint(new Vector3(b.polygon[i] * s, b.polygon[i + 1] * s, 0));
                    b.polygon[i] = w.x; b.polygon[i + 1] = w.y;
                }
            return boxes;
        }

        /// <summary>True when any box of `a` matching `prefixA` overlaps any box of `b` matching `prefixB` (e.g. "hit_" and "hurt_").</summary>
        public static bool Hits(OsteonSkeletonAnimation a, string prefixA, OsteonSkeletonAnimation b, string prefixB)
        {
            var ba = a.GetWorldBoxes(prefixA);
            if (ba.Count == 0) return false;
            var bb = b.GetWorldBoxes(prefixB);
            foreach (var x in ba) foreach (var y in bb) if (Boxes.Overlaps(x.polygon, y.polygon)) return true;
            return false;
        }
    }
}
