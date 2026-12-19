# Osteon2D Runtime for Unity

Plays skeletal animations made in [Osteon2D](https://github.com/Divyash93/Osteon2D) (exported as JSON plus a libGDX atlas) in Unity 2021.3 or newer: meshes and weights, skins, animation mixing and queues, state machines, 1D blends, bone masks and additive tracks, events, IK, transform and physics constraints, clipping, tint black and blend modes.

## Install

Any one of:

- **Package Manager > + > Add package from git URL**:
  `https://github.com/Divyash93/Osteon2D.git?path=runtimes/unity/com.osteon2d.runtime#v0.3.1`
  (change `v0.3.1` to the release you want).
- **Package Manager > + > Add package from tarball**: the `com.osteon2d.runtime-<version>.tgz` from the [Releases page](https://github.com/Divyash93/Osteon2D/releases).
- Unzip the tarball's `package` folder into your project's `Packages/` folder.

Then **Package Manager > Osteon2D Runtime > Samples > Basic > Import** for a ready-to-play character.

## One click from Osteon2D

In Osteon2D, **File > Export to Game Engine...**, pick **Unity** and your project folder, and press **Export**. Osteon2D copies this package into `Packages/` if the project does not have it, and writes the character into `Assets/Osteon2D/<name>/`. When Unity imports it, a `<name>.prefab` appears in that folder: drag it into a scene and press Play.

## Use

1. In Osteon2D: File > Export > JSON, and File > Texture Packer (same name), into one folder of your project.
2. Right-click the skeleton file > **Create > Osteon2D > Skeleton Data From Selection**.
3. **GameObject > Osteon2D > Skeleton Animation**, assign the data asset and an animation. Press Play.

```csharp
var anim = GetComponent<OsteonSkeletonAnimation>();
anim.State.SetMix("Run", "Jump", 0.1f);
anim.Play("Run");                                   // track 0, looping
anim.State.AddAnimation(0, "Idle", true, 0);        // queued after Run
anim.AnimationEvent += (track, e) => Debug.Log(e.name);
anim.AnimationCompleted += (track, name) => Debug.Log(name + " finished");
anim.SetSkin("Viper");
```

For a state machine made in Osteon2D, set **State Machine Json** on the data asset, tick **Use State Machine**, and set its parameters: `anim.SetFloat("speed", 1); anim.SetTrigger("jump");`.

Add **OsteonBoneFollower** to any object to attach it to a bone.

Full guide: [docs/runtimes/USER_GUIDE.md](https://github.com/Divyash93/Osteon2D/blob/main/docs/runtimes/USER_GUIDE.md). Licence: see LICENSE.md.
