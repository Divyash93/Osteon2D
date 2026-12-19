class_name OsteonMeshBuilder
extends RefCounted
## Turns a posed skeleton into batches of triangles (one batch per run of the same atlas page and blend mode), with clipping.
## Positions are in skeleton space with y UP; the sprite node flips y for Godot's y-down canvas.

class Batch:
	var page := 0
	var blend := 0
	var points := PackedVector2Array()
	var uvs := PackedVector2Array()
	var colors := PackedColorArray()
	var indices := PackedInt32Array()

var atlas: OsteonAtlas
var use_clipping := true
var batches: Array[Batch] = []

var _clip_convex: Array = []  # of PackedFloat64Array(6)
var _clip_end := -1  # slot index
var _clipping := false
var _cur: Batch = null
var _matrices: Array[Transform3D] = []
# What the batches were made from: per drawn attachment, in draw order.
var _atts: Array = []
var _frames := PackedInt32Array()
var _colors := PackedColorArray()
var _parts: Array = []  # [batch, first vertex, vertex count]
const _REGION_UVS := [0.0, 1.0, 0.0, 0.0, 1.0, 0.0, 1.0, 1.0]


func _init(a: OsteonAtlas) -> void:
	atlas = a


static func _frame_name(a: OsteonData.Attachment, frame: int) -> String:
	var path := a.path if a.path != "" else a.name
	if a.seq_count <= 0:
		return path
	var digits := str(a.seq_start + frame)
	while digits.length() < a.seq_digits:
		digits = "0" + digits
	return path + digits


func build(sk: OsteonSkeleton) -> void:
	_matrices.resize(sk.bones.size())
	for b in sk.bones:
		_matrices[b.index] = Transform3D(Vector3(b.a, b.c, 0.0), Vector3(b.b, b.d, 0.0), Vector3(b.world_x, b.world_y, 0.0), Vector3.ZERO)
	var slots: Array = []
	var atts: Array = []
	var frames := PackedInt32Array()
	var colors := PackedColorArray()
	var clips := false
	var tint := sk.color
	for si in sk.draw_order:
		var slot := sk.slots[si]
		if not sk.bones[slot.bone].active:
			if clips:  # it may be the slot that ends a clip
				slots.append(slot)
				atts.append(null)
				frames.append(0)
				colors.append(tint)
			continue
		var att := sk.attachment_for(slot) if slot.attachment != "" else null
		var type := att.type if att != null else -1
		if type == OsteonData.AttachmentType.CLIPPING and use_clipping:
			clips = true
		elif type != OsteonData.AttachmentType.REGION and type != OsteonData.AttachmentType.MESH and type != OsteonData.AttachmentType.LINKED_MESH:
			if not clips:
				continue
			att = null
		slots.append(slot)
		atts.append(att)
		frames.append((slot.sequence_index if slot.sequence_index >= 0 else att.seq_setup) if att != null else 0)
		colors.append(tint * slot.color * att.color if att != null else tint)
	if clips:
		_atts = []  # clipped shapes change every frame
		_build_clipped(sk, slots, atts, frames, colors)
	elif atts == _atts and frames == _frames and not atts.is_empty():
		_update(sk, slots, colors)
	else:
		_atts = atts
		_frames = frames
		_colors = colors
		_start()
		for i in atts.size():
			_parts.append(_add_attachment(sk, slots[i], atts[i], frames[i], colors[i]))


func _start() -> void:
	batches.clear()
	_parts.clear()
	_cur = null
	_clipping = false


# The same attachments as in the last frame: only their positions and colours can be different.
func _update(sk: OsteonSkeleton, slots: Array, colors: PackedColorArray) -> void:
	for b in batches:
		b.points = PackedVector2Array()
	for i in slots.size():
		var part: Array = _parts[i]
		if part.is_empty():
			continue
		var batch: Batch = part[0]
		batch.points.append_array(sk.draw_points(slots[i], _atts[i], _matrices))
		if colors[i] != _colors[i]:
			for v in range(part[1], part[1] + part[2]):
				batch.colors[v] = colors[i]
	_colors = colors


func _build_clipped(sk: OsteonSkeleton, slots: Array, atts: Array, frames: PackedInt32Array, colors: PackedColorArray) -> void:
	_start()
	for i in slots.size():
		var slot: OsteonSkeleton.Slot = slots[i]
		var att: OsteonData.Attachment = atts[i]
		if att != null and att.type == OsteonData.AttachmentType.CLIPPING:
			_clip_convex = _convexes(_world_polygon(sk, slot, att))
			_clip_end = -1 if att.end_slot == "" else sk.data.find_slot(att.end_slot)
			_clipping = _clip_convex.size() > 0
			continue
		if att != null:
			_add_attachment(sk, slot, att, frames[i], colors[i])
		if _clipping and slot.index == _clip_end:
			_clipping = false


static func _world_polygon(sk: OsteonSkeleton, slot: OsteonSkeleton.Slot, att: OsteonData.Attachment) -> PackedFloat64Array:
	var out := PackedFloat64Array()
	var bone := sk.bones[slot.bone]
	var n := att.world_vertices_length
	out.resize(n)
	if not att.is_weighted():
		var i := 0
		while i + 1 < n:
			var vx := att.vertices[i]
			var vy := att.vertices[i + 1]
			out[i] = vx * bone.a + vy * bone.b + bone.world_x
			out[i + 1] = vx * bone.c + vy * bone.d + bone.world_y
			i += 2
		return out
	var b := 0
	var vi := 0
	var w := 0
	while w < n:
		var wx := 0.0
		var wy := 0.0
		var cnt := att.bones[b]
		b += 1
		for k in cnt:
			var bn := sk.bones[att.bones[b]]
			b += 1
			var vx := att.vertices[vi]
			var vy := att.vertices[vi + 1]
			var weight := att.vertices[vi + 2]
			wx += (vx * bn.a + vy * bn.b + bn.world_x) * weight
			wy += (vx * bn.c + vy * bn.d + bn.world_y) * weight
			vi += 3
		out[w] = wx
		out[w + 1] = wy
		w += 2
	return out


func _add_attachment(sk: OsteonSkeleton, slot: OsteonSkeleton.Slot, att: OsteonData.Attachment, frame: int, col: Color) -> Array:
	var tris := PackedInt32Array([0, 1, 2, 2, 3, 0])
	var src_uv := PackedFloat64Array(_REGION_UVS)
	if att.type != OsteonData.AttachmentType.REGION:
		var geom := sk.geometry(slot, att)
		if geom == null or geom.uvs.is_empty():
			return []
		tris = geom.triangles
		src_uv = geom.uvs
	var drawn := atlas.drawn(att, src_uv, frame)
	if drawn.is_empty():
		return []
	var uv: PackedVector2Array = drawn[1]
	var world := sk.draw_points(slot, att, _matrices)
	if world.size() != uv.size():
		return []
	var batch := _batch_for(drawn[0].page, sk.data.slots[slot.index].blend)
	if _clipping:
		var t := 0
		while t + 2 < tris.size():
			_clip_triangle(batch, world, uv, tris[t], tris[t + 1], tris[t + 2], col)
			t += 3
		return []
	var base := batch.points.size()
	batch.points.append_array(world)
	batch.uvs.append_array(uv)
	var part_colors := PackedColorArray()
	part_colors.resize(world.size())
	part_colors.fill(col)
	batch.colors.append_array(part_colors)
	var o := batch.indices.size()
	batch.indices.append_array(tris)
	if base > 0:
		for t in tris:
			batch.indices[o] = base + t
			o += 1
	return [batch, base, world.size()]


func _batch_for(page: int, blend: int) -> Batch:
	if _cur != null and _cur.page == page and _cur.blend == blend:
		return _cur
	_cur = Batch.new()
	_cur.page = page
	_cur.blend = blend
	batches.append(_cur)
	return _cur


# ---- clipping (Sutherland-Hodgman against the convex pieces of the clip polygon) ----

static func _area(p: PackedFloat64Array) -> float:
	var a := 0.0
	var n := p.size() / 2
	for i in n:
		var j := (i + 1) % n
		a += p[i * 2] * p[j * 2 + 1] - p[j * 2] * p[i * 2 + 1]
	return a / 2.0


static func _point_in_tri(px: float, py: float, ax: float, ay: float, bx: float, by: float, cx: float, cy: float) -> bool:
	var d1 := (px - bx) * (ay - by) - (ax - bx) * (py - by)
	var d2 := (px - cx) * (by - cy) - (bx - cx) * (py - cy)
	var d3 := (px - ax) * (cy - ay) - (cx - ax) * (py - ay)
	var neg := d1 < 0.0 or d2 < 0.0 or d3 < 0.0
	var pos := d1 > 0.0 or d2 > 0.0 or d3 > 0.0
	return not (neg and pos)


## Ear clipping into counter-clockwise triangles; every triangle is convex.
static func _convexes(poly: PackedFloat64Array) -> Array:
	var result: Array = []
	var n := poly.size() / 2
	if n < 3:
		return result
	var idx: Array[int] = []
	for i in n:
		idx.append(i)
	if _area(poly) < 0.0:
		idx.reverse()
	var guard := 0
	while idx.size() > 3 and guard < 10000:
		guard += 1
		var clipped := false
		for i in idx.size():
			var i0: int = idx[(i + idx.size() - 1) % idx.size()]
			var i1: int = idx[i]
			var i2: int = idx[(i + 1) % idx.size()]
			var ax := poly[i0 * 2]
			var ay := poly[i0 * 2 + 1]
			var bx := poly[i1 * 2]
			var by := poly[i1 * 2 + 1]
			var cx := poly[i2 * 2]
			var cy := poly[i2 * 2 + 1]
			if (bx - ax) * (cy - ay) - (by - ay) * (cx - ax) <= 0.0:
				continue  # reflex
			var inside := false
			for j in idx:
				if j == i0 or j == i1 or j == i2:
					continue
				if _point_in_tri(poly[j * 2], poly[j * 2 + 1], ax, ay, bx, by, cx, cy):
					inside = true
					break
			if inside:
				continue
			result.append(PackedFloat64Array([ax, ay, bx, by, cx, cy]))
			idx.remove_at(i)
			clipped = true
			break
		if not clipped:
			break
	if idx.size() == 3:
		var i0: int = idx[0]
		var i1: int = idx[1]
		var i2: int = idx[2]
		result.append(PackedFloat64Array([poly[i0 * 2], poly[i0 * 2 + 1], poly[i1 * 2], poly[i1 * 2 + 1], poly[i2 * 2], poly[i2 * 2 + 1]]))
	return result


static func _side(ax: float, ay: float, bx: float, by: float, px: float, py: float) -> float:
	return (bx - ax) * (py - ay) - (by - ay) * (px - ax)


## A polygon vertex being clipped: [x, y, u, v]
static func _lerp_v(a: Array, b: Array, t: float) -> Array:
	return [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t, a[3] + (b[3] - a[3]) * t]


func _clip_triangle(batch: Batch, w: PackedVector2Array, uv: PackedVector2Array, i0: int, i1: int, i2: int, col: Color) -> void:
	for convex in _clip_convex:
		var poly: Array = [
			[w[i0].x, w[i0].y, uv[i0].x, uv[i0].y],
			[w[i1].x, w[i1].y, uv[i1].x, uv[i1].y],
			[w[i2].x, w[i2].y, uv[i2].x, uv[i2].y]]
		for e in 3:
			if poly.is_empty():
				break
			var ex: float = convex[e * 2]
			var ey: float = convex[e * 2 + 1]
			var fx: float = convex[((e + 1) % 3) * 2]
			var fy: float = convex[((e + 1) % 3) * 2 + 1]
			var next: Array = []
			for i in poly.size():
				var cur: Array = poly[i]
				var prev: Array = poly[(i + poly.size() - 1) % poly.size()]
				var sc := _side(ex, ey, fx, fy, cur[0], cur[1])
				var sp := _side(ex, ey, fx, fy, prev[0], prev[1])
				if sc >= 0.0:
					if sp < 0.0:
						next.append(_lerp_v(prev, cur, sp / (sp - sc)))
					next.append(cur)
				elif sp >= 0.0:
					next.append(_lerp_v(prev, cur, sp / (sp - sc)))
			poly = next
		if poly.size() < 3:
			continue
		var base := batch.points.size()
		for p in poly:
			batch.points.append(Vector2(p[0], p[1]))
			batch.uvs.append(Vector2(p[2], p[3]))
			batch.colors.append(col)
		for k in range(1, poly.size() - 1):
			batch.indices.append(base)
			batch.indices.append(base + k)
			batch.indices.append(base + k + 1)
