// Plays the scenarios of motion_rig/scripts.json (crossfades, layers, masks, blends, state machines, physics, ragdolls) in the C# core and
// checks every sampled pose, event and state against the C++ engine. Also checks that playing does not make garbage.
//   MotionTest.exe <skeleton.json> <golden.json>
using System;
using System.Collections.Generic;
using System.IO;
using Osteon2D;

static class MotionTest
{
    static int failures, checks;
    static float tolerance = 5e-3f;

    static void Fail(string text) { if (++failures < 25) Console.WriteLine("  MISMATCH " + text); }
    static void Near(string what, object expect, float got)
    {
        checks++;
        float e = (float)(double)expect;
        if (!(Math.Abs(e - got) <= tolerance + 2e-4f * Math.Abs(e))) Fail(what + ": expected " + e + " got " + got);
    }
    static void Same(string what, string expect, string got) { checks++; if (expect != got) Fail(what + ": expected '" + expect + "' got '" + got + "'"); }
    static string Join(List<object> l) { var s = new List<string>(); foreach (var o in l) s.Add(Convert.ToString(o)); return string.Join(",", s.ToArray()); }

    static void Frame(Skeleton sk, AnimationState st, StateMachineRunner runner, float dt, Ragdoll rag = null)
    {
        if (runner != null) runner.Update(dt, st); else st.Update(dt);
        sk.Update(dt); sk.SetToSetupPose(); st.Apply(sk); if (rag != null) rag.Update(sk, dt); sk.UpdateWorldTransform();
    }

    static int Main(string[] args)
    {
        var data = SkeletonData.FromJson(File.ReadAllText(args[0]));
        foreach (var w in data.warnings) Console.WriteLine("warning: " + w);
        var samples = MiniJson.Arr(MiniJson.Obj(MiniJson.Parse(File.ReadAllText(args[1])))["samples"]);
        foreach (var so in samples)
        {
            var g = MiniJson.Obj(so); var j = MiniJson.Obj(g["script"]); string name = (string)g["name"];
            int before = failures, frame = 0;
            var sk = new Skeleton(data); var st = new AnimationState(data);
            st.defaultMix = MiniJson.Num(j, "mix", st.defaultMix);
            StateMachineRunner runner = null; string entered = null;
            if (j.ContainsKey("machine")) { runner = new StateMachineRunner(StateMachine.FromObject(MiniJson.Obj(j["machine"]))); runner.onEnter = n => entered = n; }
            tolerance = MiniJson.Num(j, "tolerance", 5e-3f);
            Ragdoll rag = j.ContainsKey("ragdoll") ? new Ragdoll(data, RagdollData.FromObject(MiniJson.Obj(j["ragdoll"]))) : null;
            if (rag != null && j.ContainsKey("colliders")) foreach (var co in MiniJson.Arr(j["colliders"]))
            {
                var c = MiniJson.Obj(co); string type = (string)c["type"];
                rag.colliders.Add(new RagdollCollider { type = type == "box" ? RagdollCollider.Kind.Box : type == "circle" ? RagdollCollider.Kind.Circle : RagdollCollider.Kind.Ground,
                    x = MiniJson.Num(c, "x", 0), y = MiniJson.Num(c, "y", 0), nx = MiniJson.Num(c, "nx", 0), ny = MiniJson.Num(c, "ny", 1),
                    w = MiniJson.Num(c, "w", 0), h = MiniJson.Num(c, "h", 0), angle = MiniJson.Num(c, "angle", 0) });
            }
            var fired = new List<object>();
            st.onEvent = (track, e) => fired.Add(track + ":" + e.name);
            var frames = MiniJson.Arr(g["frames"]);
            foreach (var step in MiniJson.Arr(j["steps"]))
            {
                var a = MiniJson.Arr(step);
                Func<int, float> f = i => (float)(double)a[i];
                int tr = a.Count > 1 && a[1] is double ? (int)(double)a[1] : 0;
                switch ((string)a[0])
                {
                    case "play": st.SetAnimation(tr, a[2] == null ? -1 : data.FindAnimation((string)a[2]), (bool)a[3]); break;
                    case "queue": st.AddAnimation(tr, (string)a[2], (bool)a[3], f(4)); break;
                    case "empty": st.SetEmpty(tr, f(2)); break;
                    case "speed": st.tracks[tr].timeScale = f(2); break;
                    case "alpha": st.tracks[tr].alpha = f(2); break;
                    case "additive": st.SetTrackAdditive(tr, (bool)a[2]); break;
                    case "mask": st.SetTrackMask(tr, MiniJson.Arr(a[2]).ConvertAll(o => (string)o).ToArray()); break;
                    case "blend": st.SetBlend(tr, MiniJson.Arr(a[2]).ConvertAll(o => new BlendClip((string)MiniJson.Arr(o)[0], (float)(double)MiniJson.Arr(o)[1])), f(3), (bool)a[4]); break;
                    case "blendValue": st.SetBlendValue(st.tracks[tr], f(2)); break;
                    case "bool": runner.SetBool((string)a[1], (bool)a[2]); break;
                    case "float": runner.SetFloat((string)a[1], f(2)); break;
                    case "trigger": runner.SetTrigger((string)a[1]); break;
                    case "update": for (int i = 0; i < (int)f(2); i++) Frame(sk, st, runner, f(1), rag); break;
                    case "place": sk.x = f(1); sk.y = f(2); sk.scaleX = f(3); sk.scaleY = f(4); break;
                    case "ragStart": rag.Start(sk, f(1), f(2)); break;
                    case "ragPart": rag.StartPart(sk, (string)a[1]); break;
                    case "ragHit": rag.Hit(sk, (string)a[1], f(2), f(3)); break;
                    case "ragGetUp": rag.GetUp(f(1)); break;
                    case "ragStop": rag.Stop(f(1)); break;
                    case "ragPush": rag.Push(rag.BodyFor((string)a[1]), f(2), f(3)); break;
                    case "ragPushAt": rag.PushAt(rag.BodyFor((string)a[1]), f(2), f(3), f(4), f(5)); break;
                    case "ragGrab": rag.Grab(rag.BodyFor((string)a[1]), f(2), f(3)); break;
                    case "ragMoveGrab": rag.MoveGrab(f(1), f(2)); break;
                    case "ragRelease": rag.Release(); break;
                    case "ragStrength": rag.strength = f(1); break;
                    case "ragGravity": rag.gravityScale = f(1); rag.gravityX = f(2); rag.gravityY = f(3); break;
                    case "ragTranslate": rag.Translate(f(1), f(2)); break;
                    case "sample":
                        {
                            var s = MiniJson.Obj(frames[frame]); string at = name + " frame " + frame++;
                            Same(at + " state", (string)s["state"], runner != null ? runner.CurrentState : "");
                            if (runner != null) Same(at + " last state entered", (string)s["state"], entered);
                            Same(at + " events", Join(MiniJson.Arr(s["events"])), Join(fired));
                            fired.Clear();
                            if (rag != null) Same(at + " ragdoll", Join(MiniJson.Arr(s["ragdoll"])), (rag.Active ? 1 : 0) + "," + (rag.Full ? 1 : 0) + "," + (rag.Resting ? 1 : 0) + "," + rag.BodyAt(sk.x + 20, sk.y + 60, 40));
                            var pose = MiniJson.Obj(s["pose"]); var bones = MiniJson.Arr(pose["bones"]);
                            for (int i = 0; i < bones.Count; i++)
                            {
                                var b = sk.bones[i]; var m = MiniJson.Arr(bones[i]);
                                float[] got = { b.a, b.b, b.c, b.d, b.worldX, b.worldY };
                                for (int k = 0; k < 6; k++) Near(at + " bone " + data.bones[i].name + "[" + k + "]", m[k], got[k]);
                            }
                            Same(at + " draw order", Join(MiniJson.Arr(pose["drawOrder"])), string.Join(",", Array.ConvertAll(sk.drawOrder, x => x.ToString())));
                            foreach (var o in MiniJson.Arr(pose["slots"]))
                            {
                                var sj = MiniJson.Obj(o); var slot = sk.slots[MiniJson.Int(sj, "i", 0)]; var c = MiniJson.Arr(sj["color"]);
                                float[] got = { slot.color.r, slot.color.g, slot.color.b, slot.color.a };
                                for (int k = 0; k < 4; k++) Near(at + " slot " + slot.index + " colour " + k, c[k], got[k]);
                                var att = sk.AttachmentFor(slot);
                                Same(at + " slot " + slot.index + " attachment", MiniJson.Str(sj, "att", ""), att != null ? att.name : "");
                                if (!sj.ContainsKey("verts")) continue;
                                var verts = MiniJson.Arr(sj["verts"]); var v = new float[verts.Count];
                                if (att == null || !sk.WorldVertices(slot, att, v)) { Fail(at + " slot " + slot.index + " has no vertices"); continue; }
                                for (int k = 0; k < v.Length; k++) Near(at + " slot " + slot.index + " vertex " + k, verts[k], v[k]);
                            }
                            break;
                        }
                    default: throw new Exception("unknown step " + a[0]);
                }
            }
            if (failures > before) Console.WriteLine("FAIL " + name);
        }

        if (data.FindAnimation("squash") >= 0)
        // The completed callback: once for a clip that does not loop, every pass for one that does.
        {
            var st = new AnimationState(data); int once = 0, loops = 0;
            st.onComplete = (track, e) => { if (track == 0) once++; else loops++; };
            st.SetAnimation(0, "jump", false); st.SetAnimation(1, "run", true);
            for (int i = 0; i < 130; i++) st.Update(1f / 60); // 2.17 s: jump lasts 0.6, run 0.5
            checks += 2;
            if (once != 1) Fail("jump completed " + once + " times, not once");
            if (loops != 4) Fail("run completed " + loops + " times, not 4");
        }
        if (data.FindAnimation("squash") >= 0)
        // Playing a crossfade, a deform, a blend and physics makes no garbage once everything has its size.
        {
            var sk = new Skeleton(data); var st = new AnimationState(data) { defaultMix = 100 };
            st.SetAnimation(0, "walk", true); st.Update(0.1f);
            st.SetBlend(0, new[] { new BlendClip("idle", 0), new BlendClip("squash", 1) }, 0.4f);
            st.SetAnimation(1, "windy", true);
            for (int i = 0; i < 100; i++) Frame(sk, st, null, 0.004f);
            AppDomain.MonitoringIsEnabled = true;
            long start = AppDomain.CurrentDomain.MonitoringTotalAllocatedMemorySize;
            for (int i = 0; i < 20000; i++) Frame(sk, st, null, 0.0001f);
            GC.Collect();
            long perFrame = (AppDomain.CurrentDomain.MonitoringTotalAllocatedMemorySize - start) / 20000;
            checks++;
            if (perFrame > 64) Fail("playing allocates " + perFrame + " bytes per frame");
            else Console.WriteLine("garbage per frame: " + perFrame + " bytes");
        }
        // Neither does a fall.
        if (data.FindAnimation("squash") < 0)
        {
            var j = MiniJson.Obj(MiniJson.Obj(samples[0])["script"]); var rag = new Ragdoll(data, RagdollData.FromObject(MiniJson.Obj(j["ragdoll"])));
            var sk = new Skeleton(data); var st = new AnimationState(data);
            rag.colliders.Add(RagdollCollider.Ground(0, -14));
            st.SetAnimation(0, 0, true);
            for (int i = 0; i < 100; i++) Frame(sk, st, null, 1f / 60, rag);
            rag.Start(sk); rag.strength = 0.1f;
            for (int i = 0; i < 10; i++) Frame(sk, st, null, 1f / 60, rag);
            AppDomain.MonitoringIsEnabled = true;
            long start = AppDomain.CurrentDomain.MonitoringTotalAllocatedMemorySize;
            var watch = System.Diagnostics.Stopwatch.StartNew();
            for (int i = 0; i < 2000; i++) { if (i % 100 == 0) rag.Push(0, 300, 900); Frame(sk, st, null, 1f / 60, rag); }
            double ms = watch.Elapsed.TotalMilliseconds / 2000;
            GC.Collect();
            long perFrame = (AppDomain.CurrentDomain.MonitoringTotalAllocatedMemorySize - start) / 2000;
            checks++;
            if (perFrame > 64) Fail("a ragdoll allocates " + perFrame + " bytes per frame");
            else Console.WriteLine("ragdoll garbage per frame: " + perFrame + " bytes, " + ms.ToString("0.000") + " ms");
        }
        Console.WriteLine(samples.Count + " scenarios, " + checks + " checks, " + failures + " mismatches");
        return failures == 0 ? 0 : 1;
    }
}
