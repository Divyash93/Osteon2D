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

var _seen: Array = []  # [entry, animation, position] of the last update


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


# The clips that make up the track's pose now, with their shares: crossfades and blends play several. [entry, animation, time, share]
func _parts(state: OsteonState) -> Array:
	var out: Array = []
	var anims := state.data.animations
	var rest := 1.0
	var e: OsteonState.Entry = state.tracks[track] if track < state.tracks.size() else null
	while e != null and rest > 0.0:
		var w := minf(1.0, e.mix_time / e.mix_duration) if e.from != null and e.mix_duration > 0.0 else 1.0
		var share := rest * w * e.alpha
		rest *= 1.0 - w
		if e.animation >= 0 and e.animation < anims.size():
			if e.blend_animations.is_empty():
				out.append([e, e.animation, e.track_time, share])
			else:
				var pair := OsteonState.blend_clips(e)
				var dur := state.entry_duration(e)
				for k in (1 if pair[0] == pair[1] else 2):
					var a: int = e.blend_animations[pair[k]]
					var part: float = pair[2] if k == 1 else 1.0 - pair[2]
					out.append([e, a, e.track_time * anims[a].duration / dur if dur > 0.0 else 0.0, share * part])
		e = e.from
	return out


func _on_local_updated() -> void:
	delta = Vector2.ZERO
	var state: OsteonState = sprite.get_state()
	var sk: OsteonSkeleton = sprite.skeleton
	if state == null or sk == null:
		return
	var seen: Array = []
	for p in _parts(state):
		var e: OsteonState.Entry = p[0]
		var anim := state.data.animations[p[1]]
		var bone := bone_for(p[1])
		if bone < 0:
			continue
		var dur := anim.duration
		var dist := travel(anim, bone, dur)
		var t: float = p[2]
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
		# A new animation starts from its own beginning; a clip that joins a running blend starts where it is.
		var from := Vector2.ZERO
		for o in _seen:
			if o[0] != e:
				continue
			if o[1] == p[1]:
				from = o[2]
				break
			from = pos
		seen.append([e, p[1], pos])
		var share: float = p[3]
		var d := (pos - from) * share
		if not use_x:
			d.x = 0.0
		if not use_y:
			d.y = 0.0
		var b: OsteonSkeleton.Bone = sk.bones[bone]
		if use_x:
			b.x -= in_loop.x * share
		if use_y:
			b.y -= in_loop.y * share
		# Into skeleton units with the parent's world matrix, then into Godot's y-down, flipped, scaled node space.
		var w := Vector2(d.x * sk.scale_x, d.y * sk.scale_y)
		if b.parent >= 0:
			var q: OsteonSkeleton.Bone = sk.bones[b.parent]
			w = Vector2(q.a * d.x + q.b * d.y, q.c * d.x + q.d * d.y)
		delta += sprite.transform.basis_xform(Vector2(w.x, -w.y) * sprite._flip_scale())
	_seen = seen
	pending += delta
	moved.emit(delta)
