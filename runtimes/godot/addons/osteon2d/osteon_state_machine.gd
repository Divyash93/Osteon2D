class_name OsteonStateMachine
extends RefCounted
## A state machine made in the Osteon2D editor (name.states.json next to the exported skeleton). Play it with
## OsteonStateMachineRunner, or set states_path on an Osteon2DSprite.

class State:
	var name := ""
	var animation := ""
	var loop := true
	var speed := 1.0
	var blend_parameter := ""
	var blend: Array = []  # [position, animation name]

class Transition:
	var any_state := false
	var from := ""
	var to := ""
	var has_exit_time := false
	var exit_time := 1.0
	var mix := 0.2
	var interruptible := false
	var conditions: Array = []  # [parameter, operator, value]

var parameters := {}  # name -> default value
var states: Array[State] = []
var transitions: Array[Transition] = []
var entry := ""


static func load_file(path: String) -> OsteonStateMachine:
	if not FileAccess.file_exists(path):
		push_warning("Osteon2D: state machine file not found: " + path)
		return null
	return from_json(FileAccess.get_file_as_string(path))


static func from_json(text: String) -> OsteonStateMachine:
	return from_dictionary(JSON.parse_string(text))


static func from_dictionary(j) -> OsteonStateMachine:
	if not (j is Dictionary) or not (j.get("states") is Array):
		push_error("Osteon2D: not a state machine")
		return null
	if OsteonData._int(j, "osteonStateMachine", 1) > 1:
		push_error("Osteon2D: this state machine was made by a newer Osteon2D; update the addon")
		return null
	var m := OsteonStateMachine.new()
	m.entry = OsteonData._str(j, "entry", "")
	for p in OsteonData._dicts(j.get("parameters")):
		var v := 0.0
		if OsteonData._str(p, "type", "bool") != "trigger":
			v = 1.0 if OsteonData._bool(p, "default", false) else OsteonData._num(p, "default", 0.0)
		m.parameters[OsteonData._str(p, "name", "")] = v
	for s in OsteonData._dicts(j["states"]):
		var r := State.new()
		r.name = OsteonData._str(s, "name", "")
		r.animation = OsteonData._str(s, "animation", "")
		r.loop = OsteonData._bool(s, "loop", true)
		r.speed = OsteonData._num(s, "speed", 1.0)
		r.blend_parameter = OsteonData._str(s, "blendParameter", "")
		for c in OsteonData._dicts(s.get("blend")):
			r.blend.append([OsteonData._num(c, "at", 0.0), OsteonData._str(c, "animation", "")])
		m.states.append(r)
	for t in OsteonData._dicts(j.get("transitions")):
		var r := Transition.new()
		r.any_state = OsteonData._bool(t, "anyState", false)
		r.from = OsteonData._str(t, "from", "")
		r.to = OsteonData._str(t, "to", "")
		r.has_exit_time = t.has("exitTime")
		r.exit_time = OsteonData._num(t, "exitTime", 1.0)
		r.mix = OsteonData._num(t, "mix", 0.2)
		r.interruptible = OsteonData._bool(t, "interruptible", false)
		for c in OsteonData._dicts(t.get("conditions")):
			r.conditions.append([OsteonData._str(c, "param", ""), OsteonData._str(c, "op", "true"), OsteonData._num(c, "value", 0.0)])
		m.transitions.append(r)
	return m


func find_state(state_name: String) -> int:
	for i in states.size():
		if states[i].name == state_name:
			return i
	return -1
