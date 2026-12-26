extends SceneTree
## Plays the scenarios of motion_rig/scripts.json (crossfades, layers, masks, blends, state machines, physics, ragdolls) and checks every
## sampled pose, event and state against the C++ engine. The drawing code's vertices are checked too.
##   godot --headless --path runtimes/godot --script res://tests/test_motion.gd -- <skeleton.json> <golden.json>

var checks := 0
var failures := 0
var tolerance := 5e-3


func fail(text: String) -> void:
	failures += 1
	if failures < 25:
		print("  MISMATCH ", text)

func near(what: String, expect: float, got: float) -> void:
	checks += 1
	if not (absf(expect - got) <= tolerance + 2e-4 * absf(expect)):
		fail("%s: expected %s got %s" % [what, expect, got])

func same(what: String, expect: String, got: String) -> void:
	checks += 1
	if expect != got:
		fail("%s: expected '%s' got '%s'" % [what, expect, got])


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	var data := OsteonData.from_json(FileAccess.get_file_as_string(args[0]))
	for w in data.warnings:
		print("warning: ", w)
	var golden = JSON.parse_string(FileAccess.get_file_as_string(args[1]))
	for g in golden["samples"]:
		play(data, g)
	if data.find_animation("squash") >= 0:
		completed_signal(data)
	else:
		ragdoll_speed(data, golden["samples"][0]["script"])
	print("%d scenarios, %d checks, %d mismatches" % [golden["samples"].size(), checks, failures])
	quit(0 if failures == 0 and golden["samples"].size() > 0 else 1)


func play(data: OsteonData, g: Dictionary) -> void:
	var j: Dictionary = g["script"]
	var before := failures
	var sk := OsteonSkeleton.new(data)
	var st := OsteonState.new(data)
	st.default_mix = j.get("mix", st.default_mix)
	var runner: OsteonStateMachineRunner = null
	var entered := [""]
	if j.has("machine"):
		runner = OsteonStateMachineRunner.new(OsteonStateMachine.from_dictionary(j["machine"]))
		runner.entered.connect(func(n: String) -> void: entered[0] = n)
	tolerance = j.get("tolerance", 5e-3)
	var rag: OsteonRagdoll = null
	if j.has("ragdoll"):
		rag = OsteonRagdoll.new(data, j["ragdoll"])
		rag.colliders = j.get("colliders", [])
	var fired: Array = []
	st.event.connect(func(track: int, e: OsteonAnim.FiredEvent) -> void: fired.append("%d:%s" % [track, e.name]))
	var frame := 0
	for a in j["steps"]:
		match a[0]:
			"play": st.set_animation(a[1], -1 if a[2] == null else data.find_animation(a[2]), a[3])
			"queue": st.add_animation_by_name(a[1], a[2], a[3], a[4])
			"empty": st.set_empty(a[1], a[2])
			"speed": st.tracks[a[1]].time_scale = a[2]
			"alpha": st.tracks[a[1]].alpha = a[2]
			"additive": st.set_track_additive(a[1], a[2])
			"mask": st.set_track_mask(a[1], a[2])
			"blend":
				var clips := {}
				for c in a[2]:
					clips[c[0]] = c[1]
				st.set_blend(a[1], clips, a[3], a[4])
			"blendValue": st.set_blend_value(st.tracks[a[1]], a[2])
			"bool": runner.set_bool(a[1], a[2])
			"float": runner.set_float(a[1], a[2])
			"trigger": runner.set_trigger(a[1])
			"update":
				for i in int(a[2]):
					if runner != null:
						runner.update(a[1], st)
					else:
						st.update(a[1])
					sk.update(a[1])
					sk.set_to_setup_pose()
					st.apply(sk)
					if rag != null:
						rag.update(sk, a[1])
					sk.update_world_transform()
			"place":
				sk.x = a[1]
				sk.y = a[2]
				sk.scale_x = a[3]
				sk.scale_y = a[4]
			"ragStart": rag.start(sk, a[1], a[2])
			"ragPart": rag.start_part(sk, a[1])
			"ragHit": rag.hit(sk, a[1], a[2], a[3])
			"ragGetUp": rag.get_up(a[1])
			"ragStop": rag.stop(a[1])
			"ragPush": rag.push(rag.body_for(a[1]), a[2], a[3])
			"ragPushAt": rag.push_at(rag.body_for(a[1]), a[2], a[3], a[4], a[5])
			"ragGrab": rag.grab(rag.body_for(a[1]), a[2], a[3])
			"ragMoveGrab": rag.move_grab(a[1], a[2])
			"ragRelease": rag.release()
			"ragStrength": rag.strength = a[1]
			"ragGravity":
				rag.gravity_scale = a[1]
				rag.gravity_x = a[2]
				rag.gravity_y = a[3]
			"ragTranslate": rag.translate(a[1], a[2])
			"sample":
				var at := "%s frame %d" % [g["name"], frame]
				var f: Dictionary = g["frames"][frame]
				frame += 1
				same(at + " state", f["state"], runner.current_state if runner != null else "")
				if runner != null:
					same(at + " last state entered", f["state"], entered[0])
				same(at + " events", ",".join(f["events"]), ",".join(fired))
				fired.clear()
				if rag != null:
					var now := [int(rag.active()), int(rag.full()), int(rag.resting()), rag.body_at(sk.x + 20, sk.y + 60, 40)]
					for k in 4:
						same(at + " ragdoll", str(int(f["ragdoll"][k])), str(now[k]))
				sample(data, sk, f["pose"], at)
			_: fail("unknown step %s" % a[0])
	if failures > before:
		print("FAIL ", g["name"])


func sample(data: OsteonData, sk: OsteonSkeleton, pose: Dictionary, at: String) -> void:
	var matrices: Array[Transform3D] = []
	for i in sk.bones.size():
		var b := sk.bones[i]
		var got := [b.a, b.b, b.c, b.d, b.world_x, b.world_y]
		for k in 6:
			near("%s bone %s[%d]" % [at, data.bones[i].name, k], pose["bones"][i][k], got[k])
		matrices.append(Transform3D(Vector3(b.a, b.c, 0), Vector3(b.b, b.d, 0), Vector3(b.world_x, b.world_y, 0), Vector3.ZERO))
	for i in sk.draw_order.size():
		same(at + " draw order", str(int(pose["drawOrder"][i])), str(sk.draw_order[i]))
	for s in pose["slots"]:
		var slot := sk.slots[int(s["i"])]
		var where := "%s slot %d" % [at, slot.index]
		for k in 4:
			near(where + " colour", s["color"][k], slot.color[k])
		var att := sk.attachment_for(slot)
		same(where + " attachment", s.get("att", ""), att.name if att != null else "")
		if not s.has("verts") or att == null:
			continue
		var v := sk.world_vertices(slot, att)
		var drawn := sk.draw_points(slot, att, matrices)
		if v.size() != s["verts"].size() or drawn.size() * 2 != v.size():
			fail(where + " vertex count")
			continue
		for k in v.size():
			near("%s vertex %d" % [where, k], s["verts"][k], v[k])
			near("%s drawn vertex %d" % [where, k], s["verts"][k], drawn[k / 2][k % 2])


## Once for a clip that does not loop, every pass for one that does.
func completed_signal(data: OsteonData) -> void:
	var st := OsteonState.new(data)
	var ends := [0, 0]
	st.completed.connect(func(track: int, _e: OsteonState.Entry) -> void: ends[track] += 1)
	st.set_animation_by_name(0, "jump", false)
	st.set_animation_by_name(1, "run", true)
	for i in 130:  # 2.17 s: jump lasts 0.6, run 0.5
		st.update(1.0 / 60.0)
	same("completed", "[1, 4]", str(ends))


## How long one frame of a falling body takes.
func ragdoll_speed(data: OsteonData, j: Dictionary) -> void:
	var sk := OsteonSkeleton.new(data)
	var rag := OsteonRagdoll.new(data, j["ragdoll"])
	rag.colliders = j["colliders"]
	sk.set_to_setup_pose()
	sk.update_world_transform()
	rag.start(sk, 300.0)
	var spent := 0
	for i in 60:
		var from := Time.get_ticks_usec()
		rag.update(sk, 1.0 / 60.0)
		spent += Time.get_ticks_usec() - from
	print("a falling body takes %.2f ms per frame" % (spent / 60000.0))
