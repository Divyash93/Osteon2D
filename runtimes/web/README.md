# Osteon2D web runtime

Plays Osteon2D animations in web pages with WebGL, on their own or inside PixiJS 8 and Phaser 3. ES modules, no build step:

- `osteon.js`: loading (Spine 4.x JSON or `.osteon`, libGDX `.atlas`), posing, IK, transform and physics constraints, ragdolls, skins, animation tracks with crossfades, 1D blends, bone masks and additive tracks, state machines, events, clipping, and `MeshBuilder` (triangles for any renderer). Runs in browsers and in Node 18+.
- `osteon-webgl.js`: `Renderer` (draws `MeshBuilder` batches, all four blend modes) and `Player` (loads files, runs the animation loop, fits the skeleton to the canvas, handles resizing and high-DPI screens).
- `osteon-pixi.js`: `OsteonSkeleton`, a PixiJS 8 container (WebGL and WebGPU). See below.
- `osteon-phaser.js`: `this.load.osteon(...)` and `this.add.osteon(...)` for Phaser 3.60+. See below.
- `player.html`: a ready-made player page. Drop exported files on it, or open `player.html?skeleton=x.json&atlas=x.atlas&animation=Run`.

Serve the files over http(s); browsers do not load modules from `file://`. For a page that works from a double click, use the editor's File > Export > HTML: it writes one self-contained `.html` file.

```js
import { Player } from "./osteon-webgl.js";
const player = await Player.load(canvas, { skeleton: "hero.json", atlas: "hero.atlas", animation: "Idle" });
player.setAnimation("Run");
```

Player options: `animation`, `skin`, `loop` (true), `speed` (1), `paused`, `background` (`"transparent"` or a CSS colour), `fit` (`"animation"`, `"pose"` or a `{x, y, width, height}` box in skeleton units), `padding` (24 px), `mix` (0.2 s), `stateMachine` (the text or object of a `.states.json`), `onEvent`, `autoplay` (true).
Player methods: `setAnimation(name, loop, mix)`, `setSkin(name)`, `setStateMachine(json)` (returns the runner: `setFloat`, `setBool`, `setInt`, `setTrigger`, `onEnter`, `onExit`), `seek(seconds)`, `start()`, `stop()`, `update(dt)`, `render()`, `dispose()`; properties `animations`, `skins`, `duration`, `time`, `skeleton`, `state`.

## PixiJS 8

`osteon-pixi.js` makes a skeleton a Pixi `Container`. Each attachment is a Pixi `Mesh` drawn by Pixi's own shader, so it works with Pixi's WebGL and WebGPU renderers, filters, masks, `cacheAsTexture` and render textures. It imports `pixi.js`, so use a bundler or an import map:

```html
<script type="importmap">{ "imports": { "pixi.js": "https://cdn.jsdelivr.net/npm/pixi.js@8/dist/pixi.min.mjs" } }</script>
<script type="module">
  import { Application } from "pixi.js";
  import { OsteonSkeleton } from "./osteon-pixi.js";
  const app = new Application();
  await app.init({ resizeTo: window, background: "#202020" });
  document.body.append(app.canvas);
  const hero = await OsteonSkeleton.load({ skeleton: "hero.json", atlas: "hero.atlas", animation: "Idle" });
  hero.position.set(400, 500);              // skeleton units are pixels, y down like Pixi
  app.stage.addChild(hero);
  hero.setAnimation("Run");                 // crossfades (mix option, default 0.2 s)
  hero.addAnimation("Idle", true);
  hero.onEvent = (name, e) => console.log(name);
</script>
```

Options: `animation`, `skin`, `loop` (true), `speed` (1), `paused`, `mix` (0.2 s), `autoUpdate` (true: advances on `Ticker.shared`; false: call `update(seconds)` yourself), `onEvent`. Methods: `setAnimation(name, loop, mix)`, `addAnimation(name, loop, delay)`, `setSkin(name)`, `update(dt)`, `bonePosition(name)`; properties `animations`, `skins`, `animation`, `skeleton`, `state`. Children you add to the skeleton draw on top of it. Already have the textures? `new OsteonSkeleton(SkeletonData.fromJson(json), Atlas.parse(atlasText), [pageTexture, ...], options)`.

## Phaser 3

`osteon-phaser.js` adds a loader and a game object to Phaser 3.60 or newer (WebGL renderer). The skeleton is drawn by `osteon-webgl.js` inside Phaser's WebGL context through Phaser's `Extern` game object, so cameras (scroll, zoom, rotation), containers, depth, `setAlpha` and `setScale` all apply.

```html
<script src="https://cdn.jsdelivr.net/npm/phaser@3.90.0/dist/phaser.min.js"></script>
<script type="module">
  import { installOsteon } from "./osteon-phaser.js";
  installOsteon(Phaser);                    // once, before new Phaser.Game
  class Level extends Phaser.Scene {
    preload() { this.load.osteon("hero", "hero.json", "hero.atlas"); }   // also loads the atlas pages
    create() {
      const hero = this.add.osteon(400, 500, "hero", { animation: "Idle" });
      hero.setAnimation("Run");
      hero.on("osteonevent", (name) => console.log(name));
    }
  }
  new Phaser.Game({ type: Phaser.WEBGL, width: 800, height: 600, scene: Level });
</script>
```

Options and methods are the same as the PixiJS skeleton (`updatePose(dt)` instead of `update`, `skeletonData` instead of `data`, which Phaser uses for its data manager); several game objects with the same key share the skeleton data and GPU textures. Phaser's Canvas renderer is not supported.

Working scenes: `examples/pixi.html` (three characters, one mirrored, click to switch animation, a dot following a bone; `?gpu=1` for WebGPU) and `examples/phaser.html` (the same, plus a rotating container and camera zoom / rotation on Z and R). Serve the repository folder and open them.

## Tests

The runtime is checked against the editor engine pose by pose (`tests/test_core.mjs`) and picture by picture (`tests/picture_test.html`; add `&engine=pixi`, `&engine=pixi&gpu=1` or `&engine=phaser` to draw the same frame through PixiJS or Phaser); see `../README.md` and `../tests/check_runtimes.ps1`.

Licensed under the Osteon 2D Community License 1.0 (`LICENSE.txt`): you may use it in games and sites you sell; you may not sell the runtime itself.
