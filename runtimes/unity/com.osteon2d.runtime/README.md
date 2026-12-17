# Osteon2D Runtime for Unity

Plays skeletal animations made in [Osteon2D](https://github.com/Divyash93/Osteon2D) (exported as JSON plus a libGDX atlas) in Unity 2021.3 or newer: meshes and weights, skins, animation mixing and queues, events, IK and transform constraints, clipping, tint black and blend modes.

## Install

Any one of:

- **Package Manager > + > Add package from git URL**:
  `https://github.com/Divyash93/Osteon2D.git?path=runtimes/unity/com.osteon2d.runtime#v0.2.0`
  (leave out `#v0.2.0` for the newest code).
- **Package Manager > + > Add package from tarball**: the `com.osteon2d.runtime-<version>.tgz` from the [Releases page](https://github.com/Divyash93/Osteon2D/releases).
- Unzip the tarball's `package` folder into your project's `Packages/` folder.

Then **Package Manager > Osteon2D Runtime > Samples > Basic > Import** for a ready-to-play character.

## Use

1. In Osteon2D: File > Export > JSON, and Tools > Texture Packer (same name), into one folder of your project.
2. Right-click the skeleton file > **Create > Osteon2D > Skeleton Data From Selection**.
3. **GameObject > Osteon2D > Skeleton Animation**, assign the data asset and an animation. Press Play.

```csharp
var anim = GetComponent<OsteonSkeletonAnimation>();
anim.State.SetMix("Run", "Jump", 0.1f);
anim.Play("Run");                                   // track 0, looping
anim.State.AddAnimation(0, "Idle", true, 0);        // queued after Run
anim.AnimationEvent += (track, e) => Debug.Log(e.name);
anim.SetSkin("Viper");
```

Add **OsteonBoneFollower** to any object to attach it to a bone.

Full guide: [docs/runtimes/USER_GUIDE.md](https://github.com/Divyash93/Osteon2D/blob/main/docs/runtimes/USER_GUIDE.md). Licence: see LICENSE.md.
