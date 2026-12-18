// Hitboxes and hurtboxes: the bounding boxes a skeleton shows right now, in world space, and a polygon overlap test.
// A box's kind comes from its name prefix: "hit_" (deals damage), "hurt_" (takes damage) or "push_" (keeps bodies apart),
// on the attachment name first, then the slot name. Osteon colours them red, blue and yellow. Engine independent.
using System;
using System.Collections.Generic;

namespace Osteon2D
{
    /// <summary>A bounding box a slot shows, in skeleton world space.</summary>
    public class WorldBox
    {
        public string name;      // attachment name
        public int slot;
        public string kind;      // "hit", "hurt", "push" or "" (no prefix)
        public float[] polygon;  // x, y pairs
    }

    public static class Boxes
    {
        /// <summary>"hit", "hurt" or "push" from a name's prefix (any case), or "".</summary>
        public static string Kind(string name)
        {
            if (string.IsNullOrEmpty(name)) return "";
            foreach (var k in new[] { "hit", "hurt", "push" })
                if (name.StartsWith(k + "_", StringComparison.OrdinalIgnoreCase)) return k;
            return "";
        }

        /// <summary>The bounding boxes the slots show in the current pose (call after UpdateWorldTransform). With a prefix such
        /// as "hit_", only boxes whose attachment or slot name starts with it (any case).</summary>
        public static List<WorldBox> GetBoxes(Skeleton sk, string prefix = "")
        {
            var outList = new List<WorldBox>();
            foreach (var slot in sk.slots)
            {
                if (string.IsNullOrEmpty(slot.attachment) || !sk.bones[slot.bone].active) continue;
                var att = sk.AttachmentFor(slot);
                if (att == null || att.type != AttachmentType.BoundingBox) continue;
                string slotName = sk.data.slots[slot.index].name;
                if (!string.IsNullOrEmpty(prefix) && !att.name.StartsWith(prefix, StringComparison.OrdinalIgnoreCase) &&
                    !slotName.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)) continue;
                var poly = BoxVertices(sk, slot, att);
                if (poly.Length < 6) continue;
                string kind = Kind(att.name);
                if (kind == "") kind = Kind(slotName);
                outList.Add(new WorldBox { name = att.name, slot = slot.index, kind = kind, polygon = poly });
            }
            return outList;
        }

        /// <summary>World vertices (x, y pairs) of a bounding box on a slot, weighted or not, with the slot's deform.</summary>
        public static float[] BoxVertices(Skeleton sk, Slot slot, Attachment att)
        {
            int count = att.worldVerticesLength;
            var outV = new float[count];
            if (att.vertices == null) return new float[0];
            var bone = sk.bones[slot.bone];
            float[] deform = null;
            if (slot.deform.Length > 0 && slot.deformFor == att.name && slot.deform.Length == att.DeformLength) deform = slot.deform;
            if (!att.IsWeighted)
            {
                float[] v = att.vertices;
                for (int i = 0; i + 1 < count && i + 1 < v.Length; i += 2)
                {
                    float vx = v[i], vy = v[i + 1];
                    if (deform != null) { vx += deform[i]; vy += deform[i + 1]; }
                    outV[i] = vx * bone.a + vy * bone.b + bone.worldX;
                    outV[i + 1] = vx * bone.c + vy * bone.d + bone.worldY;
                }
                return outV;
            }
            int b = 0, vi = 0, fi = 0;
            for (int w = 0; w < count; w += 2)
            {
                float wx = 0, wy = 0;
                int n = att.bones[b++];
                for (int k = 0; k < n; k++, vi += 3, fi += 2)
                {
                    var bn = sk.bones[att.bones[b++]];
                    float vx = att.vertices[vi], vy = att.vertices[vi + 1], weight = att.vertices[vi + 2];
                    if (deform != null) { vx += deform[fi]; vy += deform[fi + 1]; }
                    wx += (vx * bn.a + vy * bn.b + bn.worldX) * weight;
                    wy += (vx * bn.c + vy * bn.d + bn.worldY) * weight;
                }
                outV[w] = wx; outV[w + 1] = wy;
            }
            return outV;
        }

        /// <summary>True when two polygons (x, y pairs) overlap or touch: the separating axis test (exact for convex polygons).</summary>
        public static bool Overlaps(float[] a, float[] b)
        {
            if (a == null || b == null || a.Length < 6 || b.Length < 6) return false;
            return !Separated(a, a, b) && !Separated(b, a, b);
        }

        static bool Separated(float[] p, float[] a, float[] b)
        {
            int n = p.Length / 2;
            for (int i = 0; i < n; i++)
            {
                int j = (i + 1) % n;
                float ax = -(p[j * 2 + 1] - p[i * 2 + 1]), ay = p[j * 2] - p[i * 2];
                if (ax == 0 && ay == 0) continue;
                float amn, amx, bmn, bmx;
                Project(a, ax, ay, out amn, out amx);
                Project(b, ax, ay, out bmn, out bmx);
                if (amx < bmn || bmx < amn) return true;
            }
            return false;
        }

        static void Project(float[] p, float ax, float ay, out float mn, out float mx)
        {
            mn = float.MaxValue; mx = float.MinValue;
            for (int k = 0; k + 1 < p.Length; k += 2)
            {
                float d = p[k] * ax + p[k + 1] * ay;
                if (d < mn) mn = d;
                if (d > mx) mx = d;
            }
        }
    }
}
