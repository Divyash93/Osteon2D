class_name OsteonBoxes
extends RefCounted
## Hitboxes and hurtboxes: the bounding boxes a skeleton shows right now, in world space, and a polygon overlap test.
## A box's kind comes from its name prefix: "hit_" (deals damage), "hurt_" (takes damage) or "push_" (keeps bodies apart),
## on the attachment name first, then the slot name. Osteon colours them red, blue and yellow.
##
##   var mine := OsteonBoxes.get_boxes(sprite_a.skeleton, "hit_")
##   var theirs := OsteonBoxes.get_boxes(sprite_b.skeleton, "hurt_")
##   for h in mine:
##       for t in theirs:
##           if OsteonBoxes.overlaps(OsteonBoxes.to_global_polygon(sprite_a, h.polygon), OsteonBoxes.to_global_polygon(sprite_b, t.polygon)):
##               print(h.name, " hits ", t.name)


## "hit", "hurt" or "push" from a name's prefix (any case), or "".
static func box_kind(box_name: String) -> String:
	var n := box_name.to_lower()
	for k in ["hit", "hurt", "push"]:
		if n.begins_with(k + "_"):
			return k
	return ""


## The bounding boxes the slots show in the current pose (after update_world_transform), in skeleton space (y up). With a
## prefix such as "hit_", only boxes whose attachment or slot name starts with it (any case). Each is a Dictionary
## {name: String, slot: int, kind: String, polygon: PackedFloat64Array of x, y pairs}.
static func get_boxes(sk: OsteonSkeleton, prefix := "") -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	var pre := prefix.to_lower()
	for slot in sk.slots:
		if slot.attachment == "" or not sk.bones[slot.bone].active:
			continue
		var att := sk.attachment_for(slot)
		if att == null or att.type != OsteonData.AttachmentType.BOUNDING_BOX:
			continue
		var slot_name: String = sk.data.slots[slot.index].name
		if pre != "" and not att.name.to_lower().begins_with(pre) and not slot_name.to_lower().begins_with(pre):
			continue
		var poly := box_vertices(sk, slot, att)
		if poly.size() < 6:
			continue
		var kind := box_kind(att.name)
		if kind == "":
			kind = box_kind(slot_name)
		out.append({"name": att.name, "slot": slot.index, "kind": kind, "polygon": poly})
	return out


## World vertices (x, y pairs) of a bounding box on a slot, weighted or not, with the slot's deform.
static func box_vertices(sk: OsteonSkeleton, slot: OsteonSkeleton.Slot, att: OsteonData.Attachment) -> PackedFloat64Array:
	var out := PackedFloat64Array()
	var bone := sk.bones[slot.bone]
	var use_deform := slot.deform.size() > 0 and slot.deform_for == att.name and slot.deform.size() == att.deform_length()
	var count := att.world_vertices_length
	out.resize(count)
	if not att.is_weighted():
		var v := att.vertices
		var i := 0
		while i + 1 < count and i + 1 < v.size():
			var vx := v[i]
			var vy := v[i + 1]
			if use_deform:
				vx += slot.deform[i]
				vy += slot.deform[i + 1]
			out[i] = vx * bone.a + vy * bone.b + bone.world_x
			out[i + 1] = vx * bone.c + vy * bone.d + bone.world_y
			i += 2
		return out
	var b := 0
	var vi := 0
	var fi := 0
	var w := 0
	while w < count:
		var wx := 0.0
		var wy := 0.0
		var n := att.bones[b]
		b += 1
		for k in n:
			var bn := sk.bones[att.bones[b]]
			b += 1
			var vx := att.vertices[vi]
			var vy := att.vertices[vi + 1]
			var weight := att.vertices[vi + 2]
			if use_deform:
				vx += slot.deform[fi]
				vy += slot.deform[fi + 1]
			wx += (vx * bn.a + vy * bn.b + bn.world_x) * weight
			wy += (vx * bn.c + vy * bn.d + bn.world_y) * weight
			vi += 3
			fi += 2
		out[w] = wx
		out[w + 1] = wy
		w += 2
	return out


## A polygon from get_boxes in the global (canvas) space of the Osteon2DSprite that draws the skeleton, flips included,
## as flat x, y pairs (pass it to overlaps).
static func to_global_polygon(sprite: Osteon2DSprite, polygon: PackedFloat64Array) -> PackedFloat64Array:
	var f := Vector2(-1.0 if sprite.flip_h else 1.0, -1.0 if sprite.flip_v else 1.0)
	var out := PackedFloat64Array()
	out.resize(polygon.size())
	var i := 0
	while i + 1 < polygon.size():
		var g := sprite.to_global(Vector2(polygon[i], -polygon[i + 1]) * f)
		out[i] = g.x
		out[i + 1] = g.y
		i += 2
	return out


## True when two polygons (flat x, y pairs) overlap or touch: the separating axis test (exact for convex polygons).
static func overlaps(a: PackedFloat64Array, b: PackedFloat64Array) -> bool:
	if a.size() < 6 or b.size() < 6:
		return false
	return not _separated(a, a, b) and not _separated(b, a, b)


static func _separated(p: PackedFloat64Array, a: PackedFloat64Array, b: PackedFloat64Array) -> bool:
	var n := p.size() >> 1
	for i in n:
		var j := (i + 1) % n
		var ax := -(p[j * 2 + 1] - p[i * 2 + 1])
		var ay := p[j * 2] - p[i * 2]
		if ax == 0.0 and ay == 0.0:
			continue
		var ra := _project(a, ax, ay)
		var rb := _project(b, ax, ay)
		if ra.y < rb.x or rb.y < ra.x:
			return true
	return false


static func _project(p: PackedFloat64Array, ax: float, ay: float) -> Vector2:
	var mn := INF
	var mx := -INF
	var k := 0
	while k + 1 < p.size():
		var d := p[k] * ax + p[k + 1] * ay
		mn = minf(mn, d)
		mx = maxf(mx, d)
		k += 2
	return Vector2(mn, mx)
