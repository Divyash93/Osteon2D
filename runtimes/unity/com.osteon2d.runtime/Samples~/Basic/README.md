# Osteon2D basic sample

A small character with two animations, `wave` and `test`, exported from Osteon2D: `rig.json` (skeleton), `rig.atlas` and `rig.png` (packed images).

1. In the Project window, right-click `rig.json` > **Create > Osteon2D > Skeleton Data From Selection**. This makes `rig_SkeletonData.asset` next to it (it finds `rig.atlas` by name).
2. **GameObject > Osteon2D > Skeleton Animation**. In the Inspector, set **Skeleton Data Asset** to `rig_SkeletonData.asset` and **Animation Name** to `wave`.
3. Press Play.

To use your own character, export it the same way from Osteon2D: File > Export > JSON, then Tools > Texture Packer with the same name as the JSON.
