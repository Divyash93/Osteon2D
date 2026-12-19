# Osteon2D for Godot 4

Plays skeletal animations made in [Osteon2D](https://github.com/Divyash93/Osteon2D) (JSON or `.osteon` plus a libGDX `.atlas`) in Godot 4.3 or newer: meshes and weights, skins, mixing and queues, state machines, 1D blends, bone masks and additive tracks, events, IK, transform and physics constraints, clipping and blend modes.

## Install
- **AssetLib** tab in the Godot editor: search "Osteon2D", or
- download `Osteon2D-Godot-<version>.zip` from the [Releases page](https://github.com/Divyash93/Osteon2D/releases) and unzip it into your project (it contains `addons/osteon2d`).

Then Project > Project Settings > Plugins > enable **Osteon2D** (optional: the nodes register themselves).

## Use
1. In Osteon2D: File > Export > JSON, and File > Texture Packer (same name), into your project.
2. Add an **Osteon2DSprite** node and set **Skeleton Path** (the `.json`), **Atlas Path** (the `.atlas`) and **Animation**.

```gdscript
$Osteon2DSprite.set_mix("run", "jump", 0.1)
$Osteon2DSprite.play("run")
$Osteon2DSprite.add_animation("idle", true, 0.0)   # queued after run
```

For a state machine made in Osteon2D, set **States Path** and set its parameters: `$Osteon2DSprite.set_float("speed", 1.0)`, `$Osteon2DSprite.set_trigger("jump")`.

Add an **Osteon2DBoneFollower** to attach a node to a bone. Full guide: [docs/runtimes/USER_GUIDE.md](https://github.com/Divyash93/Osteon2D/blob/main/docs/runtimes/USER_GUIDE.md).
