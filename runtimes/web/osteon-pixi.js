// Osteon2D for PixiJS 8: a skeleton as a Pixi Container. Licensed under the Osteon 2D Community License 1.0 (LICENSE).
//
//   import { Application } from "pixi.js";
//   import { OsteonSkeleton } from "./osteon-pixi.js";
//   const hero = await OsteonSkeleton.load({ skeleton: "hero.json", atlas: "hero.atlas", animation: "walk" });
//   hero.position.set(400, 500);
//   app.stage.addChild(hero);
//   hero.setAnimation("run");
//
// Each attachment is drawn as a Pixi Mesh with Pixi's own shader, tint and blend modes, so it works with Pixi's WebGL
// and WebGPU renderers, filters, masks and render textures. Skeleton units are pixels; y points down like Pixi's.
import { Container, Mesh, MeshGeometry, Texture, Ticker, Assets } from "pixi.js";
import { SkeletonData, Skeleton, AnimationState, StateMachine, StateMachineRunner, Ragdoll, RagdollData, Atlas, MeshBuilder, BlendMode } from "./osteon.js";

const BLEND = { [BlendMode.NORMAL]: "normal", [BlendMode.ADDITIVE]: "add", [BlendMode.MULTIPLY]: "multiply", [BlendMode.SCREEN]: "screen" };

async function fetchText(url) {
  const r = await fetch(url);
  if (!r.ok) throw new Error("Osteon2D: cannot load " + url);
  return r.text();
}

export class OsteonSkeleton extends Container {
  /**
   * Loads a skeleton (Spine 4.x JSON exported by Osteon2D) and its atlas; the atlas page images load through Pixi's Assets.
   * Options: animation, skin, loop (true), speed (1), mix (0.2 s crossfade), autoUpdate (true: follows Ticker.shared), onEvent.
   */
  static async load(options) {
    const [json, atlasText] = await Promise.all([fetchText(options.skeleton), fetchText(options.atlas)]);
    const atlas = Atlas.parse(atlasText);
    const base = new URL(options.atlas, document.baseURI);
    const textures = await Promise.all(atlas.pages.map((p) => Assets.load(new URL(p.file, base).href)));
    return new OsteonSkeleton(SkeletonData.fromJson(json), atlas, textures, options);
  }

  /** data: SkeletonData; atlas: Atlas; pageTextures: a Pixi Texture per atlas page, in order. */
  constructor(data, atlas, pageTextures, options = {}) {
    super();
    this.data = data;
    this.atlas = atlas;
    this.pageTextures = pageTextures;
    atlas.pages.forEach((page, i) => {
      const t = pageTextures[i];
      if (t && t.source && /nearest/i.test(page.filter || "")) t.source.scaleMode = "nearest";
    });
    this.skeleton = new Skeleton(data);
    this.state = new AnimationState(data);
    this.state.defaultMix = options.mix ?? 0.2;
    this.onEvent = options.onEvent || null;
    this.state.onEvent = (track, e) => { if (this.onEvent) this.onEvent(e.name, e); };
    this.builder = new MeshBuilder(atlas);
    this.builder.splitAttachments = true;
    this.speed = options.speed ?? 1;
    this.paused = !!options.paused;
    this.loop = options.loop ?? true;
    this._meshes = [];
    this._layer = new Container(); // the meshes; children you add to the skeleton draw on top of it
    this.addChild(this._layer);
    if (options.skin) this.skeleton.setSkinByName(options.skin);
    const anim = options.animation ?? null;
    if (anim) this.setAnimation(anim, this.loop, 0);
    this.stateMachine = null;
    this.ragdoll = null;
    if (options.ragdoll) this.setRagdoll(options.ragdoll, options.colliders);
    if (options.stateMachine) this.setStateMachine(options.stateMachine);
    this.update(0);
    this._autoUpdate = false;
    this.autoUpdate = options.autoUpdate ?? true;
  }

  /** true: the skeleton advances on Ticker.shared. false: call update(seconds) yourself. */
  get autoUpdate() { return this._autoUpdate; }
  set autoUpdate(on) {
    if (on === this._autoUpdate) return;
    this._autoUpdate = on;
    if (on) Ticker.shared.add(this._tick, this);
    else Ticker.shared.remove(this._tick, this);
  }

  _tick(ticker) { if (!this.paused) this.update((ticker.deltaMS / 1000) * this.speed); }

  get animations() { return this.data.animations.map((a) => a.name); }
  get skins() { return this.data.skins.map((s) => s.name); }
  /** The animation playing on track 0. */
  get animation() { const e = this.state.tracks[0]; return e && e.animation >= 0 ? this.data.animations[e.animation].name : null; }

  /** Plays an animation on track 0; mix is the crossfade in seconds (defaults to the mix option). */
  setAnimation(name, loop = this.loop, mix) {
    const i = this.data.findAnimation(name);
    if (i < 0) throw new Error("Osteon2D: animation not found: " + name);
    const entry = this.state.setAnimation(0, i, loop);
    if (mix !== undefined) entry.mixDuration = mix;
    this.loop = loop;
    return entry;
  }

  /** Queues an animation after the current one on track 0. */
  addAnimation(name, loop = this.loop, delay = 0) {
    if (this.data.findAnimation(name) < 0) throw new Error("Osteon2D: animation not found: " + name);
    return this.state.addAnimationByName(0, name, loop, delay);
  }

  setSkin(name) { this.skeleton.setSkinByName(name); this.update(0); }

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
    this.ragdoll = json ? new Ragdoll(this.data, RagdollData.fromJson(json)) : null;
    if (this.ragdoll) this.ragdoll.colliders = colliders || [{ type: "ground", x: 0, y: 0, nx: 0, ny: 1 }];
    return this.ragdoll;
  }

  /** Advances the animation by dt seconds and rebuilds the meshes. */
  update(dt) {
    if (this.ragdoll && this.ragdoll.limp); // nobody sees the animation: it waits
    else if (this.stateMachine) this.stateMachine.update(dt, this.state); else this.state.update(dt);
    const sk = this.skeleton;
    sk.update(dt);
    if (this._lastX !== undefined) {
      const dx = (this.x - this._lastX) / (this.scale.x || 1), dy = -(this.y - this._lastY) / (this.scale.y || 1);
      sk.physicsTranslate(dx, dy);
      if (this.ragdoll) this.ragdoll.translate(dx, dy);
    }
    this._lastX = this.x; this._lastY = this.y;
    sk.setToSetupPose();
    this.state.apply(sk);
    if (this.ragdoll) this.ragdoll.update(sk, dt);
    sk.updateWorldTransform();
    this._rebuild();
  }

  /** World position of a bone in this container's space (y down), e.g. to attach a sprite to a hand. */
  bonePosition(name) {
    const i = this.data.findBone(name);
    if (i < 0) return null;
    const b = this.skeleton.bones[i];
    return { x: b.worldX, y: -b.worldY };
  }

  _rebuild() {
    const batches = this.builder.build(this.skeleton);
    let used = 0;
    for (const b of batches) {
      const n = b.vertexCount;
      if (n === 0 || b.indices.length === 0) continue;
      const positions = new Float32Array(n * 2), uvs = new Float32Array(b.uvs);
      for (let i = 0; i < n; i++) { positions[i * 2] = b.positions[i * 2]; positions[i * 2 + 1] = -b.positions[i * 2 + 1]; } // y up to y down
      const indices = new Uint32Array(b.indices);
      let mesh = this._meshes[used];
      if (!mesh) {
        mesh = new Mesh({ geometry: new MeshGeometry({ positions, uvs, indices }), texture: this.pageTextures[b.page] || Texture.EMPTY });
        this._meshes.push(mesh);
        this._layer.addChild(mesh);
      } else {
        mesh.geometry.positions = positions;
        mesh.geometry.uvs = uvs;
        mesh.geometry.indices = indices;
        mesh.texture = this.pageTextures[b.page] || Texture.EMPTY;
        mesh.visible = true;
      }
      const c = b.color || [1, 1, 1, 1];
      mesh.tint = (Math.round(Math.min(1, c[0]) * 255) << 16) | (Math.round(Math.min(1, c[1]) * 255) << 8) | Math.round(Math.min(1, c[2]) * 255);
      mesh.alpha = c[3];
      mesh.blendMode = BLEND[b.blend] || "normal";
      if (this._layer.children[used] !== mesh) this._layer.setChildIndex(mesh, used); // draw order
      used++;
    }
    for (let i = used; i < this._meshes.length; i++) this._meshes[i].visible = false;
  }

  destroy(options) {
    this.autoUpdate = false;
    super.destroy(options);
  }
}
