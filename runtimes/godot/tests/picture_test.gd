extends SceneTree
## Draws one frame with Osteon2DSprite exactly framed like the editor's "Osteon.exe --render" and compares the pictures.
## Needs a window (not --headless) because Godot only renders with a real graphics device.
##   godot --path runtimes/godot --script res://tests/picture_test.gd -- <skeleton.json> <atlas> <animation> <time> <editor.png> <out_prefix> [boxW boxH]
## Writes <out_prefix>_godot.png and <out_prefix>_diff.png and quits with 0 when the pictures match.

const PAD := 4            # Osteon.exe --render pads by 4 pixels
const CHANNEL_TOL := 48   # a pixel differs when a premultiplied channel is off by more than this (0..255)
const MAX_BAD := 0.005    # at most 0.5% of the solid pixels may differ
const MAX_COVERAGE := 0.01  # the covered area (sum of alpha) may differ by at most 1%
## How the two pictures are made comparable:
## - The editor writes straight alpha; Godot's transparent viewport holds premultiplied colour, and its default blend
##   squares the alpha of partly covered pixels. Both are turned into premultiplied colour with the true coverage.
## - Pixels that are partly transparent in either picture are edges. The editor samples each image file on its own,
##   the runtime samples a packed atlas, so their edge antialiasing differs; edges are covered by the area check instead.
## - A solid pixel only counts as different when no pixel within 1 pixel of it in the other picture matches, so a
##   sub-pixel shift of an outline is ignored while a wrong part, colour, image or draw order is not.


static func _editor_px(c: Color) -> Color:
	return Color(c.r * c.a, c.g * c.a, c.b * c.a, c.a)


static func _godot_px(c: Color) -> Color:
	return Color(c.r, c.g, c.b, sqrt(c.a))


static func _diff(p: Color, q: Color) -> float:
	return maxf(maxf(absf(p.r - q.r), absf(p.g - q.g)), maxf(absf(p.b - q.b), absf(p.a - q.a)))


static func _near_match(p: Color, px: Array, w: int, h: int, x: int, y: int, tol: float) -> bool:
	for dy in range(-1, 2):
		for dx in range(-1, 2):
			var nx := x + dx
			var ny := y + dy
			if nx >= 0 and ny >= 0 and nx < w and ny < h and _diff(p, px[ny * w + nx]) <= tol:
				return true
	return false


func _initialize() -> void:
	var a := OS.get_cmdline_user_args()
	var box := Vector2(400, 400)
	if a.size() > 7:
		box = Vector2(float(a[6]), float(a[7]))
	var sprite := Osteon2DSprite.new()
	sprite.skeleton_path = a[0]
	sprite.atlas_path = a[1]
	sprite.playing = false
	var vp := SubViewport.new()
	vp.transparent_bg = true
	vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	vp.add_child(sprite)
	root.add_child(vp)
	await process_frame  # the sprite loads itself in _ready; pose it after that
	if a[2] != "-":
		sprite.play(a[2], true)
	sprite.playing = false  # play() starts playback; hold the pose while the frame is drawn
	sprite.advance(0.0)
	sprite.advance(float(a[3]))
	# The same framing as the editor's export: fit the drawn points into the box, padded.
	var lo := Vector2(1e9, 1e9)
	var hi := Vector2(-1e9, -1e9)
	for b in sprite._builder.batches:
		for pt in b.points:
			lo = lo.min(Vector2(pt.x, -pt.y))
			hi = hi.max(Vector2(pt.x, -pt.y))
	var size := (hi - lo).max(Vector2(1e-3, 1e-3))
	var k := minf((box.x - PAD * 2) / size.x, (box.y - PAD * 2) / size.y)
	var w := int(ceil(size.x * k)) + PAD * 2
	var h := int(ceil(size.y * k)) + PAD * 2
	vp.size = Vector2i(w, h)
	sprite.scale = Vector2(k, k)
	sprite.position = Vector2(w, h) / 2.0 - (lo + size / 2.0) * k
	for i in 4:
		await process_frame
	var got := vp.get_texture().get_image()
	got.convert(Image.FORMAT_RGBA8)
	got.save_png(a[5] + "_godot.png")
	var want := Image.load_from_file(a[4])
	want.convert(Image.FORMAT_RGBA8)
	if want.get_size() != got.get_size():
		print("PICTURE FAIL %s:%s size: editor %s, godot %s" % [a[2], a[3], want.get_size(), got.get_size()])
		quit(1)
		return
	var diff := Image.create(w, h, false, Image.FORMAT_RGBA8)
	var ep: Array = []
	var gp: Array = []
	var cover_e := 0.0
	var cover_g := 0.0
	for y in h:
		for x in w:
			var p := _editor_px(want.get_pixel(x, y))
			var q := _godot_px(got.get_pixel(x, y))
			ep.append(p)
			gp.append(q)
			cover_e += p.a
			cover_g += q.a
	var solid := 0
	var bad := 0
	var total := 0.0
	var tol := CHANNEL_TOL / 255.0
	for y in h:
		for x in w:
			var p: Color = ep[y * w + x]
			var q: Color = gp[y * w + x]
			if p.a < 0.98 or q.a < 0.98:
				var e := absf(p.a - q.a)
				diff.set_pixel(x, y, Color(0, 0, e, 1))  # edges: blue by how much the coverage differs
				continue
			solid += 1
			var d := _diff(p, q)
			total += d
			if d > tol and not (_near_match(p, gp, w, h, x, y, tol) and _near_match(q, ep, w, h, x, y, tol)):
				bad += 1
				diff.set_pixel(x, y, Color(1, 0.1, 0.1, 1))
			else:
				diff.set_pixel(x, y, Color(d * 4.0, d * 4.0, d * 4.0, 1))
	diff.save_png(a[5] + "_diff.png")
	var bad_frac := float(bad) / maxf(1.0, float(solid))
	var cover := absf(cover_e - cover_g) / maxf(1.0, cover_e)
	var ok := solid > 0 and bad_frac <= MAX_BAD and cover <= MAX_COVERAGE
	print("PICTURE %s %s:%s  %dx%d  differing solid pixels %.2f%%  area difference %.2f%%  mean difference %.2f/255" % ["ok  " if ok else "FAIL", a[2], a[3], w, h, bad_frac * 100.0, cover * 100.0, total / maxf(1.0, float(solid)) * 255.0])
	quit(0 if ok else 1)
