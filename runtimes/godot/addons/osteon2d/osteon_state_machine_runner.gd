class_name OsteonStateMachineRunner
extends RefCounted
## Plays an OsteonStateMachine on track 0 of an OsteonState. Set parameters, then call update(delta, state) instead of
## state.update(delta).

signal entered(state_name: String)
signal exited(state_name: String)

var machine: OsteonStateMachine
var current_state := ""
var previous_state := ""
var _values := {}
var _transition: OsteonStateMachine.Transition = null
var _phase := 0.0
var _prev_phase := -1.0
var _started := false


func _init(state_machine: OsteonStateMachine) -> void:
	machine = state_machine
	reset()


## Parameter defaults, triggers unset, and back to the entry state on the next update.
func reset() -> void:
	_values = machine.parameters.duplicate()
	current_state = ""
	previous_state = ""
	_transition = null
	_phase = 0.0
	_prev_phase = -1.0
	_started = false


func set_bool(parameter: String, v: bool) -> void:
	_values[parameter] = 1.0 if v else 0.0

func set_float(parameter: String, v: float) -> void:
	_values[parameter] = v

func set_int(parameter: String, v: int) -> void:
	_values[parameter] = float(v)

func set_trigger(parameter: String) -> void:
	_values[parameter] = 1.0

func reset_trigger(parameter: String) -> void:
	_values[parameter] = 0.0

## The parameter's value now; 0 for unknown names.
func get_value(parameter: String) -> float:
	return _values.get(parameter, 0.0)


## 0..1 through the crossfade, or -1 when none is running.
func transition_progress(state: OsteonState) -> float:
	var e: OsteonState.Entry = state.tracks[0] if state.tracks.size() > 0 else null
	return minf(1.0, e.mix_time / e.mix_duration) if _transition != null and e != null and e.from != null and e.mix_duration > 0.0 else -1.0


func _passes(t: OsteonStateMachine.Transition) -> bool:
	for c in t.conditions:
		var v := get_value(c[0])
		var ok := false
		match c[1]:
			"true", "triggered": ok = v != 0.0
			"false": ok = v == 0.0
			">": ok = v > c[2]
			"<": ok = v < c[2]
			"==": ok = roundf(v) == roundf(c[2])
			"!=": ok = roundf(v) != roundf(c[2])
		if not ok:
			return false
	return true


func _exit_reached(t: OsteonStateMachine.Transition, s: OsteonStateMachine.State) -> bool:
	if _phase < 0.0:
		return true
	if _phase < t.exit_time:
		return false
	return not s.loop or floorf(_phase - t.exit_time) > floorf(_prev_phase - t.exit_time)


func _enter(index: int, by: OsteonStateMachine.Transition, state: OsteonState) -> void:
	var s := machine.states[index]
	var e: OsteonState.Entry
	if s.blend.is_empty():
		e = state.set_animation(0, state.data.find_animation(s.animation), s.loop)
	else:
		var clips: Array = []
		for c in s.blend:
			var a := state.data.find_animation(c[1])
			if a < 0:
				continue
			var pos := clips.size()
			while pos > 0 and clips[pos - 1][0] > c[0]:
				pos -= 1
			clips.insert(pos, [c[0], a])
		e = state._set_blend(0, clips, get_value(s.blend_parameter), s.loop)
	e.time_scale = s.speed
	e.mix_duration = maxf(0.0, by.mix) if by != null else 0.0
	if e.mix_duration <= 0.0:
		e.from = null
	_transition = by if e.from != null else null
	previous_state = current_state
	current_state = s.name
	_phase = 0.0
	_prev_phase = -1e-6
	if previous_state != "":
		exited.emit(previous_state)
	entered.emit(current_state)


## Advances `state` by `delta` seconds, then takes at most one transition whose conditions pass.
func update(delta: float, state: OsteonState) -> void:
	var cur := machine.find_state(current_state)
	if not _started or cur < 0 or state.tracks.is_empty() or state.tracks[0] == null:
		if not _started or cur < 0:
			cur = maxi(0, machine.find_state(machine.entry)) if machine.states.size() > 0 else -1
		if cur < 0:
			return
		_enter(cur, null, state)
		_started = true
	else:
		if not machine.states[cur].blend.is_empty():
			state.set_blend_value(state.tracks[0], get_value(machine.states[cur].blend_parameter))
		_prev_phase = maxf(0.0, _phase)
	state.update(delta)
	var e: OsteonState.Entry = state.tracks[0] if state.tracks.size() > 0 else null
	if e == null:
		return  # a signal cleared the track
	var length := state.entry_duration(e)
	_phase = e.track_time / length if length > 0.0 else -1.0
	if e.from == null:
		_transition = null
	if _transition != null and not _transition.interruptible:
		return  # the crossfade finishes first
	var s := machine.states[cur]
	for any in [true, false]:  # Any State transitions first, then the current state's, each in list order
		for t in machine.transitions:
			if t.any_state != any or (not any and t.from != current_state):
				continue
			var to := machine.find_state(t.to)
			if to < 0 or (any and to == cur):
				continue
			if t.has_exit_time and not _exit_reached(t, s):
				continue
			if not _passes(t):
				continue
			for c in t.conditions:
				if c[1] == "triggered":
					_values[c[0]] = 0.0  # used up by the transition it fires
			_enter(to, t, state)
			return
