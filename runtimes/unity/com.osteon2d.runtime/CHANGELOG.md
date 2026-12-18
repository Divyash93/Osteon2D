# Changelog

## [Unreleased]

### Added
- Characters exported with Osteon2D's File > Export to Game Engine set themselves up: a Skeleton Data asset and a ready prefab are created next to the files (`OsteonAutoSetup`). Later exports refresh the data asset and keep the prefab.

## [0.4.0] - 2026-12-18
### Changed
- Version number only; the runtime is the same as 0.3.1.

## [0.3.1] - 2026-12-18
### Changed
- Version number only; the runtime is the same as 0.3.0.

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
