extends SceneTree
## Checks OsteonRootMotion.   godot --headless --path runtimes/godot --script res://tests/test_root_motion.gd

var checks := 0
var failures := 0

func near(what: String, expect: float, got: float, tol := 1e-3) -> void:
	checks += 1
	if absf(expect - got) > tol or is_nan(got):
		failures += 1
		print("  MISMATCH %s: expected %s got %s" % [what, expect, got])

func _initialize() -> void:
	var json := {
		"skeleton": {"spine": "4.2.00"},
		"bones": [{"name": "root"}, {"name": "ik_foot", "parent": "root"}, {"name": "hips", "parent": "root", "y": 50}],
		"slots": [], "skins": [{"name": "default", "attachments": {}}],
		"animations": {"walk": {"bones": {"hips": {"translate": [
			{"x": 0, "y": 0}, {"time": 0.25, "x": 40, "y": -8}, {"time": 0.5, "x": 60, "y": 0},
			{"time": 0.75, "x": 100, "y": -8}, {"time": 1, "x": 120, "y": 0}]}}}},
	}
	var data := OsteonData.from_json(JSON.stringify(json))
	var hips := data.find_bone("hips")
	near("default bone", hips, OsteonRootMotion.default_bone(data, data.animations[0]), 0)
	for mode in [OsteonRootMotion.Mode.LINEAR, OsteonRootMotion.Mode.ALL]:
		var sprite := Osteon2DSprite.new()
		sprite.data = data
		sprite._skeleton = OsteonSkeleton.new(data)
		sprite.skeleton = sprite._skeleton
		sprite._state = OsteonState.new(data)
		sprite._state.set_animation_by_name(0, "walk", true)
		var rm := OsteonRootMotion.new(sprite, "", true, true, mode)
		near("distance", 120, rm.distance("walk").x)
		near("speed", 120, rm.speed("walk"))
		var sk: OsteonSkeleton = sprite.skeleton
		var min_x := 1e9
		var max_x := -1e9
		for i in 105:  # 3.5 seconds
			sprite._state.update(1.0 / 30.0)
			sk.set_bones_to_setup_pose()
			sprite._state.apply(sk)
			sprite.local_updated.emit()
			sk.update_world_transform()
			min_x = minf(min_x, sk.bones[hips].x)
			max_x = maxf(max_x, sk.bones[hips].x)
		var moved := rm.take()
		near("travel", 420.0 if mode == OsteonRootMotion.Mode.LINEAR else 420.0, moved.x, 0.05)
		near("vertical (y down)", 0, moved.y, 0.05)
		near("take resets", 0, rm.take().x, 0)
		if mode == OsteonRootMotion.Mode.ALL:
			near("all: still", 0, max_x - min_x)
		else:
			checks += 1
			if max_x - min_x > 30:
				failures += 1
				print("  linear: hips wanders")
		rm.detach()
		sprite.free()
	print("%d checks, %d failures" % [checks, failures])
	quit(1 if failures > 0 else 0)
