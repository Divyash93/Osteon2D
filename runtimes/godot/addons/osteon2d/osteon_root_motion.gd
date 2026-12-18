class_name OsteonRootMotion
extends RefCounted
## Root motion: a walk or run that moves forward plays in place while your game moves the node instead.
## It reads one bone's travel from its translate keys in the exported animation, so it works with any animation.
##
##   var root_motion := OsteonRootMotion.new($Osteon2DSprite, "hips")   # x only, linear
##   func _physics_process(delta):
##       velocity = root_motion.take() / delta   # or: position += root_motion.take()
##       move_and_slide()
##
## mode LINEAR moves the node by the steady travel only (the bob and the push of each step stay in the pose);
## ALL moves it by all of the bone's motion on the chosen axes. An empty bone name picks, per animation, the
## first child of the root whose translate keys move (else the root).

enum Mode { LINEAR, ALL }

## Emitted every frame the sprite advances, with that frame's movement (in the sprite's parent coordinates).
signal moved(delta: Vector2)

var sprite: Osteon2DSprite
var bone_name := ""
var use_x := true
var use_y := false
var mode := Mode.LINEAR
var track := 0
## Movement of the last frame and the sum since the last take(), in the sprite's parent coordinates.
var delta := Vector2.ZERO
var pending := Vector2.ZERO

var _entry: OsteonState.Entry = null
var _pos := Vector2.ZERO


func _init(osteon_sprite: Osteon2DSprite, bone := "", x := true, y := false, motion_mode := Mode.LINEAR, on_track := 0) -> void:
	sprite = osteon_sprite
	bone_name = bone
	use_x = x
	use_y = y
	mode = motion_mode
	track = on_track
	sprite.local_updated.connect(_on_local_updated)


## Stops following the sprite.
func detach() -> void:
	if sprite != null and sprite.local_updated.is_connected(_on_local_updated):
		sprite.local_updated.disconnect(_on_local_updated)


## The movement summed since the last call, and starts the sum again.
func take() -> Vector2:
	var p := pending
	pending = Vector2.ZERO
	return p


static func default_bone(data: OsteonData, anim: OsteonData.Anim) -> int:
	for i in range(1, data.bones.size()):
		if data.bones[i].parent == 0 and _moves(anim, i):
			return i
	return 0 if data.bones.size() > 0 and _moves(anim, 0) else -1


static func _moves(anim: OsteonData.Anim, bone: int) -> bool:
	for tl in anim.timelines:
		if tl.target != bone or tl.keys.is_empty():
			continue
		if tl.type != OsteonData.TimelineType.TRANSLATE and tl.type != OsteonData.TimelineType.TRANSLATE_X and tl.type != OsteonData.TimelineType.TRANSLATE_Y:
			continue
		for k in tl.keys:
			if absf(k.v[0] - tl.keys[0].v[0]) > 0.001 or absf(k.v[1] - tl.keys[0].v[1]) > 0.001:
				return true
	return false


## The bone's translate offset at `t` minus the one at 0, in its parent's space (y up).
static func travel(anim: OsteonData.Anim, bone: int, t: float) -> Vector2:
	var out := Vector2.ZERO
	for axis in 2:
		var src: OsteonData.Timeline = null
		var vi := 0
		for tl in anim.timelines:
			if tl.target != bone or tl.keys.is_empty():
				continue
			if tl.type == OsteonData.TimelineType.TRANSLATE:
				src = tl
				vi = axis
			elif tl.type == (OsteonData.TimelineType.TRANSLATE_X if axis == 0 else OsteonData.TimelineType.TRANSLATE_Y):
				src = tl
				vi = 0
		if src != null:
			out[axis] = OsteonAnim.value(src, vi, t) - OsteonAnim.value(src, vi, 0.0)
	return out


func bone_for(animation: int) -> int:
	var data: OsteonData = sprite.data
	if bone_name != "":
		return data.find_bone(bone_name)
	return default_bone(data, data.animations[animation])


## Travel over one loop of the named animation (skeleton units, y up), with the axes in use.
func distance(animation_name: String) -> Vector2:
	var data: OsteonData = sprite.data
	var a := data.find_animation(animation_name)
	if a < 0:
		return Vector2.ZERO
	var bone := bone_for(a)
	if bone < 0:
		return Vector2.ZERO
	var d := travel(data.animations[a], bone, data.animations[a].duration)
	return Vector2(d.x if use_x else 0.0, d.y if use_y else 0.0)


## Units per second over one loop.
func speed(animation_name: String) -> float:
	var data: OsteonData = sprite.data
	var a := data.find_animation(animation_name)
	if a < 0 or data.animations[a].duration <= 0.0:
		return 0.0
	return distance(animation_name).length() / data.animations[a].duration


func _on_local_updated() -> void:
	delta = Vector2.ZERO
	var state: OsteonState = sprite.get_state()
	var sk: OsteonSkeleton = sprite.skeleton
	if state == null or sk == null or track >= state.tracks.size() or state.tracks[track] == null:
		_entry = null
		return
	var e: OsteonState.Entry = state.tracks[track]
	var data: OsteonData = sprite.data
	if e.animation < 0 or e.animation >= data.animations.size():
		_entry = null
		return
	var anim := data.animations[e.animation]
	var bone := bone_for(e.animation)
	if bone < 0:
		_entry = null
		return
	var dur := anim.duration
	var dist := travel(anim, bone, dur)
	var t := e.track_time
	var loops := 0.0
	if e.loop and dur > 0.0:
		loops = floorf(t / dur)
		t -= loops * dur
	else:
		t = minf(t, dur)
	var in_loop: Vector2
	if mode == Mode.LINEAR:
		in_loop = dist * (t / dur) if dur > 0.0 else Vector2.ZERO
	else:
		in_loop = travel(anim, bone, t)
	var pos := dist * loops + in_loop
	if e != _entry:
		_entry = e
		_pos = Vector2.ZERO
	var d := pos - _pos
	_pos = pos
	if not use_x:
		d.x = 0.0
	if not use_y:
		d.y = 0.0
	var b: OsteonSkeleton.Bone = sk.bones[bone]
	if use_x:
		b.x -= in_loop.x
	if use_y:
		b.y -= in_loop.y
	# Into skeleton units with the parent's world matrix, then into Godot's y-down, flipped, scaled node space.
	var w := Vector2(d.x * sk.scale_x, d.y * sk.scale_y)
	if b.parent >= 0:
		var p: OsteonSkeleton.Bone = sk.bones[b.parent]
		w = Vector2(p.a * d.x + p.b * d.y, p.c * d.x + p.d * d.y)
	var local := Vector2(w.x, -w.y) * sprite._flip_scale()
	delta = sprite.transform.basis_xform(local)
	pending += delta
	moved.emit(delta)
