# Osteon2D web runtime

Plays Osteon2D animations in web pages with WebGL. Two ES modules, no dependencies, no build step:

- `osteon.js`: loading (Spine 4.x JSON or `.osteon`, libGDX `.atlas`), posing, IK and transform constraints, skins, animation tracks with crossfades, events, clipping, and `MeshBuilder` (triangles for any renderer). Runs in browsers and in Node 18+.
- `osteon-webgl.js`: `Renderer` (draws `MeshBuilder` batches, all four blend modes) and `Player` (loads files, runs the animation loop, fits the skeleton to the canvas, handles resizing and high-DPI screens).
- `player.html`: a ready-made player page. Drop exported files on it, or open `player.html?skeleton=x.json&atlas=x.atlas&animation=Run`.

Serve the files over http(s); browsers do not load modules from `file://`. For a page that works from a double click, use the editor's File > Export > HTML: it writes one self-contained `.html` file.

```js
import { Player } from "./osteon-webgl.js";
const player = await Player.load(canvas, { skeleton: "hero.json", atlas: "hero.atlas", animation: "Idle" });
player.setAnimation("Run");
```

Player options: `animation`, `skin`, `loop` (true), `speed` (1), `paused`, `background` (`"transparent"` or a CSS colour), `fit` (`"animation"`, `"pose"` or a `{x, y, width, height}` box in skeleton units), `padding` (24 px), `mix` (0.2 s), `onEvent`, `autoplay` (true).
Player methods: `setAnimation(name, loop, mix)`, `setSkin(name)`, `seek(seconds)`, `start()`, `stop()`, `update(dt)`, `render()`, `dispose()`; properties `animations`, `skins`, `duration`, `time`, `skeleton`, `state`.

The runtime is checked against the editor engine pose by pose (`tests/test_core.mjs`) and picture by picture (`tests/picture_test.html`); see `../README.md` and `../tests/check_runtimes.ps1`.

Licensed under the Osteon 2D Community License 1.0 (`LICENSE.txt`): you may use it in games and sites you sell; you may not sell the runtime itself.
