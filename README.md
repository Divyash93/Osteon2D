<div align="center">

<img src="assets/osteon_icon.png" width="96" alt="Osteon2D logo">

# Osteon2D

**A free, source-available 2D skeletal animation editor for Windows.**

Rig characters with bones, deform them with meshes and weights, and animate them on a dopesheet and graph editor.

[![Build and test](https://img.shields.io/github/actions/workflow/status/Divyash93/Osteon2D/build.yml?branch=main&style=flat-square&label=build)](https://github.com/Divyash93/Osteon2D/actions/workflows/build.yml)
[![Latest release](https://img.shields.io/github/v/release/Divyash93/Osteon2D?style=flat-square&label=download&color=2f81f7)](https://github.com/Divyash93/Osteon2D/releases/latest)
[![License: Osteon 2D Community License 1.0](https://img.shields.io/badge/license-OCL%201.0-green?style=flat-square)](LICENSE)
![Platform: Windows 10/11](https://img.shields.io/badge/platform-Windows%2010%2F11-0078d4?style=flat-square)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599c?style=flat-square)
![Status: early alpha](https://img.shields.io/badge/status-early%20alpha-orange?style=flat-square)
![Runtimes: Unity, Godot, Web and C](https://img.shields.io/badge/runtimes-Unity%20%7C%20Godot%20%7C%20Web%20%7C%20C-8957e5?style=flat-square)

[Website](https://divyash93.github.io/Osteon2D/) · [User guide](docs/USER_GUIDE.md) · [Download](#download) · [Showcase](#showcase) · [Features](#features) · [Runtimes](#runtimes) · [Languages](#languages) · [Build](#build-from-source) · [License](#license)

**Read this in:** English · [हिन्दी](docs/translations/README.hi.md) · [Español](docs/translations/README.es.md) · [简体中文](docs/translations/README.zh-CN.md) · [日本語](docs/translations/README.ja.md) · [Português (BR)](docs/translations/README.pt-BR.md)

</div>

---

<p align="center"><img src="docs/images/editor-animate.png" alt="The Osteon2D editor animating the sample character's walk on the dopesheet" width="900"></p>

## What is Osteon2D?

Osteon2D is a native desktop editor for building skeletal 2D animation: you draw a bone hierarchy over your artwork, attach images or meshes to the bones, and key poses over time. The result plays back smoothly at any size and with far less art than frame-by-frame animation.

It is one small native executable (C++20, Win32, Direct3D 11, Dear ImGui). There is no browser, no runtime to install and no account to create, and it starts instantly.

> **Inspired by Spine, not a copy of it.** Osteon2D is inspired by [Spine](https://esotericsoftware.com) from Esoteric Software, a tool we admire. It does **not** intend to replicate the whole of Spine, and it is not trying to. It is its own project with its own code and its own direction. Where it makes sense, it reads and writes the publicly documented Spine JSON format so that work can move between tools. See [Legal](#legal).

## How Osteon2D was made

Osteon2D was created by **Divyash Vishwakarma**. I couldn't afford the professional 2D skeletal animation tools, so I decided to build one.

I designed it, decided what it should do and how it should work, directed the development, and tested every feature in the running app. A large part of the code was written with **AI coding help** (Claude, by Anthropic), working from my design and feedback. Being open about that matters to me, so you know exactly what you are using.

What keeps the quality up:

- **Automated tests:** the animation engine and the editor's document model are covered by more than 200 tests that run on every build.
- **Runtimes checked against the editor:** the Godot and Unity runtimes are compared pose by pose with the editor's own engine (thousands of checks, no mismatches).

Bug reports and suggestions are very welcome. Every one helps make Osteon2D better.

## Showcase

**The sample character** (22 bones, weighted meshes, leg IK and springy hair) with four animations. It comes with Osteon: open it from the Home window, or find it in [`samples/showcase`](samples/showcase) with its exported JSON and atlas, ready for the runtimes.

<p align="center">
  <img src="docs/images/showcase2-idle.gif" alt="Sample character: idle" width="23%">
  <img src="docs/images/showcase2-walk.gif" alt="Sample character: walk" width="23%">
  <img src="docs/images/showcase2-run.gif" alt="Sample character: run" width="23%">
  <img src="docs/images/showcase2-jump.gif" alt="Sample character: jump" width="23%">
</p>

<p align="center"><img src="docs/images/editor-setup.png" alt="The sample character in Setup mode, with its bone tree and a selected mesh" width="900"></p>
<p align="center"><sub>The sample character in Setup mode: the bone tree on the right, and the bending mesh of the front thigh selected.</sub></p>

**CyberCoat:** everything below was rigged and animated in Osteon2D: one character (CyberCoat, 66 bones, 42 slots, 37 animations) with a cape that follows through, a hoverboard, an axe with a glowing trail and impact effects. The GIFs are rendered from the project.

<p align="center">
  <img src="docs/images/showcase-spin-slash.gif" alt="Axe dash, jump and spin slash" width="31%">
  <img src="docs/images/showcase-armed-idle.gif" alt="Armed idle" width="31%">
  <img src="docs/images/showcase-death.gif" alt="Hit and thrown back" width="31%">
</p>

## Download

Get the latest installer from the **[Releases page](https://github.com/Divyash93/Osteon2D/releases/latest)**.

| File | What it is |
|---|---|
| `OsteonSetup.exe` | Installer. Installs for the current user (no admin rights), adds Start Menu and Desktop shortcuts, a `.ost` file association and an uninstall entry. |
| `Osteon-0.3.2-win64.zip` | Portable build. Unzip and run `Osteon.exe`. |
| `com.osteon2d.runtime-0.3.2.tgz` | Unity runtime (Package Manager > + > Add package from tarball). |
| `Osteon2D-Godot-0.3.2.zip` | Godot 4 runtime: unzip into your project. |
| `Osteon2D-Web-0.3.2.zip` | Web runtime for WebGL, PixiJS 8 and Phaser 3, with examples. |
| `Osteon2D-C-0.3.2.zip` | C / C++ runtime with SDL 3 and raylib renderers, with examples. |
| `SHA256SUMS.txt` | Checksums of all the files above. |

**Requirements:** Windows 10 or 11 (x64) and a Direct3D 11 GPU. Without a suitable GPU it falls back to the WARP software renderer.

Osteon2D is early software (**version 0.3.2**). It is already usable for real rigs, but expect rough edges and please report anything you find.

## Features

### Rigging
- Bones with all five inherit modes, slots, skins, draw order, bone icons, multi-selection and set-parent.
- Pose and Create tools; Rotate, Translate, Scale and Shear tools with on-canvas gizmos whose size you can change in Settings.
- Empty (zero-length) bones for pivots and controllers, shown as a crosshair.
- **Rig templates** (Edit > Rig Template...): ready-made Biped, Quadruped and Bird skeletons, fitted to your art.
- **Mirror bones** (Edit > Mirror Bones...): build one side and copy it to the other, mirrored and renamed.

### Art
- Region attachments, meshes, linked meshes, bounding boxes, clipping, points and Bezier paths.
- Mesh tools: Modify, Create, Delete, New and Trace (Detail, Concavity, Refinement), plus Generate, Grid, Subdivide and Apply. **Soft move** pulls nearby vertices along.
- Sequences for frame-by-frame images.
- **Import:** Photoshop **PSD**, **Aseprite** and **Krita** files (each layer becomes a slot), a single image, several images at once, or a whole images folder.
- **Live reload:** keep painting after the import; when you save the PSD, Aseprite or Krita file again, the images update by themselves.
- **Auto rig (Edit > Auto Rig...):** makes a skeleton for imported parts in one click. It works out the hierarchy from where the parts are and how they touch (layer names such as head, body, hair or eye help but are not needed), puts the joints where parts meet, adds hips and torso bones and IK on the legs (optionally the arms), and shows the bones in the viewport before you accept. The images stay exactly where they were, and one Ctrl+Z removes the whole rig. It opens by itself after Import PSD. It also handles side-view characters with capes or coats drawn over the body.
- **Motion library (Edit > Motion Library..., or the Animations panel):** ready-made Idle, Walk, Run, Jump, Wave, Nod and Hit animations made for your rig. It finds the hips, torso, head, arms, legs and flowing parts (capes, hair, tails) from bone names, slot names or the rig's shape, so hand-made rigs with names like bone2 work too. It works out which way the character faces and keys IK targets where the legs land. Speed, strength, facing and follow-through are adjustable. Each motion becomes a normal animation you can edit, and one Ctrl+Z removes them all.

### Weights
- Bind, Auto, Smooth, Prune, Swap and locks; Direct and Brush painting with pies and overlays, and a warning ring on vertices that exceed the influence limit.
- A **heat map** that shows at a glance where a bone holds the mesh and where its weight fades or leaks.

### Constraints
- IK (one and two bone, softness, stretch, compress), transform, path and physics constraints, with keyable properties, Simulate and Reset.

### Animation
- Setup and Animate modes with Auto Key, a default curve for new keys, and Page Up / Page Down to swap images.
- Dopesheet with overview, filters, lock, sync, box scaling, copy and paste; graph editor with Bezier handles; a preview with mixing.
- **Onion skin** (before and after poses, every few frames or at keys), **Simplify keys**, **Ease presets**, **Mirror** a pose or a whole animation, and a **Loop helper** that closes and smooths loops.
- **Audio track** with a waveform for lip sync, **animation layers** to play other animations under the one you edit (on the whole body or only some bones), a **pose library** for poses you use again, and **reference layers** (a picture, image sequence or video behind or in front of the character).

### Game tools
- **State machine** (Window > State Machine): states in their animation's colour on a dot-grid graph, arrows you draw by dragging, conditions shown on the arrows, and a live preview of the character in the same window. **Blend states** mix idle, walk and run along a speed value. Play it and change the parameters to see the game logic work, then run the same machine in your game: every runtime reads it.

<p align="center"><img src="docs/images/state-machine.png" alt="The State Machine window: a move state that blends idle, walk and run, a jump state, and the live preview" width="900"></p>

- **Transition blending preview:** scrub or loop any crossfade, with faint ghosts of the two poses.
- **Hitboxes and hurtboxes:** boxes on bones, active only on the frames you choose, exported with the skeleton and readable by every runtime.
- **Root motion:** see how far a walk or run travels, make it play in place, and let the game move the character instead.

### Interface and safety
- Dockable panels, a dark theme and a light theme, typed-value sliders, rulers, a zooming checkerboard.
- Undo and redo for every edit.
- Auto-save with crash recovery, and a crash report you can attach to bug reports.
- **Project history**: every save keeps a copy you can restore. A **Problems** panel lists what would break an export.
- A **Home** window with recent projects, and an update notice when a new version is out.

### Output
- `.ost` projects, Spine JSON (4.2 and 4.3 layouts) and experimental binary `.skel`.
- A one-file **HTML** player page; GIF, PNG, APNG, WEBP and JPEG images or animations; sprite sheets; AVI and MOV video; Lottie.
- A MaxRects texture atlas packer and unpacker.
- **Sprite sheets** packed in a grid or tight, with trimming, duplicate removal and extrusion; **MP4** video with a colour, image or reference background.
- **Share Link** (File > Share Link...): a link that plays the animation in any browser.
- **Export to Game Engine** (File > Export to Game Engine...): one click puts the character into a Unity or Godot project, with the runtime installed when it is missing.

## Runtimes

A runtime is the small library a game uses to load and play your animations. **Osteon2D includes runtimes for Godot 4, Unity, web pages and C / C++**. Download them from the [Releases page](https://github.com/Divyash93/Osteon2D/releases/latest); the source is in [`runtimes/`](runtimes).

**New to them? Read the [runtime user guide](docs/runtimes/USER_GUIDE.md)** ([also on the website](https://divyash93.github.io/Osteon2D/runtime-guide.html)): exporting from Osteon2D, installing, showing a character, scripting playback, mixing, skins, events, bone followers and troubleshooting. [`runtimes/README.md`](runtimes/README.md) lists exactly what each runtime supports and how it was verified.

| Engine / platform | Install | Status |
|---|---|---|
| Godot 4.3+ | Unzip `Osteon2D-Godot-<version>.zip` into your project | GDScript core checked against the C++ engine with headless Godot; the `Osteon2DSprite` node is checked picture by picture |
| Unity 2021.3+ | Package Manager > + > Add package from git URL: `https://github.com/Divyash93/Osteon2D.git?path=runtimes/unity/com.osteon2d.runtime#v0.3.2` (or from the tarball) | C# core checked against the C++ engine; renderer, importers and shaders written but **not yet run inside a real Unity editor** |
| Web: WebGL, PixiJS 8, Phaser 3 | `Osteon2D-Web-<version>.zip` | JavaScript core checked in Node; pictures checked against the editor in Edge |
| C / C++: SDL 3, raylib, any engine | `Osteon2D-C-<version>.zip` | C99 single header checked against the C++ engine; SDL 3 and raylib pictures checked against the editor |
| libGDX, Cocos | Planned | |

They read the Spine JSON that Osteon2D exports. File > Export > Binary also writes a compact `.skel`; that writer is **experimental** and has only been checked by round trip through Osteon2D's own reader, not against Esoteric's loaders. The animation engine in [`src/engine/`](src/engine) has no UI code, which makes it the natural starting point for a C++ runtime and for ports to other languages.

If you want to help build a runtime, open an issue and tell us which engine you care about.

## Languages

- **Documentation:** this README is available in English, Hindi, Spanish, Simplified Chinese, Japanese and Brazilian Portuguese (links above). Translation improvements are very welcome.
- **Editor interface:** Settings > General > Language switches the UI between English, Spanish, French, German, Brazilian Portuguese, Hindi, Simplified Chinese and Japanese. Menus, panels, labels, tooltips in Settings and the Settings dialog are translated; status messages and long help texts stay in English. Hindi is drawn without text shaping (an ImGui limitation), and Hindi, Chinese and Japanese use Windows system fonts. Translations live in [`src/editor/tr_*.inc`](src/editor); corrections are very welcome by issue or pull request.

## Quick start

1. Open **File > Import PSD...** to bring in layered artwork, or **File > Import Multiple Images...** for loose PNGs (or **File > Import Data...** for an existing Spine JSON).
2. After a PSD import the **Auto Rig** dialog offers a ready-made skeleton: check the orange preview and click **Rig**. Or press **N** (Create) and drag in the viewport to create bones yourself. A bone created while another is selected becomes its child.
3. No time to animate yet? **Edit > Motion Library...** adds a walk, run, jump and more, made for your rig.
4. Select an image, press **P** and click a bone to parent it. Rotate (**C**), translate (**V**), scale (**X**) and shear (**Z**) with the toolbar or by dragging.
5. Press **Ctrl+Tab** for Animate mode. With **Auto Key** on, every change is keyed at the current frame. Scrub the dopesheet ruler and press **D** to play.
6. Ease keys in the **Graph** view (Linear, Stepped, Bezier presets, draggable handles).
7. **Ctrl+S** saves an `.ost` project. **Ctrl+E** exports JSON, PNG sequences or GIFs. **Ctrl+P** packs a texture atlas.

All hotkeys are listed under **Help > Hotkeys (F1)**.

**The full how-to is in the [user guide](docs/USER_GUIDE.md)** ([also on the website](https://divyash93.github.io/Osteon2D/user-guide.html)): the window, importing art, Auto Rig, bones, meshes and weights, constraints, animating, the Motion Library, skins and events, saving and history, every export type, settings, and getting your character into Unity, Godot, a web page or a C / C++ game.

## Build from source

Prerequisite: Visual Studio 2022 with the "Desktop development with C++" workload (CMake and Ninja come with it).

```bat
build.bat            :: Release build -> build\Osteon.exe
build.bat test       :: build, then run the engine and editor test suites
```

Or open the folder in Visual Studio ("Open Folder"), which uses `CMakeLists.txt` directly. To package the installer and portable zip (this runs the tests first):

```powershell
powershell -ExecutionPolicy Bypass -File package.ps1
```

### Repository layout

| Path | Contents |
|---|---|
| `src/engine/` | Animation engine (no UI): data model, skeleton, constraints, animation, JSON, geometry |
| `src/editor/` | Win32 / Direct3D 11 / ImGui editor |
| `tests/` | Engine tests and editor document tests |
| `third_party/` | Dear ImGui and nlohmann/json (both MIT), see [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) |
| `installer/` | Per-user installer and uninstaller |
| `docs/translations/` | Translated READMEs |
| `ARCHITECTURE.md` | How the engine and editor fit together |

## Contributing

Issues and pull requests are welcome. Please run `build.bat test` before sending a change and keep new behaviour covered by a test where it can be (`tests/` for the engine, `tests/editor/` for document logic). [`ARCHITECTURE.md`](ARCHITECTURE.md) explains how the engine and editor fit together.

## License

Osteon2D is released under the **[Osteon 2D Community License (OCL) 1.0](LICENSE)**. In short (the [LICENSE](LICENSE) file is what counts):

- **Free to use, study and modify**, and to share original or modified copies **free of charge**.
- **Make and sell anything with it.** Animations, assets and games you create with Osteon2D, including commercial games built with Unity, Godot or other engines, are yours to sell.
- **Do not sell Osteon2D itself.** Selling copies or modified versions, charging for access, or offering it as a paid product or service needs written permission from Divyash Vishwakarma.
- **Keep the credits.** Copyright notices and author credits must stay, forks must say they are unofficial, and the "Osteon 2D" name and logo are not licensed for implying official status.

Third-party code keeps its own licences; see [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md). Versions published before 14 November 2026 were released under the MIT License.

## Legal

- Osteon2D is an **independent** project. It is **not affiliated with, endorsed by or sponsored by Esoteric Software**. "Spine" is a trademark of Esoteric Software LLC and is used here only to say what inspired this project and which file format it can read and write.
- Osteon2D was written from scratch. The Spine editor was examined only as a running program and through its public documentation and file format; its code was never decompiled.
- Osteon2D reads and writes the publicly documented Spine JSON format. If you ship **Spine runtimes** inside a product, the [Spine Runtimes License](https://esotericsoftware.com/spine-runtimes-license) applies to those runtimes, and you are responsible for complying with it.
- Photoshop is a trademark of Adobe Inc. Osteon2D reads the documented PSD file format and is not affiliated with Adobe.

---

<div align="center">

Made by [Divyash](https://github.com/Divyash93). If Osteon2D is useful to you, a star on the repository helps others find it.

</div>
