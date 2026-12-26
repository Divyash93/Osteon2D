class_name OsteonRagdoll
extends RefCounted
## Turns a posed skeleton into falling body parts and back. The same small solver as in the Osteon editor and every other
## runtime: fixed steps, no physics engine, the same fall everywhere. Osteon2DSprite drives one for you (ragdoll_path,
## start_ragdoll); by hand:
##   var rag := OsteonRagdoll.new(data, OsteonRagdoll.load_settings("res://hero.ragdoll.json"))
##   rag.colliders.append({"type": "ground", "x": 0, "y": 0, "nx": 0, "ny": 1})
##   rag.start(skeleton)
##   every frame: skeleton.update(dt); skeleton.set_to_setup_pose(); state.apply(skeleton); rag.update(skeleton, dt);
##   skeleton.update_world_transform()
##   rag.get_up(0.4)
## Units are the skeleton's, y up. Colliders (skeleton world space): {"type": "ground", x, y, nx, ny},
## {"type": "box", x, y, w, h, angle}, {"type": "circle", x, y, w (the radius)}.

const STEP := 1.0 / 60.0
const MAX_STEPS := 5
const REST_SECONDS := 0.5
const LIMIT_RETURN := 6.0
const MUSCLE := 60.0
const GRIP := 120.0
const DEG := PI / 180.0

class Part:
	var bone := 0
	var parent := -1
	var shape := "capsule"
	var ox_ := 0.0  # the shape: centre, turn, size
	var oy_ := 0.0
	var turn_ := 0.0
	var length := 50.0
	var width := 20.0
	var mass := 1.0
	var friction := 0.2
	var bounce := 0.05
	var strength := 0.0
	var limited := true
	var ref := 0.0
	var sgn := 1.0
	var lo := 0.0
	var hi := 0.0
	var loose := false
	var im := 0.0
	var ii := 0.0
	var cx := 0.0
	var cy := 0.0
	var jx := 0.0
	var jy := 0.0
	var kx := 0.0
	var ky := 0.0
	var slack_lo := 0.0
	var slack_hi := 0.0
	var x := 0.0
	var y := 0.0
	var a := 0.0
	var vx := 0.0
	var vy := 0.0
	var va := 0.0
	var sx := 0.0
	var sy := 0.0
	var sa := 0.0
	var ox := 0.0
	var oy := 0.0
	var oa := 0.0
	var tx := 0.0
	var ty := 0.0
	var ta := 0.0
	var la := 1.0
	var lb := 0.0
	var lc := 0.0
	var ld := 1.0
	var bx := 0.0
	var by := 0.0
	var fa := 0.0
	var pull := 0.0
	var damp := 0.0
	var shown_x := 0.0
	var shown_y := 0.0
	var shown_a := 0.0

class Plane2:
	var nx := 0.0
	var ny := 0.0
	var d := 0.0
	var hit := false
	var cx := 0.0
	var cy := 0.0
	var vn := 0.0

class Point:
	var part: Part
	var index := 0
	var x := 0.0
	var y := 0.0
	var r := 0.0
	var planes: Array[Plane2] = []
	var slack := 0.0
	var fresh := true

var colliders: Array = []
## Asks the game what is within radius of a point (skeleton world space): func(body: int, x: float, y: float, radius: float)
## returns [nx, ny, d], the surface facing it (nx * x + ny * y = d), or null. Called once per point and step.
var collide := Callable()
## Muscles of all parts: -1 as set for each part, else 0 limp .. 1 stiff.
var strength := -1.0
var gravity_scale := 1.0
## Which way is down, for a character that is turned.
var gravity_x := 0.0
var gravity_y := -1.0

var _data: OsteonData
var _parts: Array[Part] = []
var _points: Array[Point] = []
var _part_of_bone: Array[int] = []
var _shown: Array = []
var _gravity := 1000.0
var _air := 0.1
var _damping := 3.0
var _substeps := 8
var _unit := 1.0
var _grid := 64.0
var _on := false
var _whole := false
var _asleep := false
var _frozen := false
var _rest := 0.0
var _settle := 0.0
var _clock := 0.0
var _weight := 0.0
var _rate := 0.0
var _hold := -1.0
var _fade := 0.0
var _hit_strength := -1.0
var _sc_x := 1.0
var _sc_y := 1.0
var _off_x := 0.0
var _off_y := 0.0
var _last_strength := -1.0
var _last_gravity := 1.0
var _grab := -1
var _grab_x := 0.0
var _grab_y := 0.0
var _grab_tx := 0.0
var _grab_ty := 0.0


## The settings of a name.ragdoll.json, or an empty dictionary with a warning.
static func load_settings(path: String) -> Dictionary:
	if not FileAccess.file_exists(path):
		push_warning("Osteon2D: ragdoll file not found: " + path)
		return {}
	var j = JSON.parse_string(FileAccess.get_file_as_string(path))
	if not (j is Dictionary) or not (j.get("bodies") is Array):
		push_error("Osteon2D: not a ragdoll file: " + path)
		return {}
	if OsteonData._int(j, "osteonRagdoll", 1) > 1:
		push_error("Osteon2D: this ragdoll was made by a newer Osteon2D; update the addon")
		return {}
	return j


func _init(data: OsteonData, settings: Dictionary) -> void:
	configure(data, settings)


static func _wrap(a: float) -> float:
	return a - TAU * floorf((a + PI) / TAU)

# Not 0.5: round numbers stay off the edge.
static func _snap_to(v: float, g: float) -> float:
	return floorf(v * g + 0.381966) / g

# The other runtimes keep settings as 32 bit numbers.
static var _single := PackedFloat32Array([0.0])
static func _f32(v: float) -> float:
	_single[0] = v
	return _single[0]

static func _num(j: Dictionary, key: String, def: float) -> float:
	return _f32(OsteonData._num(j, key, def))


## Takes new settings (stops a running ragdoll).
func configure(data: OsteonData, settings: Dictionary) -> void:
	_data = data
	_parts.clear()
	_points.clear()
	_on = false
	_gravity = _num(settings, "gravity", 1000.0)
	_air = maxf(0.0, _num(settings, "airDrag", 0.1))
	_damping = maxf(0.0, _num(settings, "jointDamping", 3.0))
	_substeps = clampi(OsteonData._int(settings, "substeps", 8), 1, 32)
	var by_name := {}
	for b in OsteonData._dicts(settings.get("bodies")):
		var bone := OsteonData._str(b, "bone", "")
		if not by_name.has(bone):
			by_name[bone] = b
	var nb := data.bones.size()
	_part_of_bone.resize(nb)
	_part_of_bone.fill(-1)
	_shown.resize(nb)
	_shown.fill(null)
	for i in nb:
		var s = by_name.get(data.bones[i].name)
		if s == null:
			continue
		var p := Part.new()
		p.bone = i
		p.shape = OsteonData._str(s, "shape", "capsule")
		p.ox_ = _num(s, "x", 0.0)
		p.oy_ = _num(s, "y", 0.0)
		p.turn_ = _num(s, "rotation", 0.0) * DEG
		p.length = _num(s, "length", 50.0)
		p.width = _num(s, "width", 20.0)
		p.mass = maxf(1e-3, _num(s, "mass", 1.0))
		p.friction = maxf(0.0, _num(s, "friction", 0.2))
		p.bounce = clampf(_num(s, "bounce", 0.05), 0.0, 1.0)
		p.strength = _num(s, "strength", 0.0)
		p.limited = bool(s.get("limited", true))
		var least := _num(s, "min", -45.0)
		var most := _num(s, "max", 45.0)
		p.lo = _snap_to(minf(least, most) * DEG, 1024.0)
		p.hi = _snap_to(maxf(least, most) * DEG, 1024.0)
		_part_of_bone[i] = _parts.size()
		_parts.append(p)
	var setup := OsteonSkeleton.new(data)
	setup.update_world_transform(false)
	_unit = 0.0
	for p in _parts:
		var up: int = data.bones[p.bone].parent
		while up >= 0 and p.parent < 0:
			p.parent = _part_of_bone[up]
			up = data.bones[up].parent
		var b := setup.bones[p.bone]
		if p.parent >= 0:
			var q := setup.bones[_parts[p.parent].bone]
			p.ref = _snap_to(_wrap(atan2(b.c, b.a) - atan2(q.c, q.a)), 1024.0)
		if b.parent >= 0:
			var q := setup.bones[b.parent]
			if q.a * q.d - q.b * q.c < 0.0:
				p.sgn = -1.0  # in a mirrored limb the angles count the other way
		_unit += maxf(p.length, p.width) * sqrt(absf(b.a * b.d - b.b * b.c))
		p.length = maxf(1e-3, absf(p.length))
		p.width = maxf(1e-3, absf(p.width))
	_unit = maxf(_unit, 1e-3)
	# Start values are rounded, so languages that calculate with other precisions begin at the very same numbers.
	_grid = pow(2.0, 13.0 - floorf(log(_unit) / log(2.0)))
	_unit = _snap_to(_unit, _grid)
	for i in nb:
		if _part_of_bone[i] < 0 and data.bones[i].parent >= 0:
			_part_of_bone[i] = _part_of_bone[data.bones[i].parent]


func _set_mass(p: Part, s2: float) -> void:
	p.im = 1.0 / p.mass
	var inertia := p.mass * p.width * p.width * s2 / 8.0 if p.shape == "circle" else p.mass * (p.length * p.length + p.width * p.width) * s2 / 12.0
	p.ii = 1.0 / maxf(inertia, 1e-9)


# Mass, centre and round points of a part, from its settings and the bone's animated matrix.
func _shape(p: Part, index: int) -> void:
	var cs := cos(p.ta)
	var sn := sin(p.ta)
	var ma := cs * p.la + sn * p.lc
	var mb := cs * p.lb + sn * p.ld
	var mc := cs * p.lc - sn * p.la
	var md := cs * p.ld - sn * p.lb
	var s2 := _snap_to(absf(ma * md - mb * mc), 4096.0)
	var size := sqrt(s2)
	p.cx = _snap_to(ma * p.ox_ + mb * p.oy_, _grid)
	p.cy = _snap_to(mc * p.ox_ + md * p.oy_, _grid)
	p.tx = p.bx + cs * p.cx - sn * p.cy
	p.ty = p.by + sn * p.cx + cs * p.cy
	p.im = 0.0
	p.ii = 0.0
	if p.loose:
		_set_mass(p, s2)
	var spots: Array = []  # along, across, radius
	var l := p.length
	var w := p.width
	if p.shape == "circle":
		spots.append([0.0, 0.0, w / 2.0])
	elif p.shape == "box":
		for k in 9:
			if k != 4:
				spots.append([(k % 3 - 1) * l / 2.0, (k / 3 - 1) * w / 2.0, 0.0])
	else:
		var r := minf(w, l) / 2.0
		var half := l / 2.0 - r
		var n := 1 if half < 1e-3 else clampi(1 + int(ceilf(half / r - 1e-3)), 2, 4)
		for k in n:
			spots.append([0.0 if n == 1 else -half + 2.0 * half * k / (n - 1), 0.0, r])
	var rc := cos(p.turn_)
	var rs := sin(p.turn_)
	for s in spots:
		var lx: float = rc * s[0] - rs * s[1]
		var ly: float = rs * s[0] + rc * s[1]
		var pt := Point.new()
		pt.part = p
		pt.index = index
		pt.x = _snap_to(ma * lx + mb * ly, _grid)
		pt.y = _snap_to(mc * lx + md * ly, _grid)
		pt.r = _snap_to(s[2] * size, _grid)
		_points.append(pt)


# Where the animation has every part. Physics constraints do not run: they follow the pose that is shown.
func _read_pose(sk: OsteonSkeleton) -> void:
	var was := sk.overrides
	sk.overrides = []
	sk.update_world_transform(false)
	sk.overrides = was
	var moved := false
	for p in _parts:
		var b := sk.bones[p.bone]
		p.la = b.a / _sc_x
		p.lb = b.b / _sc_x
		p.lc = b.c / _sc_y
		p.ld = b.d / _sc_y
		p.bx = (b.world_x - _off_x) / _sc_x
		p.by = (b.world_y - _off_y) / _sc_y
		var turn := _wrap(atan2(p.lc, p.la) - p.ta)
		p.ta += turn
		if absf(turn) > 1e-3:
			moved = true
		var cs := cos(p.ta)
		var sn := sin(p.ta)
		p.tx = p.bx + cs * p.cx - sn * p.cy
		p.ty = p.by + sn * p.cx + cs * p.cy
	if moved:
		wake()


func _place(sk: OsteonSkeleton) -> void:
	_sc_x = sk.scale_x if absf(sk.scale_x) > 1e-6 else 1.0
	_sc_y = sk.scale_y if absf(sk.scale_y) > 1e-6 else 1.0
	_off_x = sk.x
	_off_y = sk.y


# Whole turns: the joint's angle starts inside its limits when it can.
static func _near(p: Part, angle: float, parent_angle: float) -> float:
	var middle := (p.lo + p.hi) / 2.0 if p.limited else 0.0
	return parent_angle + p.ref + p.sgn * (middle + _wrap(p.sgn * (angle - parent_angle - p.ref) - middle))


# Reads the pose that is shown and makes it the state of every part that is not already simulated.
func _begin(sk: OsteonSkeleton) -> void:
	_place(sk)
	var go := _on and not _frozen and _weight >= 1.0  # goes on where it is
	for p in _parts:
		var b := sk.bones[p.bone]
		p.shown_x = (b.world_x - _off_x) / _sc_x
		p.shown_y = (b.world_y - _off_y) / _sc_y
		p.shown_a = atan2(b.c / _sc_y, b.a / _sc_x)
		if not _on:
			p.loose = false
	_read_pose(sk)
	_points.clear()
	for i in _parts.size():
		var p := _parts[i]
		if not go:
			p.ta = _wrap(p.ta) if p.parent < 0 else _near(p, p.ta, _parts[p.parent].ta)
		_shape(p, i)
		if go and p.loose:
			continue
		p.a = _snap_to(p.shown_a if p.parent < 0 else _near(p, p.shown_a, _parts[p.parent].a), 1024.0)
		var cs := cos(p.a)
		var sn := sin(p.a)
		p.x = _snap_to(p.shown_x + cs * p.cx - sn * p.cy, _grid)
		p.y = _snap_to(p.shown_y + sn * p.cx + cs * p.cy, _grid)
		p.ox = p.x
		p.oy = p.y
		p.oa = p.a
		p.vx = 0.0
		p.vy = 0.0
		p.va = 0.0
		p.slack_lo = 0.0
		p.slack_hi = 0.0
		if p.parent >= 0 and p.limited:
			var rel := p.sgn * (p.a - _parts[p.parent].a - p.ref)
			p.slack_lo = maxf(0.0, p.lo - rel)
			p.slack_hi = maxf(0.0, rel - p.hi)
	for p in _parts:  # the joints
		if p.parent < 0:
			continue
		var q := _parts[p.parent]
		var cs := cos(q.ta)
		var sn := sin(q.ta)
		var dx := p.bx - q.tx
		var dy := p.by - q.ty
		p.jx = -p.cx
		p.jy = -p.cy
		p.kx = _snap_to(cs * dx + sn * dy, _grid)
		p.ky = _snap_to(cs * dy - sn * dx, _grid)
	if not go:
		_clock = 0.0
		_whole = false
	_on = true
	_frozen = false
	_hold = -1.0
	_rate = 0.0
	_weight = 1.0
	_hit_strength = -1.0
	wake()


func _loosen(p: Part, vx: float, vy: float) -> void:
	if p.loose:
		return
	p.loose = true
	p.vx += vx
	p.vy += vy
	_set_mass(p, _snap_to(absf(p.la * p.ld - p.lb * p.lc), 4096.0))


## Lets the whole body go limp from the pose the skeleton shows, moving at (vx, vy) units per second.
func start(sk: OsteonSkeleton, vx := 0.0, vy := 0.0) -> void:
	if _parts.is_empty():
		return
	_begin(sk)
	for p in _parts:
		_loosen(p, _f32(vx) / _sc_x, _f32(vy) / _sc_y)
	_whole = true


## Lets one part and everything below it go limp; the rest stays animated. Call it again for more parts.
func start_part(sk: OsteonSkeleton, bone: String) -> bool:
	var i := body_for(bone)
	if i < 0:
		return false
	if _on and _whole and not _frozen and _weight >= 1.0:
		return true
	_begin(sk)
	_whole = true
	for k in _parts.size():
		var p := _parts[k]
		if k == i or (k > i and p.parent >= 0 and _parts[p.parent].loose):
			_loosen(p, 0.0, 0.0)
		_whole = _whole and p.loose
	return true


## Hit reaction: knocks a part with a speed and lets the body above the hips spring back into the animation. While the whole
## body is limp it is only the knock.
func hit(sk: OsteonSkeleton, bone: String, vx: float, vy: float, duration := 0.25, blend := 0.35, stiffness := 0.3) -> bool:
	var i := body_for(bone)
	if i < 0:
		return false
	if _on and not _frozen and _hit_strength < 0.0 and _weight >= 1.0 and _parts[i].loose:
		push(i, vx, vy)
		return true
	_begin(sk)
	var top := i
	while _parts[top].parent >= 0 and _parts[_parts[top].parent].parent >= 0:
		top = _parts[top].parent
	for k in _parts.size():
		var up := _parts[k].parent
		if up >= 0 and (k == top or up == top or _parts[up].loose):
			_loosen(_parts[k], 0.0, 0.0)
	for k in _parts.size():
		if k == i or (_parts[i].parent < 0 and _parts[k].parent == i):
			push(k, vx, vy)
	_hold = maxf(0.0, duration)
	_fade = maxf(0.0, blend)
	_hit_strength = clampf(_f32(stiffness), 0.0, 1.0)
	_whole = false
	return true


## Freezes the fallen pose and blends it into the animation.
func get_up(duration := 0.4) -> void:
	if not _on:
		return
	var t := _clock / STEP
	for p in _parts:
		p.x = p.ox + (p.x - p.ox) * t
		p.y = p.oy + (p.y - p.oy) * t
		p.a = p.oa + (p.a - p.oa) * t
		p.ox = p.x
		p.oy = p.y
		p.oa = p.a
		p.vx = 0.0
		p.vy = 0.0
		p.va = 0.0
	_clock = 0.0
	release()
	_frozen = true
	stop(duration)


## Blends into the animation while the simulation goes on (0: at once).
func stop(duration := 0.0) -> void:
	if not _on:
		return
	_hold = -1.0
	if duration > 0.0:
		_rate = 1.0 / duration
	else:
		_on = false
		release()


## Changes a part's speed.
func push(body: int, vx: float, vy: float) -> void:
	if body < 0 or body >= _parts.size() or not _parts[body].loose:
		return
	_parts[body].vx += _f32(vx) / _sc_x
	_parts[body].vy += _f32(vy) / _sc_y
	wake()


## The same at a point (skeleton world space): the part also spins.
func push_at(body: int, px: float, py: float, vx: float, vy: float) -> void:
	if body < 0 or body >= _parts.size() or not _parts[body].loose:
		return
	var p := _parts[body]
	var x := (px - _off_x) / _sc_x
	var y := (py - _off_y) / _sc_y
	var jx := _f32(vx) / _sc_x / p.im
	var jy := _f32(vy) / _sc_y / p.im
	p.vx += jx * p.im
	p.vy += jy * p.im
	p.va += ((x - p.x) * jy - (y - p.y) * jx) * p.ii
	wake()


## Holds a part at a point (skeleton world space), like the mouse does; move_grab() pulls it along, release() lets go.
func grab(body: int, x: float, y: float) -> void:
	if not _on or body < 0 or body >= _parts.size() or not _parts[body].loose:
		return
	var p := _parts[body]
	var wx := (x - _off_x) / _sc_x
	var wy := (y - _off_y) / _sc_y
	var cs := cos(p.a)
	var sn := sin(p.a)
	_grab = body
	_grab_x = _snap_to(cs * (wx - p.x) + sn * (wy - p.y), _grid)
	_grab_y = _snap_to(cs * (wy - p.y) - sn * (wx - p.x), _grid)
	_grab_tx = _snap_to(wx, _grid)
	_grab_ty = _snap_to(wy, _grid)
	wake()

func move_grab(x: float, y: float) -> void:
	if _grab < 0:
		return
	_grab_tx = _snap_to((x - _off_x) / _sc_x, _grid)
	_grab_ty = _snap_to((y - _off_y) / _sc_y, _grid)
	wake()

func release() -> void:
	_grab = -1
	wake()

func grabbed() -> int:
	return _grab


## The character moved by (dx, dy) in the world: keeps the parts where they are.
func translate(dx: float, dy: float) -> void:
	if dx == 0.0 and dy == 0.0:
		return
	var x := dx / _sc_x
	var y := dy / _sc_y
	for p in _parts:
		p.x -= x
		p.y -= y
		p.ox -= x
		p.oy -= y
	wake()


## Call it when solid things changed while the body lies still.
func wake() -> void:
	_asleep = false
	_rest = 0.0
	_settle = 0.0


func active() -> bool:
	return _on

## The whole body is loose, not only a part of it.
func full() -> bool:
	return _on and _whole

## Only limp: the animation shows nowhere, so it can wait.
func limp() -> bool:
	if not _on or not _whole or _frozen or _rate > 0.0 or _hold >= 0.0 or _weight < 1.0 or strength > 0.0:
		return false
	if strength < 0.0:
		for p in _parts:
			if p.strength > 0.0:
				return false
	return true

## Lies still (for half a second).
func resting() -> bool:
	return _on and _asleep

func weight() -> float:
	return _weight

func body_count() -> int:
	return _parts.size()

func body_bone(body: int) -> int:
	return _parts[body].bone

func body_loose(body: int) -> bool:
	return _parts[body].loose

## The part of a bone, or of the nearest bone above it that has one; -1 for none.
func body_for(bone: String) -> int:
	return body_for_bone(_data.find_bone(bone))

func body_for_bone(bone: int) -> int:
	return _part_of_bone[bone] if bone >= 0 and bone < _part_of_bone.size() else -1

## [x, y, degrees]: centre and turn of a part, skeleton world space.
func body_transform(body: int) -> Array:
	var p := _parts[body]
	var t := _clock / STEP
	var a := p.oa + (p.a - p.oa) * t
	return [(p.ox + (p.x - p.ox) * t) * _sc_x + _off_x, (p.oy + (p.y - p.oy) * t) * _sc_y + _off_y, atan2(sin(a) * _sc_y, cos(a) * _sc_x) / DEG]


## The part at a point (skeleton world space), or -1. The one listed last wins where they overlap.
func body_at(wx: float, wy: float, slop := 0.0) -> int:
	var x := (wx - _off_x) / _sc_x
	var y := (wy - _off_y) / _sc_y
	var best := -1
	var best_away := slop
	for i in _parts.size():
		var p := _parts[i]
		var cs := cos(p.a - p.ta)
		var sn := sin(p.a - p.ta)
		var dx := x - p.x
		var dy := y - p.y
		var ux := cs * dx + sn * dy
		var uy := cs * dy - sn * dx
		var det := p.la * p.ld - p.lb * p.lc
		if absf(det) < 1e-12:
			continue
		var bx := (p.ld * ux - p.lb * uy) / det
		var by := (p.la * uy - p.lc * ux) / det
		var rc := cos(p.turn_)
		var rs := sin(p.turn_)
		var px := absf(rc * bx + rs * by)
		var py := absf(rc * by - rs * bx)
		var away := 0.0
		if p.shape == "circle":
			away = sqrt(px * px + py * py) - p.width / 2.0
		elif p.shape == "box":
			away = maxf(px - p.length / 2.0, py - p.width / 2.0)
		else:
			var r := minf(p.width, p.length) / 2.0
			var out := maxf(0.0, px - (p.length / 2.0 - r))
			away = sqrt(out * out + py * py) - r
		away = maxf(0.0, away * sqrt(absf(det)))
		if away <= best_away:
			best_away = away
			best = i
	return best


# ---- the solver ----

# A line in world space near a point, taken into the simulation's space. Two are enough for a point (floor and wall): the
# farther one makes room.
func _world(pt: Point, x: float, y: float, reach: float, nx: float, ny: float, d: float) -> void:
	var sx := nx * _sc_x
	var sy := ny * _sc_y
	var l := sqrt(sx * sx + sy * sy)
	if l < 1e-12:
		return
	sx /= l
	sy /= l
	var sd := (d - nx * _off_x - ny * _off_y) / l
	var sep := sx * x + sy * y - sd - pt.r
	if sep >= reach:
		return
	var plane: Plane2
	if pt.planes.size() < 2:
		plane = Plane2.new()
		pt.planes.append(plane)
	else:
		var p0 := pt.planes[0]
		var p1 := pt.planes[1]
		var s0 := p0.nx * x + p0.ny * y - p0.d - pt.r
		var s1 := p1.nx * x + p1.ny * y - p1.d - pt.r
		if sep >= maxf(s0, s1):
			return
		plane = p0 if s0 > s1 else p1
	plane.nx = sx
	plane.ny = sy
	plane.d = sd


# The surfaces near every point, once per step; the sub-steps work with these lines.
func _find_planes() -> void:
	var grow := sqrt(absf(_sc_x * _sc_y))
	var fall := absf(_gravity * _f32(gravity_scale)) * STEP
	var asks := collide.is_valid()
	for pt in _points:
		pt.planes.clear()
		var p := pt.part
		if not p.loose:
			continue
		var cs := cos(p.a)
		var sn := sin(p.a)
		var rx := cs * pt.x - sn * pt.y
		var ry := sn * pt.x + cs * pt.y
		var x := p.x + rx
		var y := p.y + ry
		var wx := x * _sc_x + _off_x
		var wy := y * _sc_y + _off_y
		var ax := p.vx - p.va * ry
		var ay := p.vy + p.va * rx
		var reach := (sqrt(ax * ax + ay * ay) + fall) * STEP * 1.5 + 0.002 * _unit
		for c in colliders:
			var qx: float = c.get("x", 0.0)
			var qy: float = c.get("y", 0.0)
			match c.get("type", "ground"):
				"circle":
					var dx := wx - qx
					var dy := wy - qy
					var l := sqrt(dx * dx + dy * dy)
					if l > 1e-9:
						_world(pt, x, y, reach, dx / l, dy / l, (dx * qx + dy * qy) / l + float(c["w"]))
				"box":
					var turn: float = _f32(c.get("angle", 0.0)) * DEG
					var bc := cos(turn)
					var bs := sin(turn)
					var dx := wx - qx
					var dy := wy - qy
					var lx := bc * dx + bs * dy
					var ly := bc * dy - bs * dx
					var hw := absf(c["w"]) / 2.0
					var hh := absf(c["h"]) / 2.0
					var nx := 0.0
					var ny := 0.0
					var px := 0.0
					var py := 0.0
					if absf(lx) < hw and absf(ly) < hh:
						if hw - absf(lx) < hh - absf(ly):
							nx = -1.0 if lx < 0.0 else 1.0
							px = nx * hw
							py = ly
						else:
							ny = -1.0 if ly < 0.0 else 1.0
							px = lx
							py = ny * hh
					else:
						px = clampf(lx, -hw, hw)
						py = clampf(ly, -hh, hh)
						nx = lx - px
						ny = ly - py
						var l := sqrt(nx * nx + ny * ny)
						if l < 1e-9:
							nx = 0.0
							ny = 1.0
						else:
							nx /= l
							ny /= l
					var gx := bc * nx - bs * ny
					var gy := bs * nx + bc * ny
					_world(pt, x, y, reach, gx, gy, gx * (qx + bc * px - bs * py) + gy * (qy + bs * px + bc * py))
				_:
					var gx: float = _f32(c.get("nx", 0.0))
					var gy: float = _f32(c.get("ny", 1.0))
					var l := sqrt(gx * gx + gy * gy)
					if l > 1e-9:
						_world(pt, x, y, reach, gx / l, gy / l, (gx * qx + gy * qy) / l)
		if asks:
			var s = collide.call(pt.index, wx, wy, (pt.r + reach) * grow)
			if s != null:
				_world(pt, x, y, reach, s[0], s[1], s[2])
		if pt.fresh:  # what starts inside the ground comes out slowly instead of being shot out
			pt.fresh = false
			pt.slack = 0.0
			for c in pt.planes:
				pt.slack = maxf(pt.slack, c.d + pt.r - c.nx * x - c.ny * y)
		pt.slack = maxf(0.0, pt.slack - 0.2 * _unit * STEP)


func _substep(h: float, drag: float, spin: float, joints: Array[Part], parents: Array[Part], touching: Array[Point]) -> void:
	var g := _gravity * _f32(gravity_scale) * (0.0 if _hit_strength >= 0.0 else 1.0)
	var gx := g * _f32(gravity_x) / _sc_x * h
	var gy := g * _f32(gravity_y) / _sc_y * h
	var count := joints.size()
	for i in count:  # joints lose their swing
		var p := joints[i]
		var q := parents[i]
		var dv := (p.va - q.va) * p.damp / (p.ii + q.ii)
		p.va -= dv * p.ii
		q.va += dv * q.ii
	var fastest := 12.0 * _unit
	for p in _parts:
		if p.loose:
			p.vx += gx
			p.vy += gy
			p.vx *= drag
			p.vy *= drag
			p.va *= spin
			var v := sqrt(p.vx * p.vx + p.vy * p.vy)
			if v > fastest:
				p.vx *= fastest / v
				p.vy *= fastest / v
			p.va = clampf(p.va, -60.0, 60.0)
		p.sx = p.x
		p.sy = p.y
		p.sa = p.a
		p.x += p.vx * h
		p.y += p.vy * h
		p.a += p.va * h
	if _grab >= 0:
		var p := _parts[_grab]
		var cs := cos(p.a)
		var sn := sin(p.a)
		var rx := cs * _grab_x - sn * _grab_y
		var ry := sn * _grab_x + cs * _grab_y
		var k := 1.0 / (1.0 + 1.0 / (GRIP * h * GRIP * h))
		var dx := (_grab_tx - p.x - rx) * k
		var dy := (_grab_ty - p.y - ry) * k
		var a := p.im + p.ii * ry * ry
		var b := -p.ii * rx * ry
		var c := p.im + p.ii * rx * rx
		var det := a * c - b * b
		var lx := (c * dx - b * dy) / det
		var ly := (a * dy - b * dx) / det
		p.x += p.im * lx
		p.y += p.im * ly
		p.a += p.ii * (rx * ly - ry * lx)
	# The joints, from the body outward and back again: a pull at one end reaches the other in the same sub-step.
	for k in 2 * count:
		var i := k if k < count else 2 * count - 1 - k
		var p := joints[i]
		var q := parents[i]
		var pi := p.ii
		var qi := q.ii
		var pm := p.im
		var qm := q.im
		var pa := p.a
		var qa := q.a
		if p.pull > 0.0 and k < count:
			var e := _wrap((pa - qa) - (p.ta - q.ta)) * p.pull / (pi + qi)
			pa -= e * pi
			qa += e * qi
		if p.limited:
			var rel := p.sgn * (pa - qa - p.ref)
			var lo := p.lo - p.slack_lo
			var hi := p.hi + p.slack_hi
			if rel < lo or rel > hi:
				var e := p.sgn * (rel - lo if rel < lo else rel - hi) / (pi + qi)
				pa -= e * pi
				qa += e * qi
		var pc := cos(pa)
		var ps := sin(pa)
		var qc := cos(qa)
		var qs := sin(qa)
		var rx := pc * p.jx - ps * p.jy
		var ry := ps * p.jx + pc * p.jy
		var ux := qc * p.kx - qs * p.ky
		var uy := qs * p.kx + qc * p.ky
		var dx := q.x + ux - p.x - rx
		var dy := q.y + uy - p.y - ry
		var a := pm + qm + pi * ry * ry + qi * uy * uy
		var b := -pi * rx * ry - qi * ux * uy
		var c := pm + qm + pi * rx * rx + qi * ux * ux
		var det := a * c - b * b
		var lx := (c * dx - b * dy) / det
		var ly := (a * dy - b * dx) / det
		p.x += pm * lx
		p.y += pm * ly
		p.a = pa + pi * (rx * ly - ry * lx)
		q.x -= qm * lx
		q.y -= qm * ly
		q.a = qa - qi * (ux * ly - uy * lx)
	# Surfaces: push out, and hold still what friction can hold.
	for pt in touching:
		var p := pt.part
		for s in pt.planes:
			s.hit = false
			var cs := cos(p.a)
			var sn := sin(p.a)
			var nx := s.nx
			var ny := s.ny
			var cx := cs * pt.x - sn * pt.y - nx * pt.r  # the touching point, from the centre
			var cy := sn * pt.x + cs * pt.y - ny * pt.r
			var depth := nx * (p.x + cx) + ny * (p.y + cy) - s.d + pt.slack
			if depth >= 0.0:
				continue
			s.hit = true
			s.cx = cx
			s.cy = cy
			s.vn = nx * (p.vx - p.va * cy) + ny * (p.vy + p.va * cx)
			var rn := cx * ny - cy * nx
			var out := -depth / (p.im + p.ii * rn * rn)
			p.x += p.im * out * nx
			p.y += p.im * out * ny
			p.a += p.ii * rn * out
			var turn := p.sa - p.a  # the same point at the start of the sub-step
			var tc := cos(turn)
			var ts := sin(turn)
			var was_x := p.sx + tc * cx - ts * cy
			var was_y := p.sy + ts * cx + tc * cy
			var slide := -ny * (p.x + cx - was_x) + nx * (p.y + cy - was_y)
			var rt := cx * nx + cy * ny
			var most := p.friction * out
			var held := clampf(-slide / (p.im + p.ii * rt * rt), -most, most)
			p.x -= p.im * held * ny
			p.y += p.im * held * nx
			p.a += p.ii * rt * held
	for p in _parts:
		if p.loose:
			p.vx = (p.x - p.sx) / h
			p.vy = (p.y - p.sy) / h
			p.va = (p.a - p.sa) / h
	# Bounce, and no speed left over from being pushed out.
	for pt in touching:
		var p := pt.part
		for s in pt.planes:
			if not s.hit:
				continue
			var vn := s.nx * (p.vx - p.va * s.cy) + s.ny * (p.vy + p.va * s.cx)
			var rn := s.cx * s.ny - s.cy * s.nx
			var want := -p.bounce * s.vn if s.vn < -0.1 * _unit else 0.0
			var j := (want - vn) / (p.im + p.ii * rn * rn)
			p.vx += p.im * j * s.nx
			p.vy += p.im * j * s.ny
			p.va += p.ii * rn * j


func _step() -> void:
	for p in _parts:
		p.ox = p.x
		p.oy = p.y
		p.oa = p.a
	if _asleep:
		return
	_find_planes()
	var h := STEP / _substeps
	var joints: Array[Part] = []
	var parents: Array[Part] = []
	for p in _parts:
		var s := clampf(_hit_strength if _hit_strength >= 0.0 else _f32(strength) if strength >= 0.0 else p.strength, 0.0, 1.0) * MUSCLE
		p.pull = 1.0 / (1.0 + 1.0 / (s * h * s * h)) if s > 0.0 else 0.0
		p.damp = 1.0 - exp(-(_damping + 1.4 * s) * h)
		p.slack_lo = maxf(0.0, p.slack_lo - LIMIT_RETURN * STEP)
		p.slack_hi = maxf(0.0, p.slack_hi - LIMIT_RETURN * STEP)
		if p.parent >= 0 and (p.loose or _parts[p.parent].loose):
			joints.append(p)
			parents.append(_parts[p.parent])
	var touching: Array[Point] = []
	for pt in _points:
		if not pt.planes.is_empty():
			touching.append(pt)
	# A body that touches something and hardly moves comes to rest soon, instead of an arm that swings on for half a minute.
	var thick := _air + clampf((_settle - 0.3) * 4.0, 0.0, 6.0)
	var drag := exp(-thick * h)
	var spin := exp(-(thick + 0.5) * h)
	for i in _substeps:
		_substep(h, drag, spin, joints, parents, touching)
	var calm := _whole and _grab < 0
	var slow := calm and not touching.is_empty()
	for p in _parts:
		if p.loose:  # Rounded far below what can be seen: languages whose sin and cos differ in the last digit stay together for good.
			p.x = _snap_to(p.x, 65536.0)
			p.y = _snap_to(p.y, 65536.0)
			p.a = _snap_to(p.a, 67108864.0)
			p.vx = _snap_to(p.vx, 4096.0)
			p.vy = _snap_to(p.vy, 4096.0)
			p.va = _snap_to(p.va, 65536.0)
		var speed := sqrt(p.vx * p.vx + p.vy * p.vy)
		calm = calm and speed < 0.02 * _unit and absf(p.va) < 0.3
		slow = slow and speed < 0.15 * _unit
	_settle = _settle + STEP if slow else 0.0
	_rest = _rest + STEP if calm else 0.0
	if _rest >= REST_SECONDS:
		_asleep = true
		for p in _parts:
			p.vx = 0.0
			p.vy = 0.0
			p.va = 0.0


# Hands the parts to the skeleton: a loose part gets its angle, and its place when nothing carries it.
func _write(sk: OsteonSkeleton) -> void:
	sk.overrides = _shown
	var t := _clock / STEP
	var w := _weight
	for p in _parts:
		if not p.loose:
			p.fa = p.ta
			_shown[p.bone] = null
			continue
		var a := p.oa + (p.a - p.oa) * t
		if p.parent < 0:
			p.fa = p.ta + _wrap(a - p.ta) * minf(w, 1.0)
		else:
			var q := _parts[p.parent]
			var qa := q.oa + (q.a - q.oa) * t if q.loose else q.ta
			var animated := p.ta - q.ta
			p.fa = q.fa + animated + _wrap(a - qa - animated) * w
		var o: OsteonSkeleton.BoneOverride = _shown[p.bone]
		if o == null:
			o = OsteonSkeleton.BoneOverride.new()
			_shown[p.bone] = o
		var turn := p.fa - p.ta
		var cs := cos(turn)
		var sn := sin(turn)
		o.a = (cs * p.la - sn * p.lc) * _sc_x
		o.b = (cs * p.lb - sn * p.ld) * _sc_x
		o.c = (sn * p.la + cs * p.lc) * _sc_y
		o.d = (sn * p.lb + cs * p.ld) * _sc_y
		o.placed = p.parent < 0
		if o.placed:
			var ac := cos(a)
			var sa := sin(a)
			var x := p.ox + (p.x - p.ox) * t - ac * p.cx + sa * p.cy
			var y := p.oy + (p.y - p.oy) * t - sa * p.cx - ac * p.cy
			o.x = (p.bx + (x - p.bx) * w) * _sc_x + _off_x
			o.y = (p.by + (y - p.by) * w) * _sc_y + _off_y


## After the animation was applied and before skeleton.update_world_transform().
func update(sk: OsteonSkeleton, delta: float) -> void:
	if not _on:
		if not sk.overrides.is_empty():
			sk.overrides = []
		return
	_place(sk)
	if strength != _last_strength or gravity_scale != _last_gravity:
		_last_strength = strength
		_last_gravity = gravity_scale
		wake()
	# A body that is only limp needs no animated pose: half the work.
	if not limp():
		_read_pose(sk)
	if not _frozen:
		_clock += maxf(0.0, _f32(delta))
		var n := int(floorf(_clock / STEP + 1e-3))
		if n > MAX_STEPS:
			n = MAX_STEPS
			_clock = n * STEP
		_clock = maxf(0.0, _clock - n * STEP)
		if n > 0:
			for p in _parts:
				if not p.loose:
					p.vx = (p.tx - p.x) / (n * STEP)
					p.vy = (p.ty - p.y) / (n * STEP)
					p.va = (p.ta - p.a) / (n * STEP)
		for i in n:
			_step()
	if _hold >= 0.0:
		_hold -= delta
		if _hold < 0.0:
			_hold = -1.0
			_rate = 1.0 / _fade if _fade > 0.0 else 1e9
	elif _rate > 0.0:
		_weight -= _rate * delta
		if _weight <= 0.0:
			_on = false
			sk.overrides = []
			release()
			return
	_write(sk)
