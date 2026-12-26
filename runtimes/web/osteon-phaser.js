// Osteon2D for Phaser 3 (3.60 and newer, WebGL renderer). Licensed under the Osteon 2D Community License 1.0 (LICENSE).
//
//   import { installOsteon } from "./osteon-phaser.js";
//   installOsteon(Phaser);                         // once, before new Phaser.Game(...)
//
//   class Level extends Phaser.Scene {
//     preload() { this.load.osteon("hero", "hero.json", "hero.atlas"); }
//     create() {
//       const hero = this.add.osteon(400, 500, "hero", { animation: "walk" });
//       hero.setAnimation("run");                  // a normal game object: setPosition, setScale, setDepth, setAlpha ...
//     }
//   }
//
// The skeleton draws with the Osteon2D WebGL renderer inside Phaser's WebGL context, through Phaser's Extern game object,
// so it follows cameras (scroll, zoom, rotation), containers and depth like any other game object. Skeleton units are
// pixels; y points down like Phaser's.
import { SkeletonData, Skeleton, AnimationState, StateMachine, StateMachineRunner, Ragdoll, RagdollData, Atlas, MeshBuilder } from "./osteon.js";
import { Renderer } from "./osteon-webgl.js";

const SKEL = "osteon-skeleton:", ATLAS = "osteon-atlas:", PAGE = "osteon-page:";

/** Registers this.load.osteon(...) and this.add.osteon(...). Call it before creating the Phaser.Game. */
export function installOsteon(Phaser = globalThis.Phaser) {
  if (!Phaser) throw new Error("Osteon2D: Phaser not found; pass it to installOsteon(Phaser)");
  if (Phaser.__osteon) return;
  Phaser.__osteon = true;

  // this.load.osteon(key, skeletonUrl, atlasUrl): the skeleton JSON, the atlas and then every atlas page image.
  Phaser.Loader.FileTypesManager.register("osteon", function (key, skeletonUrl, atlasUrl) {
    const atlasBase = new URL(atlasUrl, new URL(this.baseURL + this.path, document.baseURI));
    this.text(SKEL + key, skeletonUrl);
    this.text(ATLAS + key, atlasUrl);
    this.once("filecomplete-text-" + ATLAS + key, (k, type, text) => {
      for (const page of Atlas.parse(text).pages) this.image(PAGE + key + ":" + page.file, new URL(page.file, atlasBase).href);
    });
    return this;
  });

  class OsteonGameObject extends Phaser.GameObjects.Extern {
    /** Options: animation, skin, loop (true), speed (1), mix (0.2 s crossfade), onEvent(name, event). */
    constructor(scene, x, y, key, options = {}) {
      super(scene);
      const asset = sharedAsset(scene, key);
      this.asset = asset;
      this.skeletonData = asset.data;
      this.skeleton = new Skeleton(asset.data);
      this.state = new AnimationState(asset.data);
      this.state.defaultMix = options.mix ?? 0.2;
      this.onEvent = options.onEvent || null;
      this.state.onEvent = (track, e) => { if (this.onEvent) this.onEvent(e.name, e); this.emit("osteonevent", e.name, e); };
      this.speed = options.speed ?? 1;
      this.paused = !!options.paused;
      this.loop = options.loop ?? true;
      this.batches = [];
      this.setPosition(x, y);
      if (options.skin) this.skeleton.setSkinByName(options.skin);
      if (options.animation) this.setAnimation(options.animation, this.loop, 0);
      this.stateMachine = null;
      this.ragdoll = null;
      if (options.ragdoll) this.setRagdoll(options.ragdoll, options.colliders);
      if (options.stateMachine) this.setStateMachine(options.stateMachine);
      this.updatePose(0);
    }

    get animations() { return this.skeletonData.animations.map((a) => a.name); }
    get skins() { return this.skeletonData.skins.map((s) => s.name); }
    get animation() { const e = this.state.tracks[0]; return e && e.animation >= 0 ? this.skeletonData.animations[e.animation].name : null; }

    setAnimation(name, loop = this.loop, mix) {
      const i = this.skeletonData.findAnimation(name);
      if (i < 0) throw new Error("Osteon2D: animation not found: " + name);
      const entry = this.state.setAnimation(0, i, loop);
      if (mix !== undefined) entry.mixDuration = mix;
      this.loop = loop;
      return entry;
    }

    addAnimation(name, loop = this.loop, delay = 0) { return this.state.addAnimationByName(0, name, loop, delay); }

    setSkin(name) { this.skeleton.setSkinByName(name); this.updatePose(0); return this; }

    /** Follows a state machine made in Osteon2D (text or object of name.states.json; null stops it). Set its parameters on the
     *  returned runner: runner.setFloat("speed", 1), setBool, setInt, setTrigger; runner.onEnter = (state) => {}. */
    setStateMachine(json) {
      this.stateMachine = json ? new StateMachineRunner(StateMachine.fromJson(json)) : null;
      return this.stateMachine;
    }

    /** Loads a ragdoll made in Osteon2D (text or object of name.ragdoll.json; null removes it) and returns it:
     *  ragdoll.start(hero.skeleton, vx, vy), ragdoll.hit(hero.skeleton, "head", vx, vy), ragdoll.getUp(). Everything is in skeleton
     *  units with y up. colliders is what it lands on, seen from this object (see Ragdoll); the default is a floor at its feet. */
    setRagdoll(json, colliders) {
      this.skeleton.overrides = null;
      this.ragdoll = json ? new Ragdoll(this.skeletonData, RagdollData.fromJson(json)) : null;
      if (this.ragdoll) this.ragdoll.colliders = colliders || [{ type: "ground", x: 0, y: 0, nx: 0, ny: 1 }];
      return this.ragdoll;
    }

    /** Advances the animation by dt seconds (game objects on the update list do this every frame). */
    updatePose(dt) {
      if (this.ragdoll && this.ragdoll.limp); // nobody sees the animation: it waits
      else if (this.stateMachine) this.stateMachine.update(dt, this.state); else this.state.update(dt);
      const sk = this.skeleton;
      sk.update(dt);
      if (this._lastX !== undefined) {
        const dx = (this.x - this._lastX) / (this.scaleX || 1), dy = -(this.y - this._lastY) / (this.scaleY || 1);
        sk.physicsTranslate(dx, dy);
        if (this.ragdoll) this.ragdoll.translate(dx, dy);
      }
      this._lastX = this.x; this._lastY = this.y;
      sk.setToSetupPose();
      this.state.apply(sk);
      if (this.ragdoll) this.ragdoll.update(sk, dt);
      sk.updateWorldTransform();
      this.batches = this.asset.builder.build(sk);
    }

    preUpdate(time, delta) { if (!this.paused) this.updatePose((delta / 1000) * this.speed); }

    /** A bone's position in this game object's space (y down), e.g. for attaching a weapon sprite. */
    bonePosition(name) {
      const i = this.skeletonData.findBone(name);
      if (i < 0) return null;
      const b = this.skeleton.bones[i];
      return { x: b.worldX, y: -b.worldY };
    }

    // Called by Phaser's Extern renderer between flushing its own batch and rebinding its pipeline.
    // calcMatrix maps this object's space to screen pixels (camera and parent containers included).
    render(renderer, camera, calcMatrix) {
      const r = this.asset.renderer(renderer);
      const W = renderer.projectionWidth || renderer.width, H = renderer.projectionHeight || renderer.height;
      const m = calcMatrix;
      // skeleton (x, y up) -> object (x, -y) -> screen pixels -> clip space
      const view = [(2 * m.a) / W, (-2 * m.b) / H, (-2 * m.c) / W, (2 * m.d) / H, (2 * m.e) / W - 1, 1 - (2 * m.f) / H];
      r.draw(this.batches, view, this.alpha * camera.alpha);
    }

    preDestroy() { this.batches = []; }
  }

  Phaser.GameObjects.GameObjectFactory.register("osteon", function (x, y, key, options) {
    const o = new OsteonGameObject(this.scene, x, y, key, options);
    this.displayList.add(o);
    this.updateList.add(o);
    return o;
  });
  Phaser.GameObjects.OsteonGameObject = OsteonGameObject;
}

// Skeleton data, atlas and GPU textures are shared by every game object using the same key.
function sharedAsset(scene, key) {
  const game = scene.sys.game;
  const cache = (game.__osteonAssets ||= new Map());
  if (cache.has(key)) return cache.get(key);
  const json = scene.cache.text.get(SKEL + key), atlasText = scene.cache.text.get(ATLAS + key);
  if (json == null || atlasText == null) throw new Error("Osteon2D: '" + key + "' is not loaded; call this.load.osteon(key, skeleton, atlas) in preload()");
  const atlas = Atlas.parse(atlasText);
  for (const page of atlas.pages) {
    const t = scene.textures.get(PAGE + key + ":" + page.file);
    page.image = t && t.key !== "__MISSING" ? t.getSourceImage() : null;
    if (!page.image) throw new Error("Osteon2D: atlas page not loaded: " + page.file);
  }
  const builder = new MeshBuilder(atlas);
  let gpu = null;
  const asset = {
    data: SkeletonData.fromJson(json),
    atlas,
    builder,
    renderer(phaserRenderer) { // created on first draw, in Phaser's WebGL context
      if (!gpu || gpu.gl !== phaserRenderer.gl) {
        gpu = new Renderer(phaserRenderer.gl);
        gpu.setPages(atlas);
      }
      return gpu;
    },
  };
  cache.set(key, asset);
  return asset;
}
