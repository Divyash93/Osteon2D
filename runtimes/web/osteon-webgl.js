// Osteon2D web runtime: WebGL renderer and a ready-made player for <canvas>.
// Licensed under the Osteon 2D Community License 1.0 (LICENSE). No dependencies.
//
//   import { Player } from "./osteon-webgl.js";
//   const player = await Player.load(canvas, { skeleton: "hero.json", atlas: "hero.atlas", animation: "walk" });
//   player.setAnimation("run"); player.speed = 1.5; player.paused = true;
import { SkeletonData, Skeleton, AnimationState, StateMachine, StateMachineRunner, Ragdoll, RagdollData, Atlas, MeshBuilder, BlendMode, applyAnimation, MixBlend } from "./osteon.js";

const VERTEX_SHADER = `
attribute vec2 aPos;
attribute vec2 aUv;
attribute vec4 aColor;
uniform vec4 uView;   // skeleton units (y up) to clip space: x' = uView.x x + uView.z y + uOffset.x, y' = uView.y x + uView.w y + uOffset.y
uniform vec2 uOffset;
uniform float uAlpha;
varying vec2 vUv;
varying vec4 vColor;
void main() {
  vUv = aUv;
  float a = aColor.a * uAlpha;
  vColor = vec4(aColor.rgb * a, a);
  gl_Position = vec4(uView.x * aPos.x + uView.z * aPos.y + uOffset.x, uView.y * aPos.x + uView.w * aPos.y + uOffset.y, 0.0, 1.0);
}`;
const FRAGMENT_SHADER = `
precision mediump float;
uniform sampler2D uTex;
varying vec2 vUv;
varying vec4 vColor;
void main() { gl_FragColor = texture2D(uTex, vUv) * vColor; }`;

/** Draws MeshBuilder batches with WebGL. Textures and colours are premultiplied, like the editor. */
export class Renderer {
  constructor(gl) {
    this.gl = gl;
    const compile = (type, src) => {
      const s = gl.createShader(type);
      gl.shaderSource(s, src);
      gl.compileShader(s);
      if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error("Osteon2D shader: " + gl.getShaderInfoLog(s));
      return s;
    };
    const p = (this.program = gl.createProgram());
    gl.attachShader(p, compile(gl.VERTEX_SHADER, VERTEX_SHADER));
    gl.attachShader(p, compile(gl.FRAGMENT_SHADER, FRAGMENT_SHADER));
    gl.linkProgram(p);
    if (!gl.getProgramParameter(p, gl.LINK_STATUS)) throw new Error("Osteon2D shader: " + gl.getProgramInfoLog(p));
    this.aPos = gl.getAttribLocation(p, "aPos");
    this.aUv = gl.getAttribLocation(p, "aUv");
    this.aColor = gl.getAttribLocation(p, "aColor");
    this.uView = gl.getUniformLocation(p, "uView");
    this.uOffset = gl.getUniformLocation(p, "uOffset");
    this.uAlpha = gl.getUniformLocation(p, "uAlpha");
    this.uTex = gl.getUniformLocation(p, "uTex");
    this.vbo = gl.createBuffer();
    this.ibo = gl.createBuffer();
    this.textures = [];
    this.indexUint32 = !!gl.getExtension("OES_element_index_uint") || typeof WebGL2RenderingContext !== "undefined" && gl instanceof WebGL2RenderingContext;
  }

  /** Uploads the atlas page images (page.image: an HTMLImageElement, ImageBitmap or canvas). */
  setPages(atlas) {
    const gl = this.gl;
    for (const t of this.textures) gl.deleteTexture(t);
    this.textures = atlas.pages.map((page) => {
      const t = gl.createTexture();
      gl.bindTexture(gl.TEXTURE_2D, t);
      gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, true);
      gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, false);
      if (page.image) gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, page.image);
      const nearest = /nearest/i.test(page.filter || "");
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, nearest ? gl.NEAREST : gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, nearest ? gl.NEAREST : gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
      if (page.image && !page.w) { page.w = page.image.width; page.h = page.image.height; }
      return t;
    });
  }

  _blend(mode) {
    const gl = this.gl;
    switch (mode) {
      case BlendMode.ADDITIVE: gl.blendFunc(gl.ONE, gl.ONE); break;
      case BlendMode.MULTIPLY: gl.blendFunc(gl.DST_COLOR, gl.ONE_MINUS_SRC_ALPHA); break;
      case BlendMode.SCREEN: gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_COLOR); break;
      default: gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
    }
  }

  /**
   * Draws batches. view maps skeleton units (y up) to clip space: [scaleX, scaleY, offsetX, offsetY], or a full 2D matrix
   * [a, b, c, d, tx, ty] (x' = a x + c y + tx, y' = b x + d y + ty) for rotated or skewed views. alpha fades everything.
   */
  draw(batches, view, alpha = 1) {
    const gl = this.gl;
    gl.useProgram(this.program);
    gl.enable(gl.BLEND);
    gl.disable(gl.DEPTH_TEST);
    gl.disable(gl.CULL_FACE);
    if (view.length >= 6) { gl.uniform4f(this.uView, view[0], view[1], view[2], view[3]); gl.uniform2f(this.uOffset, view[4], view[5]); }
    else { gl.uniform4f(this.uView, view[0], 0, 0, view[1]); gl.uniform2f(this.uOffset, view[2], view[3]); }
    gl.uniform1f(this.uAlpha, alpha);
    gl.uniform1i(this.uTex, 0);
    gl.activeTexture(gl.TEXTURE0);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.vbo);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.ibo);
    const stride = 8 * 4;
    gl.enableVertexAttribArray(this.aPos);
    gl.enableVertexAttribArray(this.aUv);
    gl.enableVertexAttribArray(this.aColor);
    for (const b of batches) {
      const n = b.vertexCount;
      if (n === 0 || b.indices.length === 0) continue;
      const v = new Float32Array(n * 8);
      for (let i = 0; i < n; i++) {
        const o = i * 8;
        v[o] = b.positions[i * 2]; v[o + 1] = b.positions[i * 2 + 1];
        v[o + 2] = b.uvs[i * 2]; v[o + 3] = b.uvs[i * 2 + 1];
        v[o + 4] = b.colors[i * 4]; v[o + 5] = b.colors[i * 4 + 1]; v[o + 6] = b.colors[i * 4 + 2]; v[o + 7] = b.colors[i * 4 + 3];
      }
      gl.bufferData(gl.ARRAY_BUFFER, v, gl.STREAM_DRAW);
      gl.vertexAttribPointer(this.aPos, 2, gl.FLOAT, false, stride, 0);
      gl.vertexAttribPointer(this.aUv, 2, gl.FLOAT, false, stride, 8);
      gl.vertexAttribPointer(this.aColor, 4, gl.FLOAT, false, stride, 16);
      const big = n > 65535 && this.indexUint32;
      gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, big ? new Uint32Array(b.indices) : new Uint16Array(b.indices), gl.STREAM_DRAW);
      gl.bindTexture(gl.TEXTURE_2D, this.textures[b.page] || null);
      this._blend(b.blend);
      gl.drawElements(gl.TRIANGLES, b.indices.length, big ? gl.UNSIGNED_INT : gl.UNSIGNED_SHORT, 0);
    }
    // Leave the attribute slots as found: a host engine sharing this WebGL context (Phaser) sets up its own.
    gl.disableVertexAttribArray(this.aPos);
    gl.disableVertexAttribArray(this.aUv);
    gl.disableVertexAttribArray(this.aColor);
  }
}

/** Bounds {x, y, width, height} of the batches' points, or null. */
export function batchBounds(batches) {
  let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
  for (const b of batches)
    for (let i = 0; i < b.positions.length; i += 2) {
      const x = b.positions[i], y = b.positions[i + 1];
      if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
    }
  return x0 > x1 ? null : { x: x0, y: y0, width: x1 - x0, height: y1 - y0 };
}

function loadImage(src) {
  return new Promise((resolve, reject) => {
    const img = new Image();
    img.crossOrigin = "anonymous";
    img.onload = () => resolve(img);
    img.onerror = () => reject(new Error("Osteon2D: cannot load image " + src));
    img.src = src;
  });
}

/**
 * Plays an Osteon2D skeleton in a canvas: loading, the animation loop, fitting to the canvas and resizing.
 * Options: animation, skin, loop (true), speed (1), paused (false), background ("transparent" or a CSS colour),
 * fit ("animation": frame the whole animation, "pose": the setup pose, or a {x, y, width, height} box in skeleton units),
 * padding (pixels, 24), mix (crossfade seconds when switching animations, 0.2), onEvent ((name, event) => {}).
 */
export class Player {
  /** Loads files by URL: { skeleton: "x.json", atlas: "x.atlas", ...options }. Page images are found next to the atlas. */
  static async load(canvas, options) {
    const [json, atlasText] = await Promise.all([
      fetch(options.skeleton).then((r) => { if (!r.ok) throw new Error("Osteon2D: cannot load " + options.skeleton); return r.text(); }),
      fetch(options.atlas).then((r) => { if (!r.ok) throw new Error("Osteon2D: cannot load " + options.atlas); return r.text(); }),
    ]);
    const base = new URL(options.atlas, document.baseURI);
    const atlas = Atlas.parse(atlasText);
    await Promise.all(atlas.pages.map(async (p) => { p.image = await loadImage(new URL(p.file, base).href); }));
    return new Player(canvas, SkeletonData.fromJson(json), atlas, options);
  }

  /**
   * Builds a player from data already in memory: skeleton JSON (text or object), atlas text, and the page images as
   * { "page.png": image or URL }. Used by the drag-and-drop player and by exported single-file pages.
   */
  static async fromData(canvas, skeletonJson, atlasText, images, options = {}) {
    const atlas = Atlas.parse(atlasText);
    await Promise.all(atlas.pages.map(async (p) => {
      const key = Object.keys(images).find((k) => k === p.file || k.split(/[\\/]/).pop() === p.file.split(/[\\/]/).pop());
      if (!key) throw new Error("Osteon2D: atlas page image missing: " + p.file);
      const src = images[key];
      p.image = typeof src === "string" ? await loadImage(src) : src;
    }));
    return new Player(canvas, SkeletonData.fromJson(skeletonJson), atlas, options);
  }

  constructor(canvas, data, atlas, options = {}) {
    this.canvas = canvas;
    const gl = canvas.getContext("webgl", { alpha: true, premultipliedAlpha: true, antialias: true, preserveDrawingBuffer: !!options.preserveDrawingBuffer });
    if (!gl) throw new Error("Osteon2D: WebGL is not available");
    this.gl = gl;
    this.data = data;
    this.atlas = atlas;
    this.renderer = new Renderer(gl);
    this.renderer.setPages(atlas);
    this.skeleton = new Skeleton(data);
    this.state = new AnimationState(data);
    this.state.defaultMix = options.mix ?? 0.2;
    this.state.onEvent = (track, e) => { if (this.onEvent) this.onEvent(e.name, e); };
    this.builder = new MeshBuilder(atlas);
    this.onEvent = options.onEvent || null;
    this.speed = options.speed ?? 1;
    this.paused = !!options.paused;
    this.loop = options.loop ?? true;
    this.background = options.background || "transparent";
    this.fit = options.fit || "animation";
    this.padding = options.padding ?? 24;
    this._bounds = null;
    this._last = 0;
    this._raf = 0;
    this.stateMachine = null;
    this.ragdoll = null;
    if (options.ragdoll) this.setRagdoll(options.ragdoll, options.colliders);
    if (options.skin) this.setSkin(options.skin);
    const anim = options.animation ?? (data.animations.length ? data.animations[0].name : null);
    if (anim) this.setAnimation(anim, this.loop, 0);
    else this._updateBounds();
    if (options.stateMachine) { this.setStateMachine(options.stateMachine); this.update(0); }
    if (options.autoplay !== false) this.start();
  }

  get animations() { return this.data.animations.map((a) => a.name); }
  get skins() { return this.data.skins.map((s) => s.name); }
  /** The animation playing on track 0 (follows queued animations). */
  get animation() { const e = this.state.tracks[0]; return e && e.animation >= 0 ? this.data.animations[e.animation].name : null; }
  /** Seconds the current animation has played (keeps growing while it loops). */
  get time() { const e = this.state.tracks[0]; return e ? e.trackTime : 0; }
  get duration() { const e = this.state.tracks[0]; return e && e.animation >= 0 ? this.data.animations[e.animation].duration : 0; }

  /** Switches animation; mix is the crossfade in seconds (defaults to the player's mix option). */
  setAnimation(name, loop = this.loop, mix) {
    const i = this.data.findAnimation(name);
    if (i < 0) throw new Error("Osteon2D: animation not found: " + name);
    const entry = this.state.setAnimation(0, i, loop);
    if (mix !== undefined) entry.mixDuration = mix;
    this.loop = loop;
    this._updateBounds();
    return entry;
  }

  setSkin(name) {
    this.skeleton.setSkinByName(name);
    this._updateBounds();
  }

  /** Poses the skeleton at an exact time of the current animation (no crossfade) and draws it. */
  seek(time) {
    const name = this.animation;
    this.state.clearTracks();
    if (name) {
      this.state.setAnimation(0, this.data.findAnimation(name), this.loop);
      this.state.update(time);
    }
    this.skeleton.resetPhysics();
    this._pose();
    this.render();
  }

  start() {
    if (this._raf) return;
    this._last = performance.now();
    const tick = (now) => {
      const dt = Math.min(0.1, (now - this._last) / 1000);
      this._last = now;
      if (!this.paused) this.update(dt * this.speed);
      this.render();
      this._raf = requestAnimationFrame(tick);
    };
    this._raf = requestAnimationFrame(tick);
  }

  stop() { cancelAnimationFrame(this._raf); this._raf = 0; }

  /** Follows a state machine made in Osteon2D (text or object of name.states.json; null stops it). Set its parameters on the
   *  returned runner: runner.setFloat("speed", 1), setBool, setInt, setTrigger; runner.onEnter = (state) => {}. */
  setStateMachine(json) {
    this.stateMachine = json ? new StateMachineRunner(StateMachine.fromJson(json)) : null;
    return this.stateMachine;
  }

  /** Loads a ragdoll made in Osteon2D (text or object of name.ragdoll.json; null removes it) and returns it:
   *  ragdoll.start(player.skeleton, vx, vy), ragdoll.hit(player.skeleton, "head", vx, vy), ragdoll.getUp().
   *  colliders is what it lands on, in skeleton units, y up (see Ragdoll); the default is a floor at y = 0. */
  setRagdoll(json, colliders) {
    this.skeleton.overrides = null;
    this.ragdoll = json ? new Ragdoll(this.data, RagdollData.fromJson(json)) : null;
    if (this.ragdoll) this.ragdoll.colliders = colliders || [{ type: "ground", x: 0, y: 0, nx: 0, ny: 1 }];
    return this.ragdoll;
  }

  update(dt) {
    if (this.ragdoll && this.ragdoll.limp); // nobody sees the animation: it waits
    else if (this.stateMachine) this.stateMachine.update(dt, this.state); else this.state.update(dt);
    this.skeleton.update(dt);
    this._pose(dt);
  }

  _pose(dt = 0) {
    const sk = this.skeleton;
    sk.setToSetupPose();
    this.state.apply(sk);
    if (this.ragdoll) this.ragdoll.update(sk, dt);
    sk.updateWorldTransform();
  }

  /** Frames the whole animation (sampled) so the camera does not jump while it plays. */
  _updateBounds() {
    const sk = this.skeleton;
    sk.overrides = null; // a ragdoll puts them back in _pose()
    let box = null;
    const grow = (b) => {
      if (!b) return;
      if (!box) { box = { ...b }; return; }
      const x1 = Math.max(box.x + box.width, b.x + b.width), y1 = Math.max(box.y + box.height, b.y + b.height);
      box.x = Math.min(box.x, b.x); box.y = Math.min(box.y, b.y); box.width = x1 - box.x; box.height = y1 - box.y;
    };
    if (typeof this.fit === "object") box = { ...this.fit };
    else {
      const anim = this.fit === "animation" && this.animation ? this.data.animations[this.data.findAnimation(this.animation)] : null;
      const steps = anim && anim.duration > 0 ? 30 : 0;
      for (let s = 0; s <= steps; s++) {
        sk.setToSetupPose();
        if (anim) applyAnimation(anim, sk, -1, (anim.duration * s) / Math.max(1, steps), false, null, 1, MixBlend.SETUP);
        sk.updateWorldTransform();
        grow(batchBounds(this.builder.build(sk)));
      }
    }
    this._bounds = box || { x: -100, y: -100, width: 200, height: 200 };
    this._pose();
  }

  _resize() {
    const c = this.canvas, dpr = window.devicePixelRatio || 1;
    const w = Math.max(1, Math.round(c.clientWidth * dpr)), h = Math.max(1, Math.round(c.clientHeight * dpr));
    if (c.clientWidth > 0 && (c.width !== w || c.height !== h)) { c.width = w; c.height = h; }
  }

  /** View transform that fits the bounds into a w x h pixel area with the given padding. */
  static fitView(bounds, w, h, pad) {
    const k = Math.min((w - pad * 2) / Math.max(1e-3, bounds.width), (h - pad * 2) / Math.max(1e-3, bounds.height));
    const cx = bounds.x + bounds.width / 2, cy = bounds.y + bounds.height / 2;
    return [(2 * k) / w, (2 * k) / h, (-2 * k * cx) / w, (-2 * k * cy) / h];
  }

  render() {
    this._resize();
    const gl = this.gl, c = this.canvas;
    gl.viewport(0, 0, c.width, c.height);
    if (this.background === "transparent") gl.clearColor(0, 0, 0, 0);
    else {
      if (this._bgCss !== this.background) { this._bgCss = this.background; this._bg = cssColor(this.background); }
      const [r, g, b, a] = this._bg;
      gl.clearColor(r * a, g * a, b * a, a);
    }
    gl.clear(gl.COLOR_BUFFER_BIT);
    const dpr = window.devicePixelRatio || 1;
    this.renderer.draw(this.builder.build(this.skeleton), Player.fitView(this._bounds, c.width, c.height, this.padding * dpr));
  }

  dispose() {
    this.stop();
    const ext = this.gl.getExtension("WEBGL_lose_context");
    if (ext) ext.loseContext();
  }
}

function cssColor(css) {
  const c = document.createElement("canvas");
  c.width = c.height = 1;
  const g = c.getContext("2d");
  g.fillStyle = css;
  g.fillRect(0, 0, 1, 1);
  const d = g.getImageData(0, 0, 1, 1).data;
  return [d[0] / 255, d[1] / 255, d[2] / 255, d[3] / 255];
}
