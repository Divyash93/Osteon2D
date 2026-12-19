// State machines made in the Osteon2D editor (<name>.states.json). Engine independent.
using System;
using System.Collections.Generic;

namespace Osteon2D
{
    public class StateMachine
    {
        public class Parameter { public string name, type; public float defaultValue; }
        public class State { public string name, animation; public bool loop = true; public float speed = 1; public string blendParameter; public BlendClip[] blend; }
        public class Condition { public string param, op; public float value; }
        public class Transition
        {
            public bool anyState; public string from, to; public bool hasExitTime; public float exitTime = 1, mix = 0.2f; public bool interruptible;
            public Condition[] conditions;
        }

        public readonly List<Parameter> parameters = new List<Parameter>();
        public readonly List<State> states = new List<State>();
        public readonly List<Transition> transitions = new List<Transition>();
        public string entry = "";

        public int FindState(string name) { for (int i = 0; i < states.Count; i++) if (states[i].name == name) return i; return -1; }

        static List<object> List(Dictionary<string, object> d, string key) { object v; return (d != null && d.TryGetValue(key, out v) ? MiniJson.Arr(v) : null) ?? new List<object>(); }

        public static StateMachine FromJson(string json) { return FromObject(MiniJson.Obj(MiniJson.Parse(json))); }

        public static StateMachine FromObject(Dictionary<string, object> j)
        {
            if (j == null || !j.ContainsKey("states")) throw new FormatException("Not a state machine");
            if (MiniJson.Int(j, "osteonStateMachine", 1) > 1) throw new NotSupportedException("This state machine was made by a newer Osteon2D; update the runtime");
            var m = new StateMachine { entry = MiniJson.Str(j, "entry", "") };
            foreach (var o in List(j, "parameters"))
            {
                var p = MiniJson.Obj(o);
                var r = new Parameter { name = MiniJson.Str(p, "name", ""), type = MiniJson.Str(p, "type", "bool") };
                if (r.type != "trigger") r.defaultValue = MiniJson.Bool(p, "default", false) ? 1 : MiniJson.Num(p, "default", 0);
                m.parameters.Add(r);
            }
            foreach (var o in List(j, "states"))
            {
                var s = MiniJson.Obj(o);
                var r = new State { name = MiniJson.Str(s, "name", ""), animation = MiniJson.Str(s, "animation", ""), loop = MiniJson.Bool(s, "loop", true),
                                    speed = MiniJson.Num(s, "speed", 1), blendParameter = MiniJson.Str(s, "blendParameter", "") };
                var clips = new List<BlendClip>();
                foreach (var c in List(s, "blend")) { var cj = MiniJson.Obj(c); clips.Add(new BlendClip(MiniJson.Str(cj, "animation", ""), MiniJson.Num(cj, "at", 0))); }
                r.blend = clips.ToArray();
                m.states.Add(r);
            }
            foreach (var o in List(j, "transitions"))
            {
                var t = MiniJson.Obj(o);
                var r = new Transition { anyState = MiniJson.Bool(t, "anyState", false), from = MiniJson.Str(t, "from", ""), to = MiniJson.Str(t, "to", ""),
                                         hasExitTime = MiniJson.Has(t, "exitTime"), exitTime = MiniJson.Num(t, "exitTime", 1), mix = MiniJson.Num(t, "mix", 0.2f),
                                         interruptible = MiniJson.Bool(t, "interruptible", false) };
                var conditions = new List<Condition>();
                foreach (var c in List(t, "conditions")) { var cj = MiniJson.Obj(c); conditions.Add(new Condition { param = MiniJson.Str(cj, "param", ""), op = MiniJson.Str(cj, "op", "true"), value = MiniJson.Num(cj, "value", 0) }); }
                r.conditions = conditions.ToArray();
                m.transitions.Add(r);
            }
            return m;
        }
    }

    /// <summary>
    /// Plays a <see cref="StateMachine"/> on track 0 of an <see cref="AnimationState"/>. Set parameters, then call
    /// Update(delta, state) instead of state.Update(delta).
    /// </summary>
    public class StateMachineRunner
    {
        public readonly StateMachine machine;
        /// <summary>Called with the state's name when it starts or ends.</summary>
        public Action<string> onEnter, onExit;
        public string CurrentState { get; private set; }
        public string PreviousState { get; private set; }

        readonly Dictionary<string, float> values = new Dictionary<string, float>();
        StateMachine.Transition transition;
        float phase, prevPhase;
        bool started;

        public StateMachineRunner(StateMachine machine) { this.machine = machine; Reset(); }

        /// <summary>Parameter defaults, triggers unset, and back to the entry state on the next Update.</summary>
        public void Reset()
        {
            values.Clear();
            foreach (var p in machine.parameters) values[p.name] = p.defaultValue;
            CurrentState = PreviousState = ""; transition = null; phase = 0; prevPhase = -1; started = false;
        }

        public void SetBool(string name, bool value) { values[name] = value ? 1 : 0; }
        public void SetFloat(string name, float value) { values[name] = value; }
        public void SetInt(string name, int value) { values[name] = value; }
        public void SetTrigger(string name) { values[name] = 1; }
        public void ResetTrigger(string name) { values[name] = 0; }
        /// <summary>The parameter's value now; 0 for unknown names.</summary>
        public float Value(string name) { float v; return name != null && values.TryGetValue(name, out v) ? v : 0; }

        /// <summary>0..1 through the crossfade, or -1 when none is running.</summary>
        public float TransitionProgress(AnimationState state)
        {
            var e = state.tracks.Count > 0 ? state.tracks[0] : null;
            return transition != null && e != null && e.from != null && e.mixDuration > 0 ? Math.Min(1f, e.mixTime / e.mixDuration) : -1;
        }

        static int Whole(float v) { return (int)Math.Round(v, MidpointRounding.AwayFromZero); }

        bool Passes(StateMachine.Transition t)
        {
            foreach (var c in t.conditions)
            {
                float v = Value(c.param);
                bool ok = false;
                switch (c.op)
                {
                    case "true": case "triggered": ok = v != 0; break;
                    case "false": ok = v == 0; break;
                    case ">": ok = v > c.value; break;
                    case "<": ok = v < c.value; break;
                    case "==": ok = Whole(v) == Whole(c.value); break;
                    case "!=": ok = Whole(v) != Whole(c.value); break;
                }
                if (!ok) return false;
            }
            return true;
        }

        bool ExitReached(StateMachine.Transition t, StateMachine.State s)
        {
            if (phase < 0) return true;
            if (phase < t.exitTime) return false;
            return !s.loop || Math.Floor(phase - t.exitTime) > Math.Floor(prevPhase - t.exitTime);
        }

        void Enter(int index, StateMachine.Transition by, AnimationState state)
        {
            var s = machine.states[index];
            var e = s.blend.Length > 0 ? state.SetBlend(0, s.blend, Value(s.blendParameter), s.loop) : state.SetAnimation(0, state.data.FindAnimation(s.animation), s.loop);
            e.timeScale = s.speed;
            e.mixDuration = by != null ? Math.Max(0f, by.mix) : 0;
            if (e.mixDuration <= 0) e.from = null;
            transition = e.from != null ? by : null;
            PreviousState = CurrentState;
            CurrentState = s.name;
            phase = 0; prevPhase = -1e-6f;
            if (PreviousState != "" && onExit != null) onExit(PreviousState);
            if (onEnter != null) onEnter(CurrentState);
        }

        /// <summary>Advances <paramref name="state"/> by <paramref name="delta"/> seconds, then takes at most one transition whose conditions pass.</summary>
        public void Update(float delta, AnimationState state)
        {
            int cur = machine.FindState(CurrentState);
            if (!started || cur < 0 || state.tracks.Count == 0 || state.tracks[0] == null)
            {
                if (!started || cur < 0) cur = machine.states.Count > 0 ? Math.Max(0, machine.FindState(machine.entry)) : -1;
                if (cur < 0) return;
                Enter(cur, null, state);
                started = true;
            }
            else
            {
                if (machine.states[cur].blend.Length > 0) state.SetBlendValue(state.tracks[0], Value(machine.states[cur].blendParameter));
                prevPhase = Math.Max(0f, phase);
            }
            state.Update(delta);
            var e = state.tracks.Count > 0 ? state.tracks[0] : null;
            if (e == null) return; // a callback cleared the track
            float length = state.EntryDuration(e);
            phase = length > 0 ? e.trackTime / length : -1;
            if (e.from == null) transition = null;
            if (transition != null && !transition.interruptible) return; // the crossfade finishes first
            var s = machine.states[cur];
            for (int pass = 0; pass < 2; pass++) // Any State transitions first, then the current state's, each in list order
            {
                bool any = pass == 0;
                foreach (var t in machine.transitions)
                {
                    if (t.anyState != any || (!any && t.from != CurrentState)) continue;
                    int to = machine.FindState(t.to);
                    if (to < 0 || (any && to == cur)) continue;
                    if (t.hasExitTime && !ExitReached(t, s)) continue;
                    if (!Passes(t)) continue;
                    foreach (var c in t.conditions) if (c.op == "triggered") values[c.param] = 0; // used up by the transition it fires
                    Enter(to, t, state);
                    return;
                }
            }
        }
    }
}
