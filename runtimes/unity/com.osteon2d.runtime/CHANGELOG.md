# Changelog

## [Unreleased]
### Added
- Ragdolls made in Osteon2D (`<name>.ragdoll.json`): the `OsteonRagdoll` component with `StartRagdoll`, `StartPart`, `Hit`, `GetUp`, `Grab`, `Rested` and `Ended`. Bodies land on 2D colliders.
- `BeforeWorldTransform` event and `holdAnimation` on `OsteonSkeletonAnimation`.

## [0.3.3] - 2026-12-24
- No changes in the runtime; the version follows the editor.

## [0.3.2] - 2026-12-19
- No changes in the runtime; the version follows the editor.

## [0.3.1] - 2026-12-19
### Added
- State machines made in Osteon2D (`<name>.states.json`): `useStateMachine`, `SetBool`, `SetFloat`, `SetInt`, `SetTrigger`, `StateEntered`, `StateExited`.
- 1D blends (`SetBlend`, `SetBlendValue`), bone masks (`SetTrackMask`), additive tracks (`SetTrackAdditive`) and fading a track out (`SetEmpty`).
- Physics constraints, with `movementPhysics` and `ResetPhysics`.
- `AnimationCompleted` event.

### Changed
- Crossfades blend the whole pose, also when one is cut short by another: no more jumps.
- Playing an animation no longer makes garbage memory each frame.

## [0.3.0] - 2026-12-18
### Added
- Hitbox helpers: `Boxes` and the `OsteonHitboxes` component read hitbox, hurtbox and pushbox slots and test overlaps.
- Root motion: `RootMotion` and the `OsteonRootMotion` component hand a walk or run's movement to your game.
- Editor: `OsteonAutoSetup` makes a ready prefab when Osteon's Export to Game Engine writes into the project.

## [0.2.3] - 2026-12-18

### Changed
- Version number matches the Osteon2D 0.2.3 editor. No runtime changes.

## [0.2.2] - 2026-12-17

### Changed
- Version number matches the Osteon2D 0.2.2 editor. No runtime changes.

## [0.2.1] - 2026-12-17

### Changed
- Version number matches the Osteon2D 0.2.1 editor. No runtime changes.

## [0.2.0] - 2026-12-17
- Installable from a git URL or a tarball (the package now carries its Unity .meta files).
- Basic sample (Package Manager > Samples).
- Plays the same poses as the Osteon2D 0.2.0 editor (checked on every change).

## [0.1.0] - 2026-11-05
- First release: SkeletonAnimation (MeshRenderer), skeleton data asset and importers, bone follower, default and tint-black shaders, clipping, skins, mixing and events.
