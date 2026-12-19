class_name OsteonState
extends RefCounted
## Track based playback with crossfades, 1D blends, bone masks and additive tracks.

class Entry:
	var animation := -1
	var loop := true
	var track_time := 0.0
	var last_time := -1.0
	var time_scale := 1.0
	var alpha := 1.0
	var mix_time := 0.0
	var mix_duration := 0.0
	var delay := 0.0
	var animation_start := 0.0
	var animation_end := 0.0
	var from: Entry = null
	var next: Entry = null
	## A 1D blend's animations (empty for a normal entry), sorted by blend_at. See set_blend.
	var blend_animations := PackedInt32Array()
	var blend_at := PackedFloat64Array()
	var blend_value := 0.0
	var _mix_turns: Array = []
	var _blend_turns: Array = []
	var _blend_pair := -1
	var _started := false


## Everything an animation can change on a skeleton, for mixing whole poses.
class Pose:
	var bones := PackedFloat64Array()
	var slots: Array = []  # [color, dark, attachment, deform, deform_for, sequence_index]
	var draw_order := PackedInt32Array()
	var ik: Array = []
	var transforms: Array = []
	var physics: Array = []

	func save(sk: OsteonSkeleton) -> void:
		bones.resize(sk.bones.size() * 8)
		var o := 0
		for b in sk.bones:
			bones[o] = b.x
			bones[o + 1] = b.y
			bones[o + 2] = b.rotation
			bones[o + 3] = b.scale_x
			bones[o + 4] = b.scale_y
			bones[o + 5] = b.shear_x
			bones[o + 6] = b.shear_y
			bones[o + 7] = b.inherit
			o += 8
		slots.clear()
		for s in sk.slots:
			slots.append([s.color, s.dark, s.attachment, s.deform.duplicate(), s.deform_for, s.sequence_index])
		draw_order = sk.draw_order.duplicate()
		ik.clear()
		for c in sk.ik:
			ik.append([c.mix, c.softness, c.bend_direction, c.compress, c.stretch])
		transforms.clear()
		for c in sk.transforms:
			transforms.append([c.mix_rotate, c.mix_x, c.mix_y, c.mix_scale_x, c.mix_scale_y, c.mix_shear_y])
		physics.clear()
		for c in sk.physics:
			physics.append([c.props.duplicate(), c.reset])

	func restore(sk: OsteonSkeleton) -> void:
		var o := 0
		for b in sk.bones:
			b.x = bones[o]
			b.y = bones[o + 1]
			b.rotation = bones[o + 2]
			b.scale_x = bones[o + 3]
			b.scale_y = bones[o + 4]
			b.shear_x = bones[o + 5]
			b.shear_y = bones[o + 6]
			b.inherit = int(bones[o + 7])
			o += 8
		for i in slots.size():
			var s := sk.slots[i]
			var p: Array = slots[i]
			s.color = p[0]
			s.dark = p[1]
			s.attachment = p[2]
			s.deform = p[3].duplicate()
			s.deform_for = p[4]
			s.sequence_index = p[5]
		sk.draw_order = draw_order.duplicate()
		for i in ik.size():
			var c := sk.ik[i]
			c.mix = ik[i][0]
			c.softness = ik[i][1]
			c.bend_direction = ik[i][2]
			c.compress = ik[i][3]
			c.stretch = ik[i][4]
		_mix_transforms(sk, 0.0)
		for i in physics.size():
			sk.physics[i].props = physics[i][0].duplicate()
			sk.physics[i].reset = sk.physics[i].reset or physics[i][1]

	func _mix_transforms(sk: OsteonSkeleton, w: float) -> void:
		for i in transforms.size():
			var c := sk.transforms[i]
			var p: Array = transforms[i]
			c.mix_rotate = lerpf(p[0], c.mix_rotate, w)
			c.mix_x = lerpf(p[1], c.mix_x, w)
			c.mix_y = lerpf(p[2], c.mix_y, w)
			c.mix_scale_x = lerpf(p[3], c.mix_scale_x, w)
			c.mix_scale_y = lerpf(p[4], c.mix_scale_y, w)
			c.mix_shear_y = lerpf(p[5], c.mix_shear_y, w)

	## sk = this pose + (sk - this pose) * w. Rotations take the short way; `turns` remembers the way chosen at the start so it
	## does not flip half way. Things that cannot be mixed (attachments, draw order) are sk's.
	func mix_into(sk: OsteonSkeleton, w: float, turns: Array) -> void:
		if turns.is_empty():
			turns.resize(sk.bones.size())
			turns.fill(0.0)
		var o := 0
		for b in sk.bones:
			b.x = lerpf(bones[o], b.x, w)
			b.y = lerpf(bones[o + 1], b.y, w)
			var turn := b.rotation - bones[o + 2]
			turn -= roundf((turn - turns[b.index]) / 360.0) * 360.0
			turns[b.index] = turn
			b.rotation = bones[o + 2] + turn * w
			b.scale_x = lerpf(bones[o + 3], b.scale_x, w)
			b.scale_y = lerpf(bones[o + 4], b.scale_y, w)
			b.shear_x = lerpf(bones[o + 5], b.shear_x, w)
			b.shear_y = lerpf(bones[o + 6], b.shear_y, w)
			o += 8
		for i in slots.size():
			var s := sk.slots[i]
			var p: Array = slots[i]
			s.color = p[0].lerp(s.color, w)
			s.dark = p[1].lerp(s.dark, w)
			if s.attachment != p[2]:
				continue
			var from: PackedFloat64Array = p[3]
			var here := not s.deform.is_empty()
			var there := not from.is_empty()
			if not here and not there:
				continue
			if here and there and (s.deform.size() != from.size() or s.deform_for != p[4]):
				continue
			if not here:  # no deform is a deform of zeros
				s.deform = PackedFloat64Array()
				s.deform.resize(from.size())
				s.deform_for = p[4]
			for k in s.deform.size():
				s.deform[k] = lerpf(from[k] if there else 0.0, s.deform[k], w)
		for i in ik.size():
			sk.ik[i].mix = lerpf(ik[i][0], sk.ik[i].mix, w)
			sk.ik[i].softness = lerpf(ik[i][1], sk.ik[i].softness, w)
		_mix_transforms(sk, w)
		for i in physics.size():
			var c := sk.physics[i]
			for k in c.props.size():
				c.props[k] = lerpf(physics[i][0][k], c.props[k], w)
			c.reset = c.reset or physics[i][1]


## Emitted for every animation event the playhead passes: (track, OsteonAnim.FiredEvent).
signal event(track: int, fired: OsteonAnim.FiredEvent)
## Emitted when an animation reaches its end: once for one that does not loop, every pass for one that does.
signal completed(track: int, entry: Entry)

var data: OsteonData
var time_scale := 1.0
var default_mix := 0.2
var mixes := {}  # "from>to" -> duration
var tracks: Array = []  # of Entry or null
var _additive := {}  # track -> true
var _masks := {}  # track -> PackedByteArray
var _base := Pose.new()
var _mixed := Pose.new()
var _start := Pose.new()
var _low := Pose.new()


func _init(skeleton_data: OsteonData) -> void:
	data = skeleton_data


func set_mix(from_name: String, to_name: String, duration: float) -> void:
	mixes["%d>%d" % [data.find_animation(from_name), data.find_animation(to_name)]] = duration

func mix_duration(from_anim: int, to_anim: int) -> float:
	return mixes.get("%d>%d" % [from_anim, to_anim], default_mix)


func set_animation_by_name(track: int, anim_name: String, loop: bool) -> Entry:
	var a := data.find_animation(anim_name)
	if a < 0:
		push_error("Osteon2D: animation not found: " + anim_name)
		return null
	return set_animation(track, a, loop)


func set_animation(track: int, animation: int, loop: bool) -> Entry:
	while tracks.size() <= track:
		tracks.append(null)
	var e := Entry.new()
	e.animation = animation
	e.loop = loop
	if animation >= 0:
		e.animation_end = data.animations[animation].duration
	var cur: Entry = tracks[track]
	if cur != null:
		e.mix_duration = mix_duration(cur.animation, animation)
		cur.next = null
		while cur.from != null and cur.mix_time <= 0.0 and cur.mix_duration > 0.0:
			cur = cur.from  # a crossfade that has not advanced does not show
		e.from = cur
	tracks[track] = e
	return e


func add_animation_by_name(track: int, anim_name: String, loop: bool, delay: float) -> Entry:
	var animation := data.find_animation(anim_name)
	if animation < 0:
		push_error("Osteon2D: animation not found: " + anim_name)
		return null
	if tracks.size() <= track or tracks[track] == null:
		return set_animation(track, animation, loop)
	var last: Entry = tracks[track]
	while last.next != null:
		last = last.next
	var e := Entry.new()
	e.animation = animation
	e.loop = loop
	e.animation_end = data.animations[animation].duration
	if delay <= 0.0:
		var d := last.animation_end - last.animation_start
		delay = maxf(0.0, d + delay - mix_duration(last.animation, animation))
	e.delay = delay
	last.next = e
	return e


## Fades the track out over `mix` seconds, back to the pose of the tracks below it (the setup pose for track 0).
func set_empty(track: int, mix: float) -> Entry:
	var e := set_animation(track, -1, false)
	e.mix_duration = maxf(0.0, mix)
	if e.mix_duration <= 0.0:
		e.from = null
	return e


## Plays a 1D blend: `clips` is {animation name: position}, for example {"idle": 0.0, "walk": 1.0, "run": 3.0}. The two clips
## around `value` are mixed and kept in step. Change the value with set_blend_value().
func set_blend(track: int, clips: Dictionary, value: float, loop := true) -> Entry:
	var list: Array = []
	for n in clips:
		var a := data.find_animation(n)
		if a >= 0:
			list.append([float(clips[n]), a])
	list.sort()
	return _set_blend(track, list, value, loop)


func _set_blend(track: int, list: Array, value: float, loop: bool) -> Entry:
	var e := set_animation(track, list[0][1] if list.size() > 0 else -1, loop)
	for c in list:
		e.blend_at.append(c[0])
		e.blend_animations.append(c[1])
	e.blend_value = value
	e.animation_end = entry_duration(e)
	return e


## Moves a blend to another value, keeping its place in the cycle.
func set_blend_value(e: Entry, value: float) -> void:
	if e == null or e.blend_animations.is_empty() or e.blend_value == value:
		return
	var before := entry_duration(e)
	e.blend_value = value
	var after := entry_duration(e)
	if before > 0.0 and after > 0.0:
		e.track_time *= after / before
		if e.last_time > 0.0:
			e.last_time *= after / before
	e.animation_end = after


## How long one pass of the entry lasts now, in seconds.
func entry_duration(e: Entry) -> float:
	if e.blend_animations.is_empty():
		return data.animations[e.animation].duration if e.animation >= 0 and e.animation < data.animations.size() else 0.0
	var p := blend_clips(e)
	return lerpf(data.animations[e.blend_animations[p[0]]].duration, data.animations[e.blend_animations[p[1]]].duration, p[2])


## The two clips a blend plays now: [index, index, weight of the second].
static func blend_clips(e: Entry) -> Array:
	var n := e.blend_at.size()
	var b := 0
	while b < n and e.blend_at[b] <= e.blend_value:
		b += 1
	if b == 0:
		return [0, 0, 0.0]
	if b == n:
		return [n - 1, n - 1, 0.0]
	var span := e.blend_at[b] - e.blend_at[b - 1]
	return [b - 1, b, (e.blend_value - e.blend_at[b - 1]) / span if span > 0.0 else 0.0]


## An additive track adds its animations to the tracks below instead of replacing them (breathing, recoil).
func set_track_additive(track: int, additive: bool) -> void:
	_additive[track] = additive

## Limits a track to some bones and the slots on them: set_track_mask(1, ["arm"]) animates the arm and everything below it.
## An empty list means all bones. It stays when the track's animation changes.
func set_track_mask(track: int, bone_names: Array, children := true) -> void:
	if bone_names.is_empty():
		_masks.erase(track)
	else:
		_masks[track] = OsteonAnim.bone_mask(data, bone_names, children)


func clear_track(track: int) -> void:
	if track < tracks.size():
		tracks[track] = null

func clear_tracks() -> void:
	tracks.clear()


func update(delta: float) -> void:
	delta *= time_scale
	for i in tracks.size():
		if i >= tracks.size():
			return  # a signal cleared the tracks
		var t: Entry = tracks[i]
		if t == null:
			continue
		# Every clip still fading out keeps its own speed; crossfades run in real time whatever the clips' speeds are.
		var e := t
		while e != null:
			e.last_time = e.track_time
			e.track_time += delta * e.time_scale
			if e.from == null:
				break
			e.mix_time += delta
			if e.mix_time >= e.mix_duration:
				e.from = null
			e = e.from
		var length := entry_duration(t)
		var ended: bool
		if length <= 0.0:
			ended = not t.loop and not t._started and t.animation >= 0
		elif t.loop:
			ended = floorf(t.track_time / length) > floorf(t.last_time / length)
		else:
			ended = t.last_time < length and t.track_time >= length
		t._started = true
		if t.next != null:
			var dur := t.animation_end - t.animation_start
			if t.track_time >= t.next.delay or ((not t.loop) and t.track_time >= dur and t.next.delay <= t.track_time):
				var n := t.next
				n.from = t
				n.mix_duration = mix_duration(t.animation, n.animation)
				t.next = null
				tracks[i] = n
		if ended:
			completed.emit(i, t)


# scale: this clip's seconds per second of the entry
func _apply_clip(t: Entry, animation: int, scale: float, sk: OsteonSkeleton, blend: int, mask: PackedByteArray, events: Array) -> void:
	var a := data.animations[animation]
	var time := t.track_time * scale
	var last := -1.0 if t.last_time < 0.0 else t.last_time * scale
	if not t.loop:
		time = minf(time, a.duration)
		last = minf(last, a.duration)
	OsteonAnim.apply(a, sk, last, time, t.loop, events, t.alpha, blend, mask)


func _apply_entry(t: Entry, sk: OsteonSkeleton, blend: int, mask: PackedByteArray, events: Array) -> void:
	if t.animation < 0 or t.animation >= data.animations.size():
		return
	if t.blend_animations.is_empty():
		_apply_clip(t, t.animation, 1.0, sk, blend, mask, events)
		return
	var p := blend_clips(t)
	var dur := entry_duration(t)
	var low := t.blend_animations[p[0]]
	var high := t.blend_animations[p[1]]
	var low_scale := data.animations[low].duration / dur if dur > 0.0 else 1.0
	var w: float = p[2]
	if low == high or w <= 0.0:
		_apply_clip(t, low, low_scale, sk, blend, mask, events)
		return
	if t._blend_pair != p[0]:
		t._blend_pair = p[0]
		t._blend_turns.clear()
	_start.save(sk)
	_apply_clip(t, low, low_scale, sk, blend, mask, events if w < 0.5 else [])  # the stronger clip's events
	_low.save(sk)
	_start.restore(sk)
	_apply_clip(t, high, data.animations[high].duration / dur if dur > 0.0 else 1.0, sk, blend, mask, [] if w < 0.5 else events)
	_low.mix_into(sk, w, t._blend_turns)


func apply(sk: OsteonSkeleton) -> void:
	for ti in tracks.size():
		if ti >= tracks.size():
			return  # a signal cleared the tracks
		var t: Entry = tracks[ti]
		if t == null:
			continue
		var events: Array = []
		var mask: PackedByteArray = _masks.get(ti, PackedByteArray())
		var blend := OsteonAnim.MixBlend.FIRST if ti == 0 else OsteonAnim.MixBlend.REPLACE
		if _additive.get(ti, false):
			blend = OsteonAnim.MixBlend.ADD
		if t.from == null:
			_apply_entry(t, sk, blend, mask, events)
		else:
			# A crossfade mixes whole poses, each clip applied on its own to the pose below the track. So a bone that only the old
			# clip moves glides back, and a crossfade that is cut short goes on from the pose it had reached.
			var chain: Array[Entry] = []
			var e := t
			while e != null:
				chain.append(e)
				e = e.from
			_base.save(sk)
			for i in range(chain.size() - 1, -1, -1):
				e = chain[i]
				var oldest := i == chain.size() - 1
				if not oldest:
					_mixed.save(sk)
					_base.restore(sk)
				_apply_entry(e, sk, blend, mask, events if i == 0 else [])
				if not oldest:
					_mixed.mix_into(sk, minf(1.0, e.mix_time / e.mix_duration) if e.mix_duration > 0.0 else 1.0, e._mix_turns)
		for ev in events:
			event.emit(ti, ev)
