// Checks the hitbox helpers of the C# runtime core (Boxes.GetBoxes / Kind / Overlaps) on runtimes/tests/boxes/rig.json.
//   BoxesTest.exe <rig.json>   (compile with Runtime/Core/*.cs)
using System;
using System.IO;
using Osteon2D;

static class BoxesTest
{
    static int checks, failures;
    static void Check(string what, bool ok) { checks++; if (!ok) { failures++; Console.WriteLine("  FAIL " + what); } }
    static void Near(string what, float want, float got) { Check(what + ": expected " + want + " got " + got, Math.Abs(want - got) < 1e-3f); }
    static float[] Rect(float x0, float y0, float x1, float y1) { return new[] { x0, y0, x0, y1, x1, y1, x1, y0 }; }

    static int Main(string[] args)
    {
        var data = SkeletonData.FromJson(File.ReadAllText(args[0]));
        var sk = new Skeleton(data);
        sk.UpdateCache();
        sk.SetToSetupPose();
        sk.UpdateWorldTransform();
        Check("three boxes", Boxes.GetBoxes(sk).Count == 3);
        var hits = Boxes.GetBoxes(sk, "hit_");
        var hurts = Boxes.GetBoxes(sk, "HURT_");
        Check("one hitbox", hits.Count == 1);
        Check("hurtbox by its slot's prefix", hurts.Count == 1 && hurts[0].kind == "hurt" && hurts[0].name == "body");
        if (hits.Count == 1)
        {
            var h = hits[0];
            Check("hitbox fields", h.name == "hit_fist" && h.slot == 0 && h.kind == "hit" && h.polygon.Length == 8);
            Near("corner 0 x", 105, h.polygon[0]); Near("corner 0 y", 40, h.polygon[1]);
            Near("corner 2 x", 95, h.polygon[4]); Near("corner 2 y", 60, h.polygon[5]);
            if (hurts.Count == 1) Check("hit overlaps hurt", Boxes.Overlaps(h.polygon, hurts[0].polygon));
        }
        var punch = data.animations[data.FindAnimation("punch")];
        string on = "";
        foreach (int frame in new[] { 1, 2, 3, 4 })
        {
            sk.SetToSetupPose();
            AnimationApply.Apply(punch, sk, -1, frame / 30f, false, null, 1, MixBlend.Setup);
            sk.UpdateWorldTransform();
            on += Boxes.GetBoxes(sk, "hit_").Count;
        }
        Check("punch frames " + on, on == "0110");
        Check("Kind", Boxes.Kind("hit_a") == "hit" && Boxes.Kind("Hurt_b") == "hurt" && Boxes.Kind("PUSH_c") == "push" && Boxes.Kind("hitbox") == "");
        var a = Rect(0, 0, 10, 10);
        Check("overlap", Boxes.Overlaps(a, Rect(5, 5, 15, 15)));
        Check("apart", !Boxes.Overlaps(a, Rect(11, 0, 20, 10)));
        Check("touching", Boxes.Overlaps(a, Rect(10, 0, 20, 10)));
        Check("apart along a diagonal", !Boxes.Overlaps(new float[] { 0, 12, 12, 0, 12, 12 }, new float[] { 0, 0, 5.9f, 0, 0, 5.9f }));
        Console.WriteLine(checks + " checks, " + failures + " failures");
        return failures > 0 ? 1 : 0;
    }
}
