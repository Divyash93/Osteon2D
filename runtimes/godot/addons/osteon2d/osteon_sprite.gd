@tool
@icon("res://addons/osteon2d/icon.svg")
class_name Osteon2DSprite
extends Node2D
## Plays a skeleton exported from Osteon2D (Spine 4.2 JSON or an .osteon project, plus its libGDX .atlas and page images).
##
## Set `skeleton_path` and `atlas_path`, pick a `skin` and an `animation`, or drive it from code with play(), add_animation()
## and set_mix(). Bones are exposed through get_bone_position() and the Osteon2DBoneFollower node.

enum UpdateMode { PROCESS, PHYSICS, MANUAL }

## Emitted for every animation event the playhead passes.
signal animation_event(track: int, event_name: String, int_value: int, float_value: float, string_value: String)
## Emitted when a non looping animation reached its end.
signal animation_completed(track: int, animation_name: String)
## Emitted each time a looping animation starts over.
signal animation_looped(track: int, animation_name: String)
## Emitted when the state machine enters or leaves a state.
signal state_entered(state_name: String)
signal state_exited(state_name: String)
## Emitted after the pose and world transforms were updated, before drawing. Use it to move bones.
signal world_updated
## Emitted after the animations were applied, before the world transforms: change local bone transforms here
## (OsteonRootMotion does).
signal local_updated
## Emitted when a fallen body lies still, and when the ragdoll is over and the animation has the body back.
signal ragdoll_rested
signal ragdoll_ended
## Emitted after the skeleton was (re)loaded.
signal skeleton_loaded

@export_file("*.json", "*.osteon") var skeleton_path := "":
	set(v):
		skeleton_path = v
		if is_inside_tree():
			reload()
@export_file("*.atlas") var atlas_path := "":
	set(v):
		atlas_path = v
		if is_inside_tree():
			reload()
## Optional: the state machine made in Osteon2D (name.states.json). It then picks the animations; set its parameters with
## set_float(), set_bool(), set_int() and set_trigger().
@export_file("*.states.json") var states_path := "":
	set(v):
		states_path = v
		if is_inside_tree():
			reload()
## Optional: the ragdoll made in Osteon2D (name.ragdoll.json). Start it with start_ragdoll() or hit().
@export_file("*.ragdoll.json") var ragdoll_path := "":
	set(v):
		ragdoll_path = v
		if is_inside_tree():
			reload()
## What a falling body lands on. The physics bodies this node sits under (the player's own body) are left out.
@export_flags_2d_physics var ragdoll_collision_mask := 1
@export var skin := "default":
	set(v):
		skin = v
		if _skeleton != null:
			set_skin(v)
@export var animation := "":
	set(v):
		animation = v
		if _state != null and v != "":
			play(v, loop)
@export var loop := true
@export var playing := true
@export var speed_scale := 1.0
@export var update_mode: UpdateMode = UpdateMode.PROCESS
@export var flip_h := false
@export var flip_v := false
@export var clipping := true
## How much physics constraints (hair, clothes) react when this node moves in the game. 0: only to the animation.
@export_range(0.0, 1.0) var movement_physics := 1.0
## Draw bone lines in the editor and the running game (debugging).
@export var debug_bones := false:
	set(v):
		debug_bones = v
		queue_redraw()

var data: OsteonData = null
var atlas: OsteonAtlas = null
var skeleton: OsteonSkeleton = null
var _skeleton: OsteonSkeleton = null
var _state: OsteonState = null
var _builder: OsteonMeshBuilder = null
var _batch_nodes: Array[OsteonBatchNode] = []
var _materials := {}
var _overrides := {}
var _ended: Array = []  # [track, entry] of animations that ended in this update
var _machine: OsteonStateMachineRunner = null
var _ragdoll: OsteonRagdoll = null
var _ragdoll_was_resting := false
var _circle: CircleShape2D = null
var _query: PhysicsShapeQueryParameters2D = null
var _to_skeleton := Transform2D()  # global to skeleton space (y up), while a ragdoll asks for surfaces
var _to_global := Transform2D()
var _last_position := Vector2.ZERO
var _has_last_position := false


func _ready() -> void:
	reload()


## (Re)loads the skeleton and atlas from the paths and starts the initial animation.
func reload() -> void:
	data = null
	atlas = null
	_skeleton = null
	skeleton = null
	_state = null
	_ended.clear()
	_machine = null
	_ragdoll = null
	_has_last_position = false
	_clear_batches()
	if skeleton_path == "" or atlas_path == "":
		return
	if not FileAccess.file_exists(skeleton_path) or not FileAccess.file_exists(atlas_path):
		push_warning("Osteon2D: skeleton or atlas file not found (%s, %s). Exported games must include *.osteon, *.json and *.atlas in the export filters." % [skeleton_path, atlas_path])
		return
	data = OsteonData.load_file(skeleton_path)
	if data == null:
		return
	atlas = OsteonAtlas.load_file(atlas_path)
	_skeleton = OsteonSkeleton.new(data)
	skeleton = _skeleton
	_apply_flip()
	if skin != "" and data.find_skin(skin) >= 0:
		_skeleton.set_skin_by_name(skin)
	_state = OsteonState.new(data)
	_state.event.connect(_on_state_event)
	_state.completed.connect(func(track: int, entry: OsteonState.Entry) -> void: _ended.append([track, entry]))
	if states_path != "":
		var machine := OsteonStateMachine.load_file(states_path)
		if machine != null:
			_machine = OsteonStateMachineRunner.new(machine)
			_machine.entered.connect(func(n: String) -> void: state_entered.emit(n))
			_machine.exited.connect(func(n: String) -> void: state_exited.emit(n))
	if ragdoll_path != "":
		var settings := OsteonRagdoll.load_settings(ragdoll_path)
		if not settings.is_empty():
			_ragdoll = OsteonRagdoll.new(data, settings)
			_ragdoll.collide = _surface_near
	_builder = OsteonMeshBuilder.new(atlas)
	if _machine == null and animation != "" and data.find_animation(animation) >= 0:
		_state.set_animation_by_name(0, animation, loop)
	advance(0.0)
	skeleton_loaded.emit()


func _on_state_event(track: int, ev: OsteonAnim.FiredEvent) -> void:
	animation_event.emit(track, ev.name, ev.int_value, ev.float_value, ev.string_value)


func _process(delta: float) -> void:
	if update_mode == UpdateMode.PROCESS and playing:
		advance(delta)


func _physics_process(delta: float) -> void:
	if update_mode == UpdateMode.PHYSICS and playing:
		advance(delta)


## Advances the animation by `delta` seconds and refreshes what is drawn.
func advance(delta: float) -> void:
	if _skeleton == null:
		return
	var falling := _ragdoll != null and _ragdoll.active()
	if falling and _ragdoll.limp():
		pass  # nobody sees the animation: it waits, and no footsteps are heard
	elif _machine != null:
		_machine.update(delta * speed_scale, _state)
	else:
		_state.update(delta * speed_scale)
	_skeleton.update(delta * speed_scale)
	if (falling or not data.physics.is_empty()) and is_inside_tree():
		if _has_last_position:
			var step := global_transform.affine_inverse().basis_xform(global_position - _last_position) * _flip_scale()
			if falling:
				_ragdoll.translate(step.x, -step.y)
			_skeleton.physics_translate(step.x * movement_physics, -step.y * movement_physics)
		_last_position = global_position
		_has_last_position = true
	_skeleton.set_bones_to_setup_pose()
	_skeleton.set_slots_to_setup_pose()
	_state.apply(_skeleton)
	local_updated.emit()
	for slot_index in _overrides:
		_skeleton.slots[slot_index].attachment = _overrides[slot_index]
	if _ragdoll != null:
		_update_ragdoll(delta * speed_scale)
	_skeleton.update_world_transform()
	_check_completed()
	world_updated.emit()
	_rebuild()


func _check_completed() -> void:
	var ended := _ended
	_ended = []
	for item in ended:
		var e: OsteonState.Entry = item[1]
		if e.loop:
			animation_looped.emit(item[0], data.animations[e.animation].name)
		else:
			animation_completed.emit(item[0], data.animations[e.animation].name)


# ---- API ----

## The animation state (tracks, mixes), or null before a skeleton is loaded.
func get_state() -> OsteonState:
	return _state

## Plays an animation on a track, crossfading from what was playing there.
func play(animation_name: String, loop_animation := true, track := 0) -> OsteonState.Entry:
	if _state == null:
		return null
	playing = true
	return _state.set_animation_by_name(track, animation_name, loop_animation)

## Queues an animation after the current one on the track. A delay of 0 starts it when the current one ends.
func add_animation(animation_name: String, loop_animation := true, delay := 0.0, track := 0) -> OsteonState.Entry:
	if _state == null:
		return null
	return _state.add_animation_by_name(track, animation_name, loop_animation, delay)

## Plays a 1D blend: {"idle": 0.0, "walk": 1.0, "run": 3.0} mixes the two animations around `value` and keeps them in step.
## Change the value with set_blend_value().
func play_blend(clips: Dictionary, value: float, loop_animation := true, track := 0) -> OsteonState.Entry:
	if _state == null:
		return null
	playing = true
	return _state.set_blend(track, clips, value, loop_animation)

func set_blend_value(value: float, track := 0) -> void:
	if _state != null and track < _state.tracks.size():
		_state.set_blend_value(_state.tracks[track], value)

## Fades a track out over `mix` seconds, back to the tracks below it (the setup pose for track 0).
func fade_out(mix := 0.2, track := 0) -> void:
	if _state != null:
		_state.set_empty(track, mix)

## Limits a track to some bones and everything on them: set_track_mask(1, ["arm"]). An empty list means all bones.
func set_track_mask(track: int, bone_names: Array) -> void:
	if _state != null:
		_state.set_track_mask(track, bone_names)

## An additive track adds its animations to the tracks below instead of replacing them (breathing, recoil).
func set_track_additive(track: int, additive: bool) -> void:
	if _state != null:
		_state.set_track_additive(track, additive)

## The running state machine, or null (see states_path).
func get_state_machine() -> OsteonStateMachineRunner:
	return _machine

## The state machine's current state, or "".
func get_current_state() -> String:
	return _machine.current_state if _machine != null else ""

func set_bool(parameter: String, value: bool) -> void:
	if _machine != null:
		_machine.set_bool(parameter, value)

func set_float(parameter: String, value: float) -> void:
	if _machine != null:
		_machine.set_float(parameter, value)

func set_int(parameter: String, value: int) -> void:
	if _machine != null:
		_machine.set_int(parameter, value)

func set_trigger(parameter: String) -> void:
	if _machine != null:
		_machine.set_trigger(parameter)

## Stops physics motion. Call it after teleporting the character, so its hair does not whip across the screen.
func reset_physics() -> void:
	_has_last_position = false
	if _skeleton != null:
		_skeleton.reset_physics()

# ---- ragdoll (velocities and points are global, in pixels) ----

## The ragdoll itself, or null (see ragdoll_path): its strength, gravity_scale and colliders can be changed while it runs.
func get_ragdoll() -> OsteonRagdoll:
	return _ragdoll

func is_ragdoll_active() -> bool:
	return _ragdoll != null and _ragdoll.active()

## The whole body goes limp and falls, moving at `velocity`. Pass the character's own velocity so it keeps its speed.
## The animation waits until get_up() or stop_ragdoll().
func start_ragdoll(velocity := Vector2.ZERO) -> void:
	if _has_ragdoll():
		var v := _velocity_to_skeleton(velocity)
		_ragdoll.start(_skeleton, v.x, v.y)
		_watch_position()

## One part and everything below it goes limp (a broken arm); the rest stays animated.
func start_ragdoll_part(bone_name: String) -> void:
	if _has_ragdoll():
		_ragdoll.start_part(_skeleton, bone_name)
		_watch_position()

## Hit reaction: the part is knocked and the body springs back into the animation. In a fall it is only the knock.
func hit(bone_name: String, velocity: Vector2, duration := 0.25, blend := 0.35, stiffness := 0.3) -> void:
	if _has_ragdoll():
		var v := _velocity_to_skeleton(velocity)
		_ragdoll.hit(_skeleton, bone_name, v.x, v.y, duration, blend, stiffness)
		_watch_position()

## Blends the fallen pose into the animation. To get up where the body lies, first move the character there: see
## get_ragdoll_position().
func get_up(duration := 0.4) -> void:
	if _ragdoll != null:
		_ragdoll.get_up(duration)

## Ends the ragdoll; with a duration the body keeps moving while it blends into the animation.
func stop_ragdoll(duration := 0.0) -> void:
	if _ragdoll != null:
		_ragdoll.stop(duration)

## Where the fallen body is (the part that carries the others, usually the hips), global.
func get_ragdoll_position() -> Vector2:
	if _ragdoll == null or _ragdoll.body_count() == 0:
		return global_position
	var b := _skeleton.bones[_ragdoll.body_bone(0)]
	return to_global(Vector2(b.world_x, -b.world_y) * _flip_scale())

## Takes hold of the body part at a point, for example the mouse. False when nothing loose is there.
func grab_ragdoll(point: Vector2, slop := 8.0) -> bool:
	if not is_ragdoll_active():
		return false
	var p := _point_to_skeleton(point)
	_ragdoll.grab(_ragdoll.body_at(p.x, p.y, slop), p.x, p.y)
	return _ragdoll.grabbed() >= 0

func move_ragdoll_grab(point: Vector2) -> void:
	if _ragdoll != null:
		var p := _point_to_skeleton(point)
		_ragdoll.move_grab(p.x, p.y)

func release_ragdoll() -> void:
	if _ragdoll != null:
		_ragdoll.release()

func _has_ragdoll() -> bool:
	if _ragdoll == null:
		push_warning("Osteon2D: %s has no ragdoll (set its Ragdoll Path)" % name)
	return _ragdoll != null and _skeleton != null

func _watch_position() -> void:
	_ragdoll_was_resting = false
	if is_inside_tree():
		_last_position = global_position
		_has_last_position = true

func _point_to_skeleton(point: Vector2) -> Vector2:
	var p := to_local(point) * _flip_scale()
	return Vector2(p.x, -p.y)

func _velocity_to_skeleton(velocity: Vector2) -> Vector2:
	var v := global_transform.affine_inverse().basis_xform(velocity) * _flip_scale()
	return Vector2(v.x, -v.y)


func _update_ragdoll(delta: float) -> void:
	var was := _ragdoll.active()
	if was and is_inside_tree():
		var f := _flip_scale()
		_to_global = global_transform * Transform2D(Vector2(f.x, 0), Vector2(0, -f.y), Vector2.ZERO)
		_to_skeleton = _to_global.affine_inverse()
		var down := _to_skeleton.basis_xform(Vector2.DOWN).normalized()
		_ragdoll.gravity_x = down.x
		_ragdoll.gravity_y = down.y
		if _query == null:
			_circle = CircleShape2D.new()
			_query = PhysicsShapeQueryParameters2D.new()
			_query.shape = _circle
		_query.collision_mask = ragdoll_collision_mask
		var own: Array[RID] = []
		var n: Node = self
		while n != null:
			if n is CollisionObject2D:
				own.append((n as CollisionObject2D).get_rid())
			n = n.get_parent()
		_query.exclude = own
	_ragdoll.update(_skeleton, delta)
	if was and not _ragdoll.active():
		ragdoll_ended.emit()
	var rests := _ragdoll.resting()
	if rests and not _ragdoll_was_resting:
		ragdoll_rested.emit()
	_ragdoll_was_resting = rests


# The surface of the level within `radius` of a point, for the ragdoll: [nx, ny, d] in skeleton space, or null.
func _surface_near(_body: int, x: float, y: float, radius: float):
	if ragdoll_collision_mask == 0 or not is_inside_tree():
		return null
	_circle.radius = maxf(0.5, radius * sqrt(absf(_to_global.determinant())))
	_query.transform = Transform2D(0.0, _to_global * Vector2(x, y))
	var hit_info := get_world_2d().direct_space_state.get_rest_info(_query)
	if hit_info.is_empty():
		return null
	var normal := _to_global.basis_xform_inv(hit_info["normal"]).normalized()
	return [normal.x, normal.y, normal.dot(_to_skeleton * (hit_info["point"] as Vector2))]


func stop(track := 0) -> void:
	if _state != null:
		_state.clear_track(track)

## Crossfade duration in seconds between two animations (applies when switching from `from_name` to `to_name`).
func set_mix(from_name: String, to_name: String, duration: float) -> void:
	if _state != null:
		_state.set_mix(from_name, to_name, duration)

func set_default_mix(duration: float) -> void:
	if _state != null:
		_state.default_mix = duration

func get_animation_names() -> PackedStringArray:
	var out := PackedStringArray()
	if data != null:
		for a in data.animations:
			out.append(a.name)
	return out

func get_skin_names() -> PackedStringArray:
	var out := PackedStringArray()
	if data != null:
		for s in data.skins:
			out.append(s.name)
	return out

func get_bone_names() -> PackedStringArray:
	var out := PackedStringArray()
	if data != null:
		for b in data.bones:
			out.append(b.name)
	return out

func set_skin(skin_name: String) -> void:
	if _skeleton != null and _skeleton.set_skin_by_name(skin_name):
		skin = skin_name

## Forces a slot's attachment. An empty name clears the override and lets the animation decide again.
func set_attachment(slot_name: String, attachment_name: String) -> void:
	if _skeleton == null:
		return
	var i := data.find_slot(slot_name)
	if i < 0:
		push_error("Osteon2D: slot not found: " + slot_name)
		return
	if attachment_name == "":
		_overrides.erase(i)
	else:
		_overrides[i] = attachment_name

## Position of a bone's origin in this node's local space.
func get_bone_position(bone_name: String) -> Vector2:
	if _skeleton == null:
		return Vector2.ZERO
	var i := data.find_bone(bone_name)
	if i < 0:
		return Vector2.ZERO
	var b := _skeleton.bones[i]
	return Vector2(b.world_x, -b.world_y) * _flip_scale()

## World rotation of a bone in radians, in this node's local space (y down).
func get_bone_rotation(bone_name: String) -> float:
	if _skeleton == null:
		return 0.0
	var i := data.find_bone(bone_name)
	if i < 0:
		return 0.0
	var b := _skeleton.bones[i]
	var f := _flip_scale()
	return Vector2(b.a * f.x, -b.c * f.y).angle()

func _flip_scale() -> Vector2:
	return Vector2(-1.0 if flip_h else 1.0, -1.0 if flip_v else 1.0)

func _apply_flip() -> void:
	pass


# ---- drawing ----

func _clear_batches() -> void:
	for n in _batch_nodes:
		if is_instance_valid(n):
			n.queue_free()
	_batch_nodes.clear()


func _material_for(blend: int) -> CanvasItemMaterial:
	if _materials.has(blend):
		return _materials[blend]
	var m := CanvasItemMaterial.new()
	match blend:
		OsteonData.BlendMode.ADDITIVE, OsteonData.BlendMode.SCREEN:  # screen is approximated by additive blending
			m.blend_mode = CanvasItemMaterial.BLEND_MODE_ADD
		OsteonData.BlendMode.MULTIPLY:
			m.blend_mode = CanvasItemMaterial.BLEND_MODE_MUL
		_:
			m.blend_mode = CanvasItemMaterial.BLEND_MODE_MIX
	_materials[blend] = m
	return m


func _rebuild() -> void:
	_builder.use_clipping = clipping
	_builder.build(_skeleton)
	var f := _flip_scale()
	while _batch_nodes.size() < _builder.batches.size():
		var n := OsteonBatchNode.new()
		add_child(n, false, Node.INTERNAL_MODE_FRONT)
		_batch_nodes.append(n)
	for i in _batch_nodes.size():
		var n := _batch_nodes[i]
		if i < _builder.batches.size():
			var b := _builder.batches[i]
			n.batch = b
			n.texture = atlas.pages[b.page].texture
			n.material = _material_for(b.blend)
			n.scale = Vector2(f.x, -f.y)  # skeleton space has y up
			n.visible = true
			n.queue_redraw()
		else:
			n.batch = null
			n.visible = false
	if debug_bones:
		queue_redraw()


func _draw() -> void:
	if not debug_bones or _skeleton == null:
		return
	var f := _flip_scale()
	for b in _skeleton.bones:
		var from := Vector2(b.world_x, -b.world_y) * f
		var length := data.bones[b.index].length
		var tip := Vector2(b.world_x + b.a * length, -(b.world_y + b.c * length)) * f
		draw_line(from, tip, Color(1, 0.4, 0.2, 0.9), 1.5)
		draw_circle(from, 2.5, Color(0.2, 0.8, 1.0, 0.9))
