extends SceneTree
## Checks the hitbox helpers (OsteonBoxes) on runtimes/tests/boxes/rig.json.
##   godot --headless --path runtimes/godot --script res://tests/test_boxes.gd -- <path to runtimes/tests/boxes/rig.json>

var checks := 0
var failures := 0


func check(what: String, ok: bool) -> void:
	checks += 1
	if not ok:
		failures += 1
		print("  FAIL ", what)


func near(what: String, want: float, got: float) -> void:
	check("%s: expected %s got %s" % [what, want, got], absf(want - got) < 1e-3)


func rect(x0: float, y0: float, x1: float, y1: float) -> PackedFloat64Array:
	return PackedFloat64Array([x0, y0, x0, y1, x1, y1, x1, y0])


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	var data := OsteonData.from_json(FileAccess.get_file_as_string(args[0]))
	if data == null:
		quit(2)
		return
	var sk := OsteonSkeleton.new(data)
	sk.update_cache()
	sk.set_to_setup_pose()
	sk.update_world_transform()

	check("three boxes in the setup pose", OsteonBoxes.get_boxes(sk).size() == 3)
	var hits := OsteonBoxes.get_boxes(sk, "hit_")
	check("one hitbox", hits.size() == 1)
	var hurts := OsteonBoxes.get_boxes(sk, "HURT_")
	check("hurtbox by its slot's prefix", hurts.size() == 1 and hurts[0]["kind"] == "hurt" and hurts[0]["name"] == "body")
	if hits.size() == 1:
		var h: Dictionary = hits[0]
		var poly: PackedFloat64Array = h["polygon"]
		check("hitbox fields", h["name"] == "hit_fist" and h["slot"] == 0 and h["kind"] == "hit" and poly.size() == 8)
		near("corner 0 x", 105, poly[0])
		near("corner 0 y", 40, poly[1])
		near("corner 2 x", 95, poly[4])
		near("corner 2 y", 60, poly[5])
		if hurts.size() == 1:
			check("the hitbox overlaps the hurtbox", OsteonBoxes.overlaps(poly, hurts[0]["polygon"]))

	var punch := data.animations[data.find_animation("punch")]
	var on := []
	for frame in [1, 2, 3, 4]:
		sk.set_to_setup_pose()
		OsteonAnim.apply(punch, sk, -1.0, frame / 30.0, false, [], 1.0, OsteonAnim.MixBlend.SETUP)
		sk.update_world_transform()
		on.append(OsteonBoxes.get_boxes(sk, "hit_").size())
	check("punch frames %s" % [on], on == [0, 1, 1, 0])

	check("box_kind", OsteonBoxes.box_kind("hit_a") == "hit" and OsteonBoxes.box_kind("Hurt_b") == "hurt" and OsteonBoxes.box_kind("hitbox") == "")
	var a := rect(0, 0, 10, 10)
	check("overlap", OsteonBoxes.overlaps(a, rect(5, 5, 15, 15)))
	check("apart", not OsteonBoxes.overlaps(a, rect(11, 0, 20, 10)))
	check("touching", OsteonBoxes.overlaps(a, rect(10, 0, 20, 10)))
	check("apart along a diagonal", not OsteonBoxes.overlaps(PackedFloat64Array([0, 12, 12, 0, 12, 12]), PackedFloat64Array([0, 0, 5.9, 0, 0, 5.9])))

	print("%d checks, %d failures" % [checks, failures])
	quit(1 if failures > 0 else 0)
