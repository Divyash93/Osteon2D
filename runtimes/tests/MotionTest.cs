// Plays the scenarios of motion_rig/scripts.json (crossfades, layers, masks, blends, state machines, physics) in the C# core and
// checks every sampled pose, event and state against the C++ engine. Also checks that playing does not make garbage.
//   MotionTest.exe <skeleton.json> <golden.json>
using System;
using System.Collections.Generic;
using System.IO;
using Osteon2D;

static class MotionTest
{
    static int failures, checks;

    static void Fail(string text) { if (++failures < 25) Console.WriteLine("  MISMATCH " + text); }
    static void Near(string what, object expect, float got)
    {
        checks++;
        float e = (float)(double)expect;
        if (!(Math.Abs(e - got) <= 5e-3f + 2e-4f * Math.Abs(e))) Fail(what + ": expected " + e + " got " + got);
    }
    static void Same(string what, string expect, string got) { checks++; if (expect != got) Fail(what + ": expected '" + expect + "' got '" + got + "'"); }
    static string Join(List<object> l) { var s = new List<string>(); foreach (var o in l) s.Add(Convert.ToString(o)); return string.Join(",", s.ToArray()); }

    static void Frame(Skeleton sk, AnimationState st, StateMachineRunner runner, float dt)
    {
        if (runner != null) runner.Update(dt, st); else st.Update(dt);
        sk.Update(dt); sk.SetToSetupPose(); st.Apply(sk); sk.UpdateWorldTransform();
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
                    case "update": for (int i = 0; i < (int)f(2); i++) Frame(sk, st, runner, f(1)); break;
                    case "sample":
                        {
                            var s = MiniJson.Obj(frames[frame]); string at = name + " frame " + frame++;
                            Same(at + " state", (string)s["state"], runner != null ? runner.CurrentState : "");
                            if (runner != null) Same(at + " last state entered", (string)s["state"], entered);
                            Same(at + " events", Join(MiniJson.Arr(s["events"])), Join(fired));
                            fired.Clear();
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
        Console.WriteLine(samples.Count + " scenarios, " + checks + " checks, " + failures + " mismatches");
        return failures == 0 ? 0 : 1;
    }
}
