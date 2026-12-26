# Using the Osteon2D runtimes: a step-by-step guide

Osteon2D ships runtimes that play your animations inside a game engine, a web page or a C / C++ program. Download them from the [Releases page](https://github.com/Divyash93/Osteon2D/releases/latest):

| Engine | Download | Status |
|---|---|---|
| **Godot 4.3+** | `Osteon2D-Godot-<version>.zip` | Core checked against the editor's own engine in headless Godot 4.7; the sprite node renders correctly in a real window. |
| **Unity 2021.3+** | `com.osteon2d.runtime-<version>.tgz`, or the git URL below | Core checked against the editor's engine. The Unity components, importers and shaders compile, but **have not yet been run inside a real Unity editor**. Please report anything that goes wrong. |
| **Web** (WebGL, PixiJS 8, Phaser 3) | `Osteon2D-Web-<version>.zip` | Core checked in Node; pictures checked against the editor in Edge. See the [web runtime README](../../runtimes/web/README.md). |
| **C / C++** (SDL 3, raylib, any engine) | `Osteon2D-C-<version>.zip` | Core checked against the editor's engine; SDL 3 and raylib pictures checked against the editor. See the [C runtime README](../../runtimes/c/README.md). |

This guide walks through Godot and Unity step by step. The web and C zips each contain examples and a sample character to start from.

All of them are covered by the [Osteon 2D Community License](../../LICENSE), like the editor: you may ship them inside games you sell, but not sell the runtimes themselves. They contain no Esoteric Software code.

---

## One click: File > Export to Game Engine

The quickest way: in Osteon2D choose **File > Export to Game Engine...**, pick **Unity** or **Godot** and your game project folder, and click **Export**. Osteon writes the skeleton, the atlas and its pages into the project (`Assets/Osteon2D/<name>/` or `res://osteon2d/<name>/`) and installs the runtime if the project does not have it:

- **Godot:** the addon is copied to `res://addons/osteon2d` and enabled in `project.godot` (other plugins stay enabled). A ready scene `<name>.tscn` with an **Osteon2DSprite** plays the start animation. Still add the export filters described in [Exporting your game](#exporting-your-game).
- **Unity:** the package is copied to `Packages/com.osteon2d.runtime` (Unity loads it by itself). Osteon also writes a small `<name>.osteonexport` file; when Unity imports it, the package creates `<name>_SkeletonData.asset` and `<name>.prefab` next to it. Drag the prefab into a scene and press Play. If the package was installed another way and is older, use the manual steps under [Show a character](#show-a-character-1).

Exporting again updates the files in place (the prefab and the scene are kept), so you can keep animating and re-export. The steps below do the same by hand.

## 1. Export from Osteon2D

Every runtime needs three things from the editor: the skeleton, the atlas and its page images.

1. **Skeleton.** Open your project and choose **File > Export...** (Ctrl+E), then pick **JSON**. Keep the default 4.2 layout. You get `name.json`.
   - The runtimes can also read the `.osteon` project file directly, so exporting JSON is optional while you iterate.
   - **Binary (`.skel`) is not supported by the runtimes yet.** Use JSON.
2. **Atlas.** Choose **File > Texture Packer...** (Ctrl+P).
   - *Input folder*: your project's images folder. Every PNG in it is packed.
   - *Output folder*: where the atlas goes.
   - *Atlas name*: use the **same name as the skeleton file** (for example `hero` for `hero.json`). Unity then finds it automatically.
   - Click **Pack**. You get `name.atlas` plus its PNG page: `name.png`, or `name_1.png`, `name_2.png`, ... when everything does not fit on one page.
3. Keep the skeleton, the `.atlas` and the PNG pages **together in one folder**.

> The image names in the atlas must match the attachment names in the skeleton. They do if you pack the same images folder the project uses.

---

## 2. Godot 4

### Install

1. Download `Osteon2D-Godot-<version>.zip` from the [Releases page](https://github.com/Divyash93/Osteon2D/releases) and unzip it into your project, so you have `res://addons/osteon2d/`.
   (Or copy `runtimes/godot/addons/osteon2d` from the source code.)
2. Optional: enable it under **Project > Project Settings > Plugins**. The nodes also work without it, because they register themselves with `class_name`.

### Show a character

1. Copy the exported files (`hero.json` or `hero.osteon`, `hero.atlas`, `hero.png`) into the project, for example `res://characters/hero/`.
2. Add a node of type **Osteon2DSprite** to your scene.
3. In the Inspector:
   - **Skeleton Path**: the `.json` or `.osteon` file.
   - **Atlas Path**: the `.atlas` file.
   - **Skin**: `default`, or another skin name.
   - **Animation**: the animation to play, for example `idle`.
4. The character appears and animates in the editor straight away.

Other Inspector properties:

| Property | What it does |
|---|---|
| `loop` | Loop the animation set in the Inspector. |
| `playing` | Pause or resume. |
| `speed_scale` | Playback speed (1 = normal). |
| `update_mode` | `PROCESS` (every frame), `PHYSICS` (physics ticks) or `MANUAL` (you call `advance(delta)`). |
| `flip_h`, `flip_v` | Mirror the character. |
| `clipping` | Apply clipping attachments. |
| `debug_bones` | Draw the bones on top, for checking. |

### Control it from a script

```gdscript
extends Node2D

@onready var hero: Osteon2DSprite = $Hero

func _ready() -> void:
    hero.set_default_mix(0.15)            # crossfade between any two animations
    hero.set_mix("run", "jump", 0.05)     # a quicker one for this pair
    hero.play("idle")                     # track 0, looping
    hero.animation_event.connect(_on_event)
    hero.animation_completed.connect(_on_completed)

func _unhandled_input(e: InputEvent) -> void:
    if e.is_action_pressed("jump"):
        hero.play("jump", false)          # play once...
        hero.add_animation("idle", true)  # ...then go back to idle

func _on_event(track: int, event_name: String, i: int, f: float, s: String) -> void:
    if event_name == "footstep":
        $StepSound.play()

func _on_completed(track: int, animation_name: String) -> void:
    print(animation_name, " finished")
```

More calls:

| Call | What it does |
|---|---|
| `play(name, loop := true, track := 0)` | Start an animation now (crossfading from the current one). |
| `add_animation(name, loop := true, delay := 0.0, track := 0)` | Queue one after the current animation. |
| `fade_out(mix := 0.2, track := 0)` | Fade a track out. |
| `stop(track := 0)` | Clear a track at once. |
| `set_skin(name)` | Switch skin. |
| `set_attachment(slot, attachment)` | Show a different image in a slot. An empty string goes back to what the animation shows. |
| `get_animation_names()`, `get_skin_names()`, `get_bone_names()` | List what the skeleton contains. |
| `get_bone_position(bone)`, `get_bone_rotation(bone)` | Where a bone is right now, in the sprite node's local space. |
| `reload()` | Load the files again after re-exporting. |

Signals: `animation_event`, `animation_completed` (a one-shot animation ended), `animation_looped` (each pass of a looping one), `state_entered`, `state_exited`, `world_updated`, `skeleton_loaded`.

**Tracks** let animations play on top of each other. For example, legs run on track 0 while an "aim" animation plays on track 1: `hero.play("aim", true, 1)`.

### Attach something to a bone

Add an **Osteon2DBoneFollower** node, set **Sprite Path** to the Osteon2DSprite and **Bone Name** to the bone (for example `hand_r`). Its children then follow that bone. Use `follow_position`, `follow_rotation`, `follow_scale`, `local_offset` and `rotation_offset_degrees` to fine-tune.

### Exporting your game

Godot does not pack unknown file types by default. Under **Project > Export > Resources**, add `*.osteon, *.json, *.atlas` to **Filters to export non-resource files/folders**, or the character will be missing in the exported game.

---

## 3. Unity

> **Not yet tested inside a real Unity editor.** The code compiles against the Unity APIs it uses, and the animation core gives the same results as the Osteon2D editor. The scene components, importers and shaders still need a first real run. If something breaks, please open an issue with the Unity version and the console error.

### Install

Open **Window > Package Manager**, click **+**, then one of:

- **Add package from git URL...** and paste `https://github.com/Divyash93/Osteon2D.git?path=runtimes/unity/com.osteon2d.runtime#v0.3.3`
  (change `v0.3.3` to the release you want);
- **Add package from tarball...** and pick `com.osteon2d.runtime-<version>.tgz` from the [Releases page](https://github.com/Divyash93/Osteon2D/releases);
- **Add package from disk...** and pick `runtimes/unity/com.osteon2d.runtime/package.json` in the source code.

Then, in the Package Manager, select **Osteon2D Runtime > Samples > Basic > Import** for a ready-made character to try.

### Show a character

1. Copy the exported files (`hero.json` or `hero.osteon`, `hero.atlas`, `hero.png`) into one folder under `Assets/`.
   The package imports `.osteon` and `.atlas` files as text assets automatically.
2. In the Project window, right-click the skeleton file (`hero.json` or `hero.osteon`) and choose **Create > Osteon2D > Skeleton Data From Selection**.
   - This creates `hero_SkeletonData.asset`, linked to the atlas next to it (`hero.atlas`, or the only `.atlas` in that folder) and its page images, with one material per page and blend mode.
   - It also sets the atlas page images to the import settings an atlas needs: no mipmaps, no compression, Clamp wrapping and *Alpha Is Transparency*. Without these, edges between packed images bleed and outlines get dark fringes. The Console says when it changed them.
3. Choose **GameObject > Osteon2D > Skeleton Animation**, or add the **Osteon2D/Skeleton Animation** component to any GameObject.
4. Drag the data asset into **Skeleton Data Asset**, and type an animation name into **Animation Name**.
5. The character previews in the Scene view (**Preview In Edit Mode**) and plays when you press Play.

Settings on the **Skeleton Data** asset:

| Field | What it does |
|---|---|
| `scale` | Pixels to Unity units. The default `0.01` means 100 pixels = 1 unit. |
| `defaultMix` | Default crossfade time between animations, in seconds. |

Settings on the **Skeleton Animation** component:

| Field | What it does |
|---|---|
| `initialSkin` | Skin at start (`default`). |
| `animationName`, `loop` | What plays at start. |
| `timeScale` | Playback speed. |
| `updateMode` | `Update`, `LateUpdate`, `FixedUpdate` or `Manual` (you call `Advance(delta)`). |
| `flipX`, `flipY` | Mirror the character. |
| `tintBlack` | Use the two-colour (tint black) shader. |
| `clipping` | Apply clipping attachments. |
| `sortingLayerName`, `sortingOrder` | 2D sorting, like a SpriteRenderer. |

### Control it from a script

```csharp
using UnityEngine;
using Osteon2D;

public class HeroController : MonoBehaviour
{
    OsteonSkeletonAnimation anim;

    void Start()
    {
        anim = GetComponent<OsteonSkeletonAnimation>();
        anim.State.SetMix("run", "jump", 0.05f);     // crossfade for this pair
        anim.Play("idle");                           // track 0, looping
        anim.AnimationEvent += (track, e) =>
        {
            if (e.name == "footstep") GetComponent<AudioSource>().Play();
        };
    }

    void Update()
    {
        if (Input.GetButtonDown("Jump"))
        {
            anim.Play("jump", false);                   // play once...
            anim.State.AddAnimation(0, "idle", true, 0); // ...then back to idle
        }
        anim.flipX = Input.GetAxisRaw("Horizontal") < 0;
    }
}
```

More calls:

| Call | What it does |
|---|---|
| `Play(name, loop = true, track = 0)` | Start an animation now. |
| `State.AddAnimation(track, name, loop, delay)` | Queue one after the current animation. |
| `State.SetMix(from, to, seconds)` | Crossfade time for one pair. |
| `State.ClearTrack(track)` | Stop a track. |
| `SetSkin(name)` | Switch skin. |
| `SetAttachment(slot, attachment)` | Show a different image in a slot. |
| `BoneWorldPosition(bone)` | Where a bone is, in world space. |
| `Initialize(true)` | Reload after replacing the data. |

Events: `AnimationEvent` (each event key the playhead passes; `e.name`, `e.intValue`, `e.floatValue`, `e.stringValue`), `AnimationCompleted` (track and animation name, each time an animation reaches its end), `StateEntered` and `StateExited` (state machines), `UpdateWorld` (after the pose is computed, a good place to adjust bones) and `MeshRebuilt`.

### Attach something to a bone

Add the **Osteon2D/Bone Follower** component to a GameObject, set **Skeleton Animation** and **Bone Name**. Use `followPosition`, `followRotation`, `followScale`, `localOffset` and `rotationOffset` to fine-tune.

---

## State machines

A state machine made in **Window > State Machine** plays in your game as it does in the editor: the runtime picks the animations and crossfades, and your code only sets the parameters. **File > Export > JSON** and **Export to Game Engine** write it as `<name>.states.json` next to the skeleton.

**Godot:** set **States Path** on the Osteon2DSprite (Export to Game Engine does it for you).

```gdscript
func _physics_process(_delta: float) -> void:
    hero.set_float("speed", absf(velocity.x) / max_speed)
    hero.set_bool("grounded", is_on_floor())
    if Input.is_action_just_pressed("jump"):
        hero.set_trigger("jump")

func _ready() -> void:
    hero.state_entered.connect(func(state_name): print("now in ", state_name))
```

**Unity:** set **State Machine Json** on the Skeleton Data asset and tick **Use State Machine** on the component.

```csharp
anim.SetFloat("speed", Mathf.Abs(body.velocity.x) / maxSpeed);
if (Input.GetButtonDown("Jump")) anim.SetTrigger("jump");
anim.StateEntered += state => Debug.Log(state);
```

**Web:** `setStateMachine` takes the file's text or the parsed object and returns the runner. The player, the PixiJS container and the Phaser object all have it.

```js
const machine = player.setStateMachine(await (await fetch("hero.states.json")).text());
machine.setFloat("speed", 1);
machine.setTrigger("jump");
machine.onEnter = (state) => console.log(state);
```

**C:** the runner takes the place of `osteon_animation_state_update`.

```c
osteon_state_machine* machine = osteon_state_machine_load_file("hero.states.json", error, sizeof error);
osteon_state_machine_runner* runner = osteon_state_machine_runner_create(machine);
/* each frame: */
osteon_state_machine_runner_set_number(runner, "speed", speed);
if (jumped) osteon_state_machine_runner_set_trigger(runner, "jump");
osteon_state_machine_runner_update(runner, dt, state);
```

A trigger stays set until a transition uses it. The machine plays on track 0, so tracks 1 and up are free for layers.

## Layers, masks and blends

**Masks** limit a track to some bones and everything below them: the legs run while the upper body aims. **Additive** tracks add their motion to what is below, for breathing or recoil. **Fade out** takes a track away smoothly. A **1D blend** mixes animations along a number and keeps their steps together.

Godot:

```gdscript
hero.set_track_mask(1, ["chest"])          # track 1 moves the chest and everything on it
hero.play("aim", true, 1)
hero.fade_out(0.2, 1)                      # later: back to what track 0 does
hero.set_track_additive(2, true)
hero.play("breathe", true, 2)
hero.play_blend({"idle": 0.0, "walk": 1.0, "run": 2.0}, 0.0)
hero.set_blend_value(1.4)                  # between walk and run
```

Unity:

```csharp
anim.State.SetTrackMask(1, "chest");
anim.Play("aim", true, 1);
anim.State.SetEmpty(1, 0.2f);
anim.State.SetTrackAdditive(2, true);
var move = anim.State.SetBlend(0, new[] { new BlendClip("idle", 0), new BlendClip("walk", 1), new BlendClip("run", 2) }, 0);
anim.State.SetBlendValue(move, 1.4f);
```

Web (`player.state`, or your own `AnimationState`):

```js
state.setTrackMask(1, ["chest"]);
state.setAnimationByName(1, "aim", true);
state.setEmpty(1, 0.2);
state.setTrackAdditive(2, true);
const move = state.setBlend(0, [{ animation: "idle", at: 0 }, { animation: "walk", at: 1 }, { animation: "run", at: 2 }], 0);
state.setBlendValue(move, 1.4);
```

C: `osteon_animation_state_set_track_mask`, `osteon_animation_state_set_empty`, `osteon_animation_state_set_track_additive`, `osteon_animation_state_set_blend` and `osteon_animation_state_set_blend_value`.

Additive tracks add the difference from the setup pose, so make those animations start from it.

## Physics

Physics constraints (hair, tails, capes) run in every runtime. In Godot, Unity, the web player, PixiJS and Phaser there is nothing to switch on.

- **Moving through the world:** in Godot and Unity the hair also reacts when the node itself moves. **Movement Physics** sets how much: 0 turns it off.
- **Teleports and respawns:** call `reset_physics()` (Godot), `ResetPhysics()` (Unity), `skeleton.resetPhysics()` (web) or `osteon_skeleton_reset_physics(sk)` (C) so that the hair does not whip across the screen.
- **Your own loop:** with `osteon.js` or `osteon.h` alone, call `skeleton.update(dt)` / `osteon_skeleton_update(sk, dt)` each frame. Without it physics stands still.

---

## Ragdoll

> Not in the download yet: this comes with the next version.

A ragdoll made in **Window > Ragdoll** is exported as `name.ragdoll.json`. The runtimes bring their own small simulation, so a fall looks the same in every engine and needs no physics bodies on the bones. The character lands on your level, keeps its speed, and gets up again.

**Godot:** set **Ragdoll Path** on the `Osteon2DSprite` (Export to Game Engine does it for you) and **Ragdoll Collision Mask** to the layers of your level.

```gdscript
func die() -> void:
    $Hero.start_ragdoll(velocity)              # keeps the speed it had
    await $Hero.ragdoll_rested                 # it lies still

func stand_up() -> void:
    global_position.x = $Hero.get_ragdoll_position().x   # get up where it lies
    $Hero.play("idle")
    $Hero.get_up(0.4)

func hurt(from: Vector2) -> void:
    $Hero.hit("chest", (global_position - from).normalized() * 600)   # knocked, then springs back
```

Also: `start_ragdoll_part("arm")`, `stop_ragdoll()`, `grab_ragdoll(point)`, `move_ragdoll_grab(point)`, `release_ragdoll()`, `is_ragdoll_active()` and the signal `ragdoll_ended`. The physics bodies the sprite sits under (your `CharacterBody2D`) are left out of the collision. Stop moving that body yourself while the ragdoll runs.

**Unity:** set **Ragdoll Json** on the Skeleton Data asset and add an **Osteon Ragdoll** component next to the Skeleton Animation (Export to Game Engine does both for a new prefab). It lands on 2D colliders.

```csharp
var ragdoll = GetComponent<OsteonRagdoll>();
ragdoll.StartRagdoll(body.velocity);
ragdoll.Rested += () => Debug.Log("lies still");
ragdoll.Hit("chest", new Vector2(6, 2));       // knocked, then springs back
transform.position = new Vector3(ragdoll.BodyPosition.x, transform.position.y, 0);
ragdoll.GetUp(0.4f);
```

**Web** (`Player`, PixiJS and Phaser): everything is in skeleton units, y up.

```js
const ragdoll = player.setRagdoll(await (await fetch("hero.ragdoll.json")).text(), [
  { type: "ground", x: 0, y: 0, nx: 0, ny: 1 },            // a floor: a point and which way is out
  { type: "box", x: 400, y: 50, w: 200, h: 100, angle: 0 },
]);
ragdoll.start(player.skeleton, 300, 200);
ragdoll.hit(player.skeleton, "chest", 600, 100);
ragdoll.getUp(0.4);
```

**C / C++:** call the update after the animation is applied and before the world transforms.

```c
osteon_ragdoll_data* settings = osteon_ragdoll_data_load_file("hero.ragdoll.json", error, sizeof error);
osteon_ragdoll* rag = osteon_ragdoll_create(data, settings);
osteon_ragdoll_start(rag, skeleton, 300, 200);
/* every frame */
osteon_animation_state_apply(state, skeleton);
osteon_ragdoll_update(rag, skeleton, dt);
osteon_skeleton_update_world_transform(skeleton);
```

Your own loop in C# or JavaScript works the same way: apply, `ragdoll.update(skeleton, dt)`, then the world transforms.

- **Slopes and moving things:** in `osteon.js` and `osteon.h`, give the ragdoll a `collide` function that asks your game what is near a point. Godot and Unity already do this.
- **Footsteps in a fall:** while the body is only limp the animation waits, so its events do not fire. In your own loop, skip the animation update while `limp` is true.
- **Muscles:** `strength` from 0 (limp) to 1 (stiff) overrides the values from the editor. Lower it over a second for a character that slowly loses its strength.
- **Limits:** the parts of one character do not collide with each other, and a ragdoll does not push the game's own physics bodies.

---

## Root motion

A walk or run whose hips (or root) move forward can play in place while your game moves the object by the same amount, so the feet do not slide. The runtimes read the bone's travel from its translate keys in the exported animation, so this works with every animation, made in place or not. Call the helper every frame after the animation is applied: it keeps the bone in place and returns how far it moved.

- **Bone**: the bone that carries the body. Leave it empty to use the first child of the root that moves.
- **Axes**: X only by default; add Y for climbing or jumps that travel.
- **Mode**: linear (default) moves the object at the steady speed of the loop and leaves the bob and the push of each step in the pose; all moves the object by all of the bone's motion.

Web:

```js
import { RootMotion } from "./osteon.js";
const rm = new RootMotion(state, skeleton, "hips", { x: true, y: false, mode: "linear" });
// each frame, after state.apply(skeleton) and before skeleton.updateWorldTransform():
const d = rm.update();          // { x, y } in skeleton units, y up
player.x += d.x * scale;
console.log(rm.speed("walk"));  // units per second over one loop
```

Godot:

```gdscript
@onready var hero: Osteon2DSprite = $Hero
var root_motion: OsteonRootMotion

func _ready() -> void:
    root_motion = OsteonRootMotion.new(hero, "hips")   # x only, linear
    hero.play("walk")

func _physics_process(delta: float) -> void:
    velocity = root_motion.take() / delta   # pixels, already flipped and scaled like the sprite
    move_and_slide()
```

Unity: add **Osteon Root Motion** next to the **Osteon Skeleton Animation** component. It moves the GameObject by default. Turn **Move Transform** off and call `Take()` to move a Rigidbody2D or a character controller yourself. From code without the component: `var rm = new RootMotion(anim.State, anim.Skeleton, "hips"); anim.UpdateLocal += a => rm.Update();`.

---

## Hitboxes and hurtboxes

A box is a bounding box attachment. Its kind is its name prefix, on the attachment name first, then the slot name (any case): `hit_` deals damage, `hurt_` takes damage, `push_` keeps bodies apart. The editor colours them red (`ff3333ff`), blue (`3399ffff`) and yellow (`ffcc33ff`); the colour is exported as nonessential data, so read the kind from the name. A box is active while its slot shows it, so animations turn hitboxes on and off with attachment keys. Each runtime returns the boxes the current pose shows, in skeleton world space, and has a separating axis overlap test (exact for convex polygons):

```js
// Web (osteon.js): after skeleton.updateWorldTransform()
import { overlaps } from "./osteon.js";
for (const hit of attacker.getBoxes("hit_"))          // {name, slot, kind: "hit", polygon: [x, y, ...]}
  for (const hurt of defender.getBoxes("hurt_"))
    if (overlaps(hit.polygon, hurt.polygon)) onHit(hit.name, hurt.name);
```

- **Godot**: `OsteonBoxes.get_boxes(sprite.skeleton, "hit_")` returns dictionaries `{name, slot, kind, polygon}`; `OsteonBoxes.to_global_polygon(sprite, polygon)` moves a polygon to canvas space (flips included); `OsteonBoxes.overlaps(a, b)`.
- **Unity**: `Boxes.GetBoxes(skeleton, "hit_")` and `Boxes.Overlaps(a, b)` in the core; `skeletonAnimation.GetWorldBoxes("hit_")` gives the polygons in Unity world space, and `OsteonHitboxes.Hits(a, "hit_", b, "hurt_")` tests two characters.
- **C**: `osteon_skeleton_slot_box(sk, slot)` gives a slot's box kind (`OSTEON_BOX_HIT`, ...) or -1, `osteon_skeleton_box_vertices()` its world polygon, and `osteon_polygons_overlap()` the test.

## 4. Updating art or animation

1. Change the project in Osteon2D and save it.
2. Export the JSON again, and run the Texture Packer again if any images changed.
3. Overwrite the files in your game project.
   - **Godot:** the sprite reloads when the paths change. Otherwise call `reload()` or reopen the scene.
   - **Unity:** the text assets reimport. Reselect the component, or call `Initialize(true)` from code.

## 5. What the runtimes do not support yet

- Path constraints and slider constraints: they are loaded but not applied, and their bones keep the animated pose. The editor warns you when you export a skeleton that uses them.
- Spine 4.3 transform-constraint property links.
- Binary `.skel` files.
- Unity UI (Canvas) rendering, and Timeline or Mecanim integration.
- Tint black in Godot. Screen blend mode in Godot is drawn as additive.

## 6. Troubleshooting

| Problem | Fix |
|---|---|
| Nothing shows up | Check the skeleton and atlas paths, and that the animation and skin names are spelled exactly as in Osteon2D. |
| Some images are missing | The atlas was packed from a different images folder, or images were added after packing. Run the Texture Packer again on the folder the project uses. |
| The character is huge or tiny (Unity) | Change `scale` on the Skeleton Data asset (0.01 = 100 px per unit). |
| Works in the Godot editor but not in the exported game | Add `*.osteon, *.json, *.atlas` to the export resource filters. |
| "No .atlas file was found" (Unity) | Put the `.atlas` next to the skeleton file, ideally with the same name. |
| Blurry edges, lines between images or dark outlines (Unity) | The atlas PNGs have the wrong import settings. Run **Skeleton Data From Selection** again, which fixes them, or set them by hand: Texture Type *Default*, *Alpha Is Transparency* on, *Generate Mip Maps* off, Wrap Mode *Clamp*, Compression *None*. |
| Works in the editor, wrong colours or blending in a built game (Unity) | Select the Skeleton Data asset once in the editor and save the project. It then stores its shader references, so Unity includes the Osteon2D shaders in the build. |
| A Unity error you cannot explain | Please open an issue: the Unity layer has not been tested in the real editor yet. |

Questions and bug reports: <https://github.com/Divyash93/Osteon2D/issues>
