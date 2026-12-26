// Osteon2D web runtime: loads Osteon2D / Spine 4.x JSON skeletons, poses and animates them, and builds triangle
// batches for any renderer (osteon-webgl.js draws them with WebGL).
// Written for Osteon2D from the public JSON format description; it contains no Esoteric Software code.
// It follows the Godot runtime (runtimes/godot) line by line and is checked against the C++ editor engine
// (runtimes/tests/check_runtimes.ps1). Licensed under the Osteon 2D Community License 1.0 (LICENSE).
// No dependencies; works in browsers (ES module) and in Node 18+.

export const VERSION = "0.3.3";

const DEG_RAD = Math.PI / 180;
const RAD_DEG = 180 / Math.PI;

export const Inherit = { NORMAL: 0, ONLY_TRANSLATION: 1, NO_ROTATION_OR_REFLECTION: 2, NO_SCALE: 3, NO_SCALE_OR_REFLECTION: 4 };
export const BlendMode = { NORMAL: 0, ADDITIVE: 1, MULTIPLY: 2, SCREEN: 3 };
export const AttachmentType = { REGION: 0, MESH: 1, LINKED_MESH: 2, BOUNDING_BOX: 3, PATH: 4, POINT: 5, CLIPPING: 6 };
export const CurveType = { LINEAR: 0, STEPPED: 1, BEZIER: 2 };
export const TimelineType = {
  ROTATE: 0, TRANSLATE: 1, TRANSLATE_X: 2, TRANSLATE_Y: 3, SCALE: 4, SCALE_X: 5, SCALE_Y: 6, SHEAR: 7, SHEAR_X: 8, SHEAR_Y: 9, INHERIT: 10,
  ATTACHMENT: 11, RGBA: 12, RGB: 13, ALPHA: 14, RGBA2: 15, RGB2: 16, DEFORM: 17, SEQUENCE: 18, DRAW_ORDER: 19, EVENT: 20, IK: 21, TRANSFORM: 22,
  PHYSICS_INERTIA: 23, PHYSICS_STRENGTH: 24, PHYSICS_DAMPING: 25, PHYSICS_MASS: 26, PHYSICS_WIND: 27, PHYSICS_GRAVITY: 28, PHYSICS_MIX: 29, PHYSICS_RESET: 30,
};
export const MixBlend = { SETUP: 0, FIRST: 1, REPLACE: 2, ADD: 3 };

export class Color {
  constructor(r = 1, g = 1, b = 1, a = 1) { this.r = r; this.g = g; this.b = b; this.a = a; }
  copy() { return new Color(this.r, this.g, this.b, this.a); }
}

// ---------------------------------------------------------------- data

class BoneData {
  constructor() { this.name = ""; this.parent = -1; this.length = 0; this.x = 0; this.y = 0; this.rotation = 0; this.scaleX = 1; this.scaleY = 1; this.shearX = 0; this.shearY = 0; this.inherit = 0; this.skinRequired = false; }
}
class SlotData {
  constructor() { this.name = ""; this.bone = 0; this.color = new Color(); this.hasDark = false; this.dark = new Color(0, 0, 0, 1); this.attachment = ""; this.blend = 0; }
}
export class Attachment {
  constructor() {
    this.type = 0; this.name = ""; this.path = ""; this.color = new Color();
    this.x = 0; this.y = 0; this.rotation = 0; this.scaleX = 1; this.scaleY = 1; this.width = 0; this.height = 0;
    this.bones = [];          // weighted layout: per vertex [count, bone index * count]; empty = unweighted
    this.vertices = [];
    this.worldVerticesLength = 0;
    this.uvs = []; this.triangles = []; this.hullLength = 0;
    this.parentMesh = ""; this.parentSkin = ""; this.inheritTimelines = true;
    this.endSlot = "";
    this.seqCount = 0; this.seqStart = 1; this.seqDigits = 0; this.seqSetup = 0;
  }
  isWeighted() { return this.bones.length > 0; }
  deformLength() { return this.isWeighted() ? Math.trunc(this.vertices.length / 3) * 2 : this.vertices.length; }
}
class SkinData {
  constructor() { this.name = ""; this.attachments = new Map(); this.bones = []; this.constraints = []; }
  getAttachment(slot, name) { const m = this.attachments.get(slot); return m ? (m.get(name) || null) : null; }
  setAttachment(slot, name, a) { if (!this.attachments.has(slot)) this.attachments.set(slot, new Map()); this.attachments.get(slot).set(name, a); }
}
class EventData {
  constructor() { this.name = ""; this.intValue = 0; this.floatValue = 0; this.stringValue = ""; this.audioPath = ""; this.volume = 1; this.balance = 0; }
}
class IkData {
  constructor() { this.name = ""; this.order = 0; this.skinRequired = false; this.bones = []; this.target = 0; this.mix = 1; this.softness = 0; this.bendDirection = 1; this.compress = false; this.stretch = false; this.uniform = false; }
}
class TransformData {
  constructor() {
    this.name = ""; this.order = 0; this.skinRequired = false; this.bones = []; this.target = 0;
    this.mixRotate = 1; this.mixX = 1; this.mixY = 1; this.mixScaleX = 1; this.mixScaleY = 1; this.mixShearY = 1;
    this.offsetRotation = 0; this.offsetX = 0; this.offsetY = 0; this.offsetScaleX = 0; this.offsetScaleY = 0; this.offsetShearY = 0;
    this.relative = false; this.local = false;
  }
}
class PhysicsData {
  constructor() {
    this.name = ""; this.order = 0; this.skinRequired = false; this.bone = 0;
    this.x = 0; this.y = 0; this.rotate = 0; this.scaleX = 0; this.shearX = 0; this.limit = 5000; this.step = 1 / 60;
    this.inertia = 1; this.strength = 100; this.damping = 1; this.massInverse = 1; this.wind = 0; this.gravity = 0; this.mix = 1;
    this.global = {}; // property -> true: it follows the animation row for all constraints
  }
}
/** The properties of a physics constraint that can be animated: [JSON name, state field, default key value]. */
const PHYSICS_PROPS = [["inertia", "inertia", 1], ["strength", "strength", 0], ["damping", "damping", 1], ["mass", "massInverse", 1], ["wind", "wind", 0], ["gravity", "gravity", 0], ["mix", "mix", 1]];
class KeyFrame {
  constructor() {
    this.time = 0; this.v = [0, 0, 0, 0, 0, 0, 0]; this.curve = 0; this.bezier = []; this.sval = ""; this.sval2 = "";
    this.deform = []; this.drawOrder = null; this.flag1 = false; this.flag2 = false; this.flag3 = false; this.intValue = 0; this.volume = 1; this.balance = 0;
  }
}
class Timeline {
  constructor() { this.type = 0; this.target = -1; this.skin = ""; this.attachment = ""; this.keys = []; }
}
class Anim {
  constructor() { this.name = ""; this.timelines = []; this.duration = 0; }
}

const isNum = (v) => typeof v === "number";
const num = (d, k, def) => (isNum(d[k]) ? d[k] : def);
const int = (d, k, def) => (isNum(d[k]) ? Math.trunc(d[k]) : def);
const bool = (d, k, def) => (typeof d[k] === "boolean" ? d[k] : def);
const str = (d, k, def) => (typeof d[k] === "string" ? d[k] : def);
const floats = (d, k) => (Array.isArray(d[k]) ? d[k].map(Number) : []);
const ints = (d, k) => (Array.isArray(d[k]) ? d[k].map((x) => Math.trunc(Number(x))) : []);
const isObj = (v) => v !== null && typeof v === "object" && !Array.isArray(v);

function parseColor(hex, fallback) {
  if (hex === "") hex = fallback;
  if (hex.startsWith("#")) hex = hex.substring(1);
  if (hex.length === 6) hex += "ff";
  if (hex.length !== 8) hex = fallback;
  const h = (i) => parseInt(hex.substring(i, i + 2), 16) / 255;
  return new Color(h(0), h(2), h(4), h(6));
}
function parseInherit(s) {
  switch (s) {
    case "onlyTranslation": return Inherit.ONLY_TRANSLATION;
    case "noRotationOrReflection": return Inherit.NO_ROTATION_OR_REFLECTION;
    case "noScale": return Inherit.NO_SCALE;
    case "noScaleOrReflection": return Inherit.NO_SCALE_OR_REFLECTION;
  }
  return Inherit.NORMAL;
}
function parseBlend(s) {
  switch (s) { case "additive": return BlendMode.ADDITIVE; case "multiply": return BlendMode.MULTIPLY; case "screen": return BlendMode.SCREEN; }
  return BlendMode.NORMAL;
}

/** Setup-pose data of a skeleton. Create it with SkeletonData.fromJson(text or object). */
export class SkeletonData {
  constructor() {
    this.name = "skeleton"; this.version = ""; this.bones = []; this.slots = []; this.skins = []; this.events = []; this.animations = [];
    this.ik = []; this.transforms = []; this.physics = []; this.referenceScale = 100; this.warnings = []; this.fps = 30; this.error = "";
  }

  /** Parses skeleton JSON (a string or an already parsed object). Throws an Error when the data cannot be used. */
  static fromJson(json) {
    const d = new SkeletonData();
    if (!d._load(typeof json === "string" ? JSON.parse(json) : json)) throw new Error("Osteon2D: " + d.error);
    return d;
  }

  findBone(n) { return this.bones.findIndex((b) => b.name === n); }
  findSlot(n) { return this.slots.findIndex((s) => s.name === n); }
  findSkin(n) { return this.skins.findIndex((s) => s.name === n); }
  findAnimation(n) { return this.animations.findIndex((a) => a.name === n); }
  findEvent(n) { return this.events.findIndex((e) => e.name === n); }
  findAttachment(skinIndex, slot, name) {
    if (name === "") return null;
    if (skinIndex >= 0 && skinIndex < this.skins.length) { const a = this.skins[skinIndex].getAttachment(slot, name); if (a) return a; }
    return this.skins.length > 0 ? this.skins[0].getAttachment(slot, name) : null;
  }

  _boneList(cj, key) {
    const r = [];
    if (Array.isArray(cj[key])) for (const n of cj[key]) { const bi = this.findBone(String(n)); if (bi >= 0) r.push(bi); }
    return r;
  }

  _load(root) {
    if (!isObj(root)) { this.error = "Not a skeleton JSON object"; return false; }
    const sk = isObj(root.skeleton) ? root.skeleton : {};
    this.version = str(sk, "spine", "");
    this.fps = num(sk, "fps", 30); this.referenceScale = num(sk, "referenceScale", 100);
    if (this.version.startsWith("3")) { this.error = "Osteon2D runtimes read 4.x skeleton data; re-export this skeleton from Osteon2D."; return false; }

    for (const bj of root.bones || []) {
      const b = new BoneData();
      b.name = str(bj, "name", "");
      const parent = str(bj, "parent", "");
      if (parent !== "") { b.parent = this.findBone(parent); if (b.parent < 0) { this.error = "Parent bone not found: " + parent; return false; } }
      b.length = num(bj, "length", 0); b.x = num(bj, "x", 0); b.y = num(bj, "y", 0); b.rotation = num(bj, "rotation", 0);
      b.scaleX = num(bj, "scaleX", 1); b.scaleY = num(bj, "scaleY", 1); b.shearX = num(bj, "shearX", 0); b.shearY = num(bj, "shearY", 0);
      b.inherit = parseInherit(str(bj, "inherit", str(bj, "transform", "normal")));
      b.skinRequired = bool(bj, "skin", false);
      this.bones.push(b);
    }
    if (this.bones.length === 0) { const rb = new BoneData(); rb.name = "root"; this.bones.push(rb); }

    for (const sj of root.slots || []) {
      const s = new SlotData();
      s.name = str(sj, "name", "");
      s.bone = this.findBone(str(sj, "bone", ""));
      if (s.bone < 0) { this.error = "Slot bone not found for slot " + s.name; return false; }
      s.color = parseColor(str(sj, "color", ""), "ffffffff");
      if ("dark" in sj) { s.hasDark = true; s.dark = parseColor(str(sj, "dark", ""), "000000ff"); }
      s.attachment = str(sj, "attachment", "");
      s.blend = parseBlend(str(sj, "blend", "normal"));
      this.slots.push(s);
    }

    for (const cj of root.ik || []) {
      const c = new IkData();
      c.name = str(cj, "name", ""); c.order = int(cj, "order", 0); c.skinRequired = bool(cj, "skin", false);
      c.bones = this._boneList(cj, "bones"); c.target = this.findBone(str(cj, "target", ""));
      c.mix = num(cj, "mix", 1); c.softness = num(cj, "softness", 0); c.bendDirection = bool(cj, "bendPositive", true) ? 1 : -1;
      c.compress = bool(cj, "compress", false); c.stretch = bool(cj, "stretch", false); c.uniform = bool(cj, "uniform", false);
      if (c.bones.length === 0 || c.target < 0) { this.warnings.push("IK constraint ignored: " + c.name); continue; }
      this.ik.push(c);
    }
    for (const cj of root.transform || []) {
      const c = new TransformData();
      c.name = str(cj, "name", ""); c.order = int(cj, "order", 0); c.skinRequired = bool(cj, "skin", false);
      c.bones = this._boneList(cj, "bones"); c.target = this.findBone(str(cj, "target", ""));
      c.local = bool(cj, "local", false); c.relative = bool(cj, "relative", false) || bool(cj, "additive", false);
      c.offsetRotation = num(cj, "rotation", 0); c.offsetX = num(cj, "x", 0); c.offsetY = num(cj, "y", 0);
      c.offsetScaleX = num(cj, "scaleX", 0); c.offsetScaleY = num(cj, "scaleY", 0); c.offsetShearY = num(cj, "shearY", 0);
      c.mixRotate = num(cj, "mixRotate", 1); c.mixX = num(cj, "mixX", 1); c.mixY = num(cj, "mixY", c.mixX);
      c.mixScaleX = num(cj, "mixScaleX", 1); c.mixScaleY = num(cj, "mixScaleY", c.mixScaleX); c.mixShearY = num(cj, "mixShearY", 1);
      if ("properties" in cj) this.warnings.push(`Transform constraint '${c.name}' uses 4.3 property links, which this runtime does not apply yet`);
      if (c.bones.length === 0 || c.target < 0) { this.warnings.push("Transform constraint ignored: " + c.name); continue; }
      this.transforms.push(c);
    }
    for (const cj of root.physics || []) {
      const c = new PhysicsData();
      c.name = str(cj, "name", ""); c.order = int(cj, "order", 0); c.skinRequired = bool(cj, "skin", false);
      c.bone = this.findBone(str(cj, "bone", ""));
      c.x = num(cj, "x", 0); c.y = num(cj, "y", 0); c.rotate = num(cj, "rotate", 0); c.scaleX = num(cj, "scaleX", 0); c.shearX = num(cj, "shearX", 0);
      c.limit = num(cj, "limit", 5000); c.step = 1 / Math.min(Math.max(num(cj, "fps", 60), 1), 1000);
      c.inertia = num(cj, "inertia", 1); c.strength = num(cj, "strength", 100); c.damping = num(cj, "damping", 1);
      c.massInverse = 1 / Math.max(num(cj, "mass", 1), 1e-3); c.wind = num(cj, "wind", 0); c.gravity = num(cj, "gravity", 0); c.mix = num(cj, "mix", 1);
      for (const [name] of PHYSICS_PROPS) c.global[name] = bool(cj, name + "Global", false);
      if (c.bone < 0) { this.warnings.push("Physics constraint ignored: " + c.name); continue; }
      this.physics.push(c);
    }
    for (const k of ["path", "slider"])
      if (Array.isArray(root[k]) && root[k].length > 0) this.warnings.push(`'${k}' constraints are not supported by this runtime yet; their bones keep the animated pose`);

    if (Array.isArray(root.skins)) {
      for (const sj of root.skins) {
        const skin = new SkinData();
        skin.name = str(sj, "name", "");
        skin.bones = this._boneList(sj, "bones");
        for (const key of ["ik", "transform", "path", "physics", "slider", "constraints"])
          if (Array.isArray(sj[key])) for (const n of sj[key]) skin.constraints.push(String(n));
        this._readSkinAttachments(isObj(sj.attachments) ? sj.attachments : {}, skin);
        this.skins.push(skin);
      }
    }
    const def = this.findSkin("default");
    if (def > 0) { const s0 = this.skins[def]; this.skins.splice(def, 1); this.skins.unshift(s0); }
    if (this.skins.length === 0) { const ds = new SkinData(); ds.name = "default"; this.skins.push(ds); }

    if (isObj(root.events)) {
      for (const k of Object.keys(root.events)) {
        const ej = root.events[k], e = new EventData();
        e.name = k; e.intValue = int(ej, "int", 0); e.floatValue = num(ej, "float", 0); e.stringValue = str(ej, "string", "");
        e.audioPath = str(ej, "audio", ""); e.volume = num(ej, "volume", 1); e.balance = num(ej, "balance", 0);
        this.events.push(e);
      }
    }
    if (isObj(root.animations)) for (const k of Object.keys(root.animations)) this.animations.push(this._readAnimation(k, root.animations[k]));
    return true;
  }

  _readSkinAttachments(atts, skin) {
    for (const slotName of Object.keys(atts)) {
      const slot = this.findSlot(slotName);
      if (slot < 0) { this.warnings.push(`Skin '${skin.name}': unknown slot ${slotName}`); continue; }
      for (const attName of Object.keys(atts[slotName])) {
        const a = this._readAttachment(atts[slotName][attName], attName);
        if (a) { a.name = attName; skin.setAttachment(slot, attName, a); }
      }
    }
  }

  _readVertices(j, a, length) {
    const v = floats(j, "vertices");
    a.worldVerticesLength = length;
    if (v.length === length) { a.vertices = v; a.bones = []; return; }
    const boneList = [], verts = [];
    let i = 0;
    while (i < v.length) {
      const count = Math.trunc(v[i++]);
      boneList.push(count);
      for (let k = 0; k < count; k++) {
        let b = Math.trunc(v[i]);
        if (b < 0 || b >= this.bones.length) { this.warnings.push("Weighted vertex references a missing bone"); b = 0; }
        boneList.push(b);
        verts.push(v[i + 1], v[i + 2], v[i + 3]);
        i += 4;
      }
    }
    a.bones = boneList; a.vertices = verts;
  }

  _readAttachment(j, attName) {
    const a = new Attachment();
    a.name = str(j, "name", attName); a.path = str(j, "path", ""); a.color = parseColor(str(j, "color", ""), "ffffffff");
    if (isObj(j.sequence)) { const s = j.sequence; a.seqCount = int(s, "count", 0); a.seqStart = int(s, "start", 1); a.seqDigits = int(s, "digits", 0); a.seqSetup = int(s, "setup", 0); }
    const type = str(j, "type", "region");
    switch (type) {
      case "region":
        a.type = AttachmentType.REGION; a.x = num(j, "x", 0); a.y = num(j, "y", 0); a.scaleX = num(j, "scaleX", 1); a.scaleY = num(j, "scaleY", 1);
        a.rotation = num(j, "rotation", 0); a.width = num(j, "width", 32); a.height = num(j, "height", 32); break;
      case "mesh":
        a.type = AttachmentType.MESH; a.uvs = floats(j, "uvs"); a.triangles = ints(j, "triangles"); this._readVertices(j, a, a.uvs.length);
        a.hullLength = int(j, "hull", 0); a.width = num(j, "width", 0); a.height = num(j, "height", 0); break;
      case "linkedmesh":
        a.type = AttachmentType.LINKED_MESH; a.parentMesh = str(j, "parent", ""); a.parentSkin = str(j, "skin", "");
        a.inheritTimelines = bool(j, "timelines", bool(j, "deform", true)); a.width = num(j, "width", 0); a.height = num(j, "height", 0); break;
      case "boundingbox": a.type = AttachmentType.BOUNDING_BOX; this._readVertices(j, a, int(j, "vertexCount", 0) * 2); break;
      case "path": a.type = AttachmentType.PATH; this._readVertices(j, a, int(j, "vertexCount", 0) * 2); break;
      case "point": a.type = AttachmentType.POINT; a.x = num(j, "x", 0); a.y = num(j, "y", 0); a.rotation = num(j, "rotation", 0); break;
      case "clipping": a.type = AttachmentType.CLIPPING; a.endSlot = str(j, "end", ""); this._readVertices(j, a, int(j, "vertexCount", 0) * 2); break;
      default: this.warnings.push("Unknown attachment type " + type); return null;
    }
    return a;
  }

  // ---- animations ----

  static _readCurve(kj, key) {
    const c = kj.curve;
    if (typeof c === "string") { if (c === "stepped") key.curve = CurveType.STEPPED; }
    else if (Array.isArray(c)) { key.curve = CurveType.BEZIER; key.bezier = c.map(Number); }
  }

  static _curveTimeline(type, target, arr, fields, defs) {
    const tl = new Timeline();
    tl.type = type; tl.target = target;
    for (const kj of arr) {
      const k = new KeyFrame();
      k.time = num(kj, "time", 0);
      for (let f = 0; f < fields.length; f++) k.v[f] = num(kj, fields[f], defs[f]);
      SkeletonData._readCurve(kj, k);
      tl.keys.push(k);
    }
    return tl;
  }

  static _colorTimeline(type, target, arr) {
    const alpha = type === TimelineType.RGBA || type === TimelineType.RGBA2;
    const two = type === TimelineType.RGBA2 || type === TimelineType.RGB2;
    const tl = new Timeline();
    tl.type = type; tl.target = target;
    for (const kj of arr) {
      const k = new KeyFrame();
      k.time = num(kj, "time", 0);
      const light = parseColor(str(kj, two ? "light" : "color", ""), "ffffffff");
      k.v[0] = light.r; k.v[1] = light.g; k.v[2] = light.b;
      let o = 3;
      if (alpha) { k.v[3] = light.a; o = 4; }
      if (two) { const dark = parseColor(str(kj, "dark", ""), "000000ff"); k.v[o] = dark.r; k.v[o + 1] = dark.g; k.v[o + 2] = dark.b; }
      SkeletonData._readCurve(kj, k);
      tl.keys.push(k);
    }
    return tl;
  }

  _readAnimation(animName, aj) {
    const list = [];
    const T = TimelineType;
    if (isObj(aj.bones)) {
      for (const boneName of Object.keys(aj.bones)) {
        const bone = this.findBone(boneName);
        if (bone < 0) { this.warnings.push(`Animation ${animName}: unknown bone ${boneName}`); continue; }
        const tls = aj.bones[boneName];
        for (const tn of Object.keys(tls)) {
          const arr = tls[tn];
          const ct = SkeletonData._curveTimeline;
          switch (tn) {
            case "rotate": list.push(ct(T.ROTATE, bone, arr, ["value"], [0])); break;
            case "translate": list.push(ct(T.TRANSLATE, bone, arr, ["x", "y"], [0, 0])); break;
            case "translatex": list.push(ct(T.TRANSLATE_X, bone, arr, ["value"], [0])); break;
            case "translatey": list.push(ct(T.TRANSLATE_Y, bone, arr, ["value"], [0])); break;
            case "scale": list.push(ct(T.SCALE, bone, arr, ["x", "y"], [1, 1])); break;
            case "scalex": list.push(ct(T.SCALE_X, bone, arr, ["value"], [1])); break;
            case "scaley": list.push(ct(T.SCALE_Y, bone, arr, ["value"], [1])); break;
            case "shear": list.push(ct(T.SHEAR, bone, arr, ["x", "y"], [0, 0])); break;
            case "shearx": list.push(ct(T.SHEAR_X, bone, arr, ["value"], [0])); break;
            case "sheary": list.push(ct(T.SHEAR_Y, bone, arr, ["value"], [0])); break;
            case "inherit": {
              const tl = new Timeline(); tl.type = T.INHERIT; tl.target = bone;
              for (const kj of arr) { const k = new KeyFrame(); k.time = num(kj, "time", 0); k.intValue = parseInherit(str(kj, "inherit", "normal")); tl.keys.push(k); }
              list.push(tl); break;
            }
            default: this.warnings.push("Unsupported bone timeline " + tn);
          }
        }
      }
    }
    if (isObj(aj.slots)) {
      for (const slotName of Object.keys(aj.slots)) {
        const slot = this.findSlot(slotName);
        if (slot < 0) { this.warnings.push(`Animation ${animName}: unknown slot ${slotName}`); continue; }
        const tls = aj.slots[slotName];
        for (const tn of Object.keys(tls)) {
          const arr = tls[tn];
          switch (tn) {
            case "attachment": {
              const tl = new Timeline(); tl.type = T.ATTACHMENT; tl.target = slot;
              for (const kj of arr) { const k = new KeyFrame(); k.time = num(kj, "time", 0); k.sval = str(kj, "name", ""); tl.keys.push(k); }
              list.push(tl); break;
            }
            case "rgba": list.push(SkeletonData._colorTimeline(T.RGBA, slot, arr)); break;
            case "rgb": list.push(SkeletonData._colorTimeline(T.RGB, slot, arr)); break;
            case "alpha": list.push(SkeletonData._curveTimeline(T.ALPHA, slot, arr, ["value"], [1])); break;
            case "rgba2": list.push(SkeletonData._colorTimeline(T.RGBA2, slot, arr)); break;
            case "rgb2": list.push(SkeletonData._colorTimeline(T.RGB2, slot, arr)); break;
            case "sequence": {
              const tl = new Timeline(); tl.type = T.SEQUENCE; tl.target = slot;
              for (const kj of arr) { const k = new KeyFrame(); k.time = num(kj, "time", 0); k.intValue = int(kj, "index", 0); k.sval = str(kj, "mode", "hold"); k.v[0] = num(kj, "delay", 0); tl.keys.push(k); }
              list.push(tl); break;
            }
            default: this.warnings.push("Unsupported slot timeline " + tn);
          }
        }
      }
    }
    if (isObj(aj.ik)) {
      for (const cn of Object.keys(aj.ik)) {
        let idx = -1;
        for (let i = 0; i < this.ik.length; i++) if (this.ik[i].name === cn) idx = i;
        if (idx < 0) continue;
        const arr = aj.ik[cn];
        const tl = SkeletonData._curveTimeline(T.IK, idx, arr, ["mix", "softness"], [1, 0]);
        arr.forEach((kj, i) => { tl.keys[i].flag1 = bool(kj, "bendPositive", true); tl.keys[i].flag2 = bool(kj, "compress", false); tl.keys[i].flag3 = bool(kj, "stretch", false); });
        list.push(tl);
      }
    }
    if (isObj(aj.transform)) {
      for (const cn of Object.keys(aj.transform)) {
        let idx = -1;
        for (let i = 0; i < this.transforms.length; i++) if (this.transforms[i].name === cn) idx = i;
        if (idx < 0) continue;
        const arr = aj.transform[cn];
        const tl = SkeletonData._curveTimeline(T.TRANSFORM, idx, arr, ["mixRotate", "mixX", "mixY", "mixScaleX", "mixScaleY", "mixShearY"], [1, 1, 1, 1, 1, 1]);
        arr.forEach((kj, i) => { if (!("mixY" in kj)) tl.keys[i].v[2] = tl.keys[i].v[1]; if (!("mixScaleY" in kj)) tl.keys[i].v[4] = tl.keys[i].v[3]; });
        list.push(tl);
      }
    }
    if (isObj(aj.physics)) {
      for (const cn of Object.keys(aj.physics)) {
        const idx = cn === "" ? -1 : this.physics.findIndex((c) => c.name === cn); // an empty name is the row for all
        if (cn !== "" && idx < 0) continue;
        for (const tn of Object.keys(aj.physics[cn])) {
          const arr = aj.physics[cn][tn], p = PHYSICS_PROPS.findIndex((x) => x[0] === tn);
          if (tn === "reset") list.push(SkeletonData._curveTimeline(T.PHYSICS_RESET, idx, arr, [], []));
          else if (p >= 0) list.push(SkeletonData._curveTimeline(T.PHYSICS_INERTIA + p, idx, arr, ["value"], [PHYSICS_PROPS[p][2]]));
          else this.warnings.push("Unsupported physics timeline " + tn);
        }
      }
    }
    // Deform lives under "attachments" (4.2) or "deform" (4.0/4.1): skin -> slot -> attachment.
    for (const dk of ["attachments", "deform"]) {
      const dm = aj[dk];
      if (!isObj(dm)) continue;
      for (const skinName of Object.keys(dm)) {
        const si = this.findSkin(skinName);
        if (si < 0) continue;
        for (const slotName of Object.keys(dm[skinName])) {
          const slot = this.findSlot(slotName);
          if (slot < 0) continue;
          for (const attName of Object.keys(dm[skinName][slotName])) {
            let arrObj = dm[skinName][slotName][attName];
            if (dk === "attachments") { if (!isObj(arrObj) || !("deform" in arrObj)) continue; arrObj = arrObj.deform; }
            if (!Array.isArray(arrObj)) continue;
            const att = this.skins[si].getAttachment(slot, attName);
            if (!att) continue;
            let geom = att;
            if (att.type === AttachmentType.LINKED_MESH) {
              const ps = att.parentSkin === "" ? 0 : this.findSkin(att.parentSkin);
              geom = this.findAttachment(ps, slot, att.parentMesh);
              if (!geom) continue;
            }
            const length = geom.deformLength();
            const tl = new Timeline();
            tl.type = T.DEFORM; tl.target = slot; tl.skin = skinName; tl.attachment = attName;
            for (const kj of arrObj) {
              const k = new KeyFrame();
              k.time = num(kj, "time", 0);
              k.deform = new Array(length).fill(0);
              const v = floats(kj, "vertices");
              const off = Math.max(0, int(kj, "offset", 0));
              for (let n = 0; n < v.length; n++) if (off + n < length) k.deform[off + n] = v[n];
              SkeletonData._readCurve(kj, k);
              tl.keys.push(k);
            }
            list.push(tl);
          }
        }
      }
    }
    if (Array.isArray(aj.drawOrder)) {
      const n = this.slots.length;
      const tl = new Timeline();
      tl.type = T.DRAW_ORDER;
      for (const kj of aj.drawOrder) {
        const k = new KeyFrame();
        k.time = num(kj, "time", 0);
        if (Array.isArray(kj.offsets)) {
          const order = new Array(n).fill(-1);
          const unchanged = [];
          let orig = 0;
          for (const oj of kj.offsets) {
            const si = this.findSlot(str(oj, "slot", ""));
            if (si < 0) continue;
            while (orig !== si && orig < n) unchanged.push(orig++);
            const pos = orig + int(oj, "offset", 0);
            if (pos >= 0 && pos < n) order[pos] = orig;
            orig++;
          }
          while (orig < n) unchanged.push(orig++);
          for (let i = n - 1; i >= 0; i--) if (order[i] === -1 && unchanged.length > 0) order[i] = unchanged.pop();
          if (!order.includes(-1)) k.drawOrder = order;
        }
        tl.keys.push(k);
      }
      list.push(tl);
    }
    if (Array.isArray(aj.events)) {
      const tl = new Timeline();
      tl.type = T.EVENT;
      for (const kj of aj.events) {
        const k = new KeyFrame();
        k.time = num(kj, "time", 0); k.sval = str(kj, "name", "");
        if ("int" in kj) { k.flag1 = true; k.intValue = int(kj, "int", 0); }
        if ("float" in kj) { k.flag2 = true; k.v[0] = num(kj, "float", 0); }
        if ("string" in kj) { k.flag3 = true; k.sval2 = str(kj, "string", ""); }
        k.volume = num(kj, "volume", 1); k.balance = num(kj, "balance", 0);
        tl.keys.push(k);
      }
      list.push(tl);
    }
    const anim = new Anim();
    anim.name = animName;
    anim.timelines = list;
    for (const tl of list) {
      tl.keys.sort((a, b) => a.time - b.time); // stable, like the other runtimes
      for (const k of tl.keys) anim.duration = Math.max(anim.duration, k.time);
    }
    return anim;
  }
}

// ---------------------------------------------------------------- skeleton

class Bone {
  constructor(index, parent) {
    this.index = index; this.parent = parent; this.children = [];
    this.x = 0; this.y = 0; this.rotation = 0; this.scaleX = 1; this.scaleY = 1; this.shearX = 0; this.shearY = 0; this.inherit = 0;
    this.ax = 0; this.ay = 0; this.arotation = 0; this.ascaleX = 1; this.ascaleY = 1; this.ashearX = 0; this.ashearY = 0;
    this.a = 1; this.b = 0; this.c = 0; this.d = 1; this.worldX = 0; this.worldY = 0;
    this.sorted = false; this.active = true;
  }
  worldRotationX() { return Math.atan2(this.c, this.a) * RAD_DEG; }
  worldRotationY() { return Math.atan2(this.d, this.b) * RAD_DEG; }
}
class Slot {
  constructor(index, bone) {
    this.index = index; this.bone = bone; this.color = new Color(); this.dark = new Color(0, 0, 0, 1); this.hasDark = false;
    this.attachment = ""; this.deform = []; this.deformFor = ""; this.sequenceIndex = -1;
  }
}
class IkState { constructor() { this.mix = 1; this.softness = 0; this.bendDirection = 1; this.compress = false; this.stretch = false; this.active = true; } }
class TransformState { constructor() { this.mixRotate = 1; this.mixX = 1; this.mixY = 1; this.mixScaleX = 1; this.mixScaleY = 1; this.mixShearY = 1; this.active = true; } }

class PhysicsState {
  constructor() {
    this.inertia = 1; this.strength = 100; this.damping = 1; this.massInverse = 1; this.wind = 0; this.gravity = 0; this.mix = 1; this.active = true;
    this.reset = true; this.ux = 0; this.uy = 0; this.cx = 0; this.cy = 0;
    this.xOffset = 0; this.xVelocity = 0; this.yOffset = 0; this.yVelocity = 0;
    this.rotateOffset = 0; this.rotateVelocity = 0; this.scaleOffset = 0; this.scaleVelocity = 0; this.remaining = 0; this.lastTime = 0;
  }
}

const CACHE_BONE = 0, CACHE_IK = 1, CACHE_TRANSFORM = 2, CACHE_PHYSICS = 3;

export function wrapDeg(d) {
  d = d % 360;
  if (d > 180) d -= 360;
  else if (d <= -180) d += 360;
  return d;
}
function wrapRad(r) { if (r > Math.PI) return r - 2 * Math.PI; if (r < -Math.PI) return r + 2 * Math.PI; return r; }
const atan2Deg = (y, x) => Math.atan2(y, x) * RAD_DEG;

/**
 * A posed instance of SkeletonData: world transforms, IK, transform and physics constraints, slot state.
 * Each frame: state.update(dt); skeleton.update(dt); skeleton.setToSetupPose(); state.apply(skeleton); skeleton.updateWorldTransform();
 */
export class Skeleton {
  constructor(data) {
    this.data = data;
    this.bones = data.bones.map((bd, i) => new Bone(i, bd.parent));
    for (const b of this.bones) if (b.parent >= 0) this.bones[b.parent].children.push(b.index);
    this.slots = data.slots.map((sd, i) => new Slot(i, sd.bone));
    this.drawOrder = this.slots.map((s, i) => i);
    this.ik = data.ik.map(() => new IkState());
    this.transforms = data.transforms.map(() => new TransformState());
    this.physics = data.physics.map(() => new PhysicsState());
    this.time = 0; // the clock physics constraints run on
    this.overrides = null; // bones something else moves (a Ragdoll): null, or per bone null or {placed, a, b, c, d, x, y} in world space
    this.skin = 0; this.x = 0; this.y = 0; this.scaleX = 1; this.scaleY = 1; this.color = new Color();
    this._cache = [];
    this.updateCache();
    this.setToSetupPose();
  }

  /** Moves the physics clock on by `delta` seconds. Without it physics constraints stay still. */
  update(delta) { this.time += delta; }

  /** Tells physics constraints that the whole character moved by (dx, dy) skeleton units (y up) in the world, so that hair and
   *  clothes swing when the game moves it. Call it before updateWorldTransform(). */
  physicsTranslate(dx, dy) { for (const c of this.physics) { c.ux -= dx; c.uy -= dy; c.cx -= dx; c.cy -= dy; } }

  /** Stops all physics motion: call it after moving the character somewhere else at once. */
  resetPhysics() {
    for (const c of this.physics) {
      c.xOffset = c.xVelocity = c.yOffset = c.yVelocity = c.rotateOffset = c.rotateVelocity = c.scaleOffset = c.scaleVelocity = c.remaining = 0;
      c.lastTime = this.time; c.reset = true;
    }
  }

  setSkinByName(name) {
    const i = this.data.findSkin(name);
    if (i < 0) throw new Error("Osteon2D: skin not found: " + name);
    this.skin = i;
    this.updateCache();
    this.setSlotsToSetupPose();
  }

  // ---- constraint / bone ordering ----
  updateCache() {
    const data = this.data, bones = this.bones, cache = (this._cache = []);
    const activeSkin = this.skin >= 0 && this.skin < data.skins.length ? data.skins[this.skin] : null;
    for (const b of bones) {
      const needs = data.bones[b.index].skinRequired;
      b.active = !needs || (activeSkin !== null && activeSkin.bones.includes(b.index));
      if (b.parent >= 0 && !bones[b.parent].active) b.active = false;
      b.sorted = !b.active;
    }
    const sortBone = (i) => {
      if (i < 0) return;
      const b = bones[i];
      if (b.sorted) return;
      if (b.parent >= 0) sortBone(b.parent);
      b.sorted = true;
      cache.push([CACHE_BONE, i]);
    };
    const sortReset = (list) => {
      for (const i of list) {
        const b = bones[i];
        if (!b.active) continue;
        if (b.sorted) sortReset(b.children);
        b.sorted = false;
      }
    };
    const order = [];
    data.ik.forEach((c, i) => order.push([c.order, CACHE_IK, i]));
    data.transforms.forEach((c, i) => order.push([c.order, CACHE_TRANSFORM, i]));
    data.physics.forEach((c, i) => order.push([c.order, CACHE_PHYSICS, i]));
    const sortedList = [];
    for (const item of order) { // stable insertion sort by order
      let pos = sortedList.length;
      while (pos > 0 && sortedList[pos - 1][0] > item[0]) pos--;
      sortedList.splice(pos, 0, item);
    }
    for (const [, type, idx] of sortedList) {
      if (type === CACHE_IK) {
        const cd = data.ik[idx];
        let act = bones[cd.target].active && (!cd.skinRequired || (activeSkin !== null && activeSkin.constraints.includes(cd.name)));
        for (const b of cd.bones) act = act && bones[b].active;
        this.ik[idx].active = act;
        if (!act) continue;
        sortBone(cd.target);
        const parent = cd.bones[0];
        sortBone(parent);
        if (cd.bones.length === 1) {
          cache.push([CACHE_IK, idx]);
          sortReset(bones[parent].children);
        } else {
          const child = cd.bones[cd.bones.length - 1];
          sortBone(child);
          cache.push([CACHE_IK, idx]);
          sortReset(bones[parent].children);
          bones[child].sorted = true;
        }
      } else if (type === CACHE_PHYSICS) {
        const cd = data.physics[idx];
        const act = bones[cd.bone].active && (!cd.skinRequired || (activeSkin !== null && activeSkin.constraints.includes(cd.name)));
        this.physics[idx].active = act;
        if (!act) continue;
        sortBone(cd.bone);
        cache.push([CACHE_PHYSICS, idx]);
        sortReset(bones[cd.bone].children);
        bones[cd.bone].sorted = true;
      } else {
        const cd = data.transforms[idx];
        let act = bones[cd.target].active && (!cd.skinRequired || (activeSkin !== null && activeSkin.constraints.includes(cd.name)));
        for (const b of cd.bones) act = act && bones[b].active;
        this.transforms[idx].active = act;
        if (!act) continue;
        sortBone(cd.target);
        for (const b of cd.bones) { if (cd.local) sortBone(bones[b].parent); sortBone(b); }
        cache.push([CACHE_TRANSFORM, idx]);
        for (const b of cd.bones) sortReset(bones[b].children);
        for (const b of cd.bones) bones[b].sorted = true;
      }
    }
    for (let i = 0; i < bones.length; i++) sortBone(i);
  }

  // ---- setup pose ----
  setToSetupPose() { this.setBonesToSetupPose(); this.setSlotsToSetupPose(); }

  setBonesToSetupPose() {
    for (const b of this.bones) {
      const bd = this.data.bones[b.index];
      b.x = bd.x; b.y = bd.y; b.rotation = bd.rotation; b.scaleX = bd.scaleX; b.scaleY = bd.scaleY; b.shearX = bd.shearX; b.shearY = bd.shearY; b.inherit = bd.inherit;
    }
    this.ik.forEach((s, i) => { const c = this.data.ik[i]; s.mix = c.mix; s.softness = c.softness; s.bendDirection = c.bendDirection; s.compress = c.compress; s.stretch = c.stretch; });
    this.transforms.forEach((t, i) => {
      const c = this.data.transforms[i];
      t.mixRotate = c.mixRotate; t.mixX = c.mixX; t.mixY = c.mixY; t.mixScaleX = c.mixScaleX; t.mixScaleY = c.mixScaleY; t.mixShearY = c.mixShearY;
    });
    this.physics.forEach((p, i) => {
      const c = this.data.physics[i];
      p.inertia = c.inertia; p.strength = c.strength; p.damping = c.damping; p.massInverse = c.massInverse; p.wind = c.wind; p.gravity = c.gravity; p.mix = c.mix;
    });
  }

  setSlotsToSetupPose() {
    this.slots.forEach((s, i) => {
      const sd = this.data.slots[i];
      this.drawOrder[i] = i;
      s.color = sd.color.copy(); s.hasDark = sd.hasDark; s.dark = sd.dark.copy();
      if (s.deform.length > 0) s.deform = []; // the setup pose has no deform, whatever was shown before
      s.deformFor = "";
      s.attachment = sd.attachment;
      s.sequenceIndex = -1;
    });
  }

  // ---- world transforms ----
  /** Computes every bone's world matrix. physics false: physics constraints do not run and move nothing. */
  updateWorldTransform(physics = true) {
    const over = this.overrides, moves = (list) => over !== null && list.some((b) => over[b]);
    this._rootA = this.scaleX; this._rootD = this.scaleY;
    for (const b of this.bones) { b.ax = b.x; b.ay = b.y; b.arotation = b.rotation; b.ascaleX = b.scaleX; b.ascaleY = b.scaleY; b.ashearX = b.shearX; b.ashearY = b.shearY; }
    for (const [type, i] of this._cache) {
      if (type === CACHE_BONE) {
        const b = this.bones[i], o = over !== null ? over[i] : null;
        if (o) {
          const p = this._parentMatrix(b);
          b.worldX = o.placed ? o.x : p[0] * b.x + p[1] * b.y + p[4]; b.worldY = o.placed ? o.y : p[2] * b.x + p[3] * b.y + p[5];
          b.a = o.a; b.b = o.b; b.c = o.c; b.d = o.d;
        } else this.updateBone(b, b.x, b.y, b.rotation, b.scaleX, b.scaleY, b.shearX, b.shearY);
      } else if (type === CACHE_IK) { if (!moves(this.data.ik[i].bones)) this._applyIk(i); }
      else if (type === CACHE_PHYSICS) { if (physics && !(over !== null && over[this.data.physics[i].bone])) this._applyPhysics(i); }
      else if (!moves(this.data.transforms[i].bones)) this._applyTransform(i);
    }
  }

  /** Parent matrix [a, b, c, d, worldX, worldY]; the root's parent is the skeleton scale and offset. */
  _parentMatrix(bone) {
    if (bone.parent < 0) return [this.scaleX, 0, 0, this.scaleY, this.x, this.y];
    const p = this.bones[bone.parent];
    return [p.a, p.b, p.c, p.d, p.worldX, p.worldY];
  }

  updateBone(bone, x, y, rot, sx, sy, shx, shy) {
    bone.ax = x; bone.ay = y; bone.arotation = rot; bone.ascaleX = sx; bone.ascaleY = sy; bone.ashearX = shx; bone.ashearY = shy;
    const skX = this.scaleX, skY = this.scaleY;
    if (bone.parent < 0) {
      const rx0 = (rot + shx) * DEG_RAD, ry0 = (rot + 90 + shy) * DEG_RAD;
      bone.a = Math.cos(rx0) * sx * skX; bone.b = Math.cos(ry0) * sy * skX;
      bone.c = Math.sin(rx0) * sx * skY; bone.d = Math.sin(ry0) * sy * skY;
      bone.worldX = x * skX + this.x; bone.worldY = y * skY + this.y;
      return;
    }
    const p = this.bones[bone.parent];
    let pa = p.a, pb = p.b, pc = p.c, pd = p.d;
    bone.worldX = pa * x + pb * y + p.worldX;
    bone.worldY = pc * x + pd * y + p.worldY;
    switch (bone.inherit) {
      case Inherit.NORMAL: {
        const rx = (rot + shx) * DEG_RAD, ry = (rot + 90 + shy) * DEG_RAD;
        const la = Math.cos(rx) * sx, lb = Math.cos(ry) * sy, lc = Math.sin(rx) * sx, ld = Math.sin(ry) * sy;
        bone.a = pa * la + pb * lc; bone.b = pa * lb + pb * ld; bone.c = pc * la + pd * lc; bone.d = pc * lb + pd * ld;
        return;
      }
      case Inherit.ONLY_TRANSLATION: {
        const rx = (rot + shx) * DEG_RAD, ry = (rot + 90 + shy) * DEG_RAD;
        bone.a = Math.cos(rx) * sx; bone.b = Math.cos(ry) * sy; bone.c = Math.sin(rx) * sx; bone.d = Math.sin(ry) * sy;
        break;
      }
      case Inherit.NO_ROTATION_OR_REFLECTION: {
        const isx = 1 / skX, isy = 1 / skY;
        pa *= isx; pc *= isy;
        let s = pa * pa + pc * pc, prx;
        if (s > 0.0001) { s = Math.abs(pa * pd * isy - pb * isx * pc) / s; pb = pc * s; pd = pa * s; prx = atan2Deg(pc, pa); }
        else { pa = 0; pc = 0; prx = 90 - atan2Deg(pd, pb); }
        const rx = (rot + shx - prx) * DEG_RAD, ry = (rot + shy - prx + 90) * DEG_RAD;
        const la = Math.cos(rx) * sx, lb = Math.cos(ry) * sy, lc = Math.sin(rx) * sx, ld = Math.sin(ry) * sy;
        bone.a = pa * la - pb * lc; bone.b = pa * lb - pb * ld; bone.c = pc * la + pd * lc; bone.d = pc * lb + pd * ld;
        break;
      }
      default: { // NO_SCALE, NO_SCALE_OR_REFLECTION
        let r = rot * DEG_RAD;
        const cs = Math.cos(r), sn = Math.sin(r);
        let za = (pa * cs + pb * sn) / skX, zc = (pc * cs + pd * sn) / skY;
        let s = Math.sqrt(za * za + zc * zc);
        if (s > 0.00001) s = 1 / s;
        za *= s; zc *= s;
        s = Math.sqrt(za * za + zc * zc);
        if (bone.inherit === Inherit.NO_SCALE && ((pa * pd - pb * pc < 0) !== ((skX < 0) !== (skY < 0)))) s = -s;
        r = Math.PI / 2 + Math.atan2(zc, za);
        const zb = Math.cos(r) * s, zd = Math.sin(r) * s;
        const la = Math.cos(shx * DEG_RAD) * sx, lb = Math.cos((90 + shy) * DEG_RAD) * sy, lc = Math.sin(shx * DEG_RAD) * sx, ld = Math.sin((90 + shy) * DEG_RAD) * sy;
        bone.a = za * la + zb * lc; bone.b = za * lb + zb * ld; bone.c = zc * la + zd * lc; bone.d = zc * lb + zd * ld;
      }
    }
    bone.a *= skX; bone.b *= skX; bone.c *= skY; bone.d *= skY;
  }

  static _decompose(ra, rb, rc, rd) { // [rotation, scaleX, scaleY, shearY]
    const sx = Math.sqrt(ra * ra + rc * rc), det = ra * rd - rb * rc, ly = Math.sqrt(rb * rb + rd * rd);
    if (sx > 0.0001) {
      const rot = atan2Deg(rc, ra), sy = det < 0 ? -ly : ly;
      const yAngle = det < 0 ? atan2Deg(-rd, -rb) : atan2Deg(rd, rb);
      const shy = ly > 0.0001 ? wrapDeg(yAngle - rot - 90) : 0;
      return [rot, sx, sy, shy];
    }
    return [90 - atan2Deg(rd, rb), 0, ly, 0];
  }

  static _mulInv(bone, ma, mb, mc, md) {
    const det = ma * md - mb * mc, id = Math.abs(det) < 1e-12 ? 0 : 1 / det;
    const ia = md * id, ib = -mb * id, ic = -mc * id, idd = ma * id;
    return [ia * bone.a + ib * bone.c, ia * bone.b + ib * bone.d, ic * bone.a + idd * bone.c, ic * bone.b + idd * bone.d];
  }

  static _decomposeInto(bone, m) {
    const dec = Skeleton._decompose(m[0], m[1], m[2], m[3]);
    bone.arotation = dec[0]; bone.ascaleX = dec[1]; bone.ascaleY = dec[2]; bone.ashearY = dec[3];
    return dec;
  }

  /** Recomputes the applied local pose from the bone's current world transform. */
  updateAppliedTransform(bone) {
    const pm = this._parentMatrix(bone);
    const pa = pm[0], pb = pm[1], pc = pm[2], pd = pm[3];
    let pid = pa * pd - pb * pc;
    pid = Math.abs(pid) < 1e-12 ? 0 : 1 / pid;
    const dx = bone.worldX - pm[4], dy = bone.worldY - pm[5];
    bone.ax = (dx * pd - dy * pb) * pid;
    bone.ay = (dy * pa - dx * pc) * pid;
    const skX = this.scaleX, skY = this.scaleY;
    bone.ashearX = 0;
    const mode = bone.parent < 0 ? Inherit.NORMAL : bone.inherit;
    switch (mode) {
      case Inherit.NORMAL: Skeleton._decomposeInto(bone, Skeleton._mulInv(bone, pa, pb, pc, pd)); return;
      case Inherit.ONLY_TRANSLATION: Skeleton._decomposeInto(bone, Skeleton._mulInv(bone, skX, 0, 0, skY)); return;
      case Inherit.NO_ROTATION_OR_REFLECTION: {
        const isx = 1 / skX, isy = 1 / skY;
        let qa = pa * isx, qc = pc * isy, qb = pb, qd = pd;
        let s = qa * qa + qc * qc, prx;
        if (s > 0.0001) { s = Math.abs(qa * pd * isy - pb * isx * qc) / s; qb = qc * s; qd = qa * s; prx = atan2Deg(qc, qa); }
        else { qa = 0; qc = 0; prx = 90 - atan2Deg(pd, pb); }
        Skeleton._decomposeInto(bone, Skeleton._mulInv(bone, skX * qa, -skX * qb, skY * qc, skY * qd));
        bone.arotation += prx;
        return;
      }
      default: {
        const wa = bone.a / skX, wc = bone.c / skY, theta = Math.atan2(wc, wa);
        const ia = pd, ib = -pb, ic = -pc, id = pa;
        const dirx = Math.cos(theta) * skX, diry = Math.sin(theta) * skY;
        let lx = ia * dirx + ib * diry, ly = ic * dirx + id * diry;
        if (pa * pd - pb * pc < 0) { lx = -lx; ly = -ly; }
        const rr = Math.atan2(ly, lx), cs = Math.cos(rr), sn = Math.sin(rr);
        let za = (pa * cs + pb * sn) / skX, zc = (pc * cs + pd * sn) / skY;
        const zl = Math.sqrt(za * za + zc * zc);
        if (zl > 0.00001) { za /= zl; zc /= zl; }
        let sgn = 1;
        if (bone.inherit === Inherit.NO_SCALE && ((pa * pd - pb * pc < 0) !== ((skX < 0) !== (skY < 0)))) sgn = -1;
        const zr = Math.PI / 2 + Math.atan2(zc, za);
        const zb = Math.cos(zr) * sgn, zd = Math.sin(zr) * sgn;
        const m = Skeleton._mulInv(bone, skX * za, skX * zb, skY * zc, skY * zd);
        const dec = Skeleton._decompose(m[0], m[1], m[2], m[3]);
        bone.arotation = rr * RAD_DEG; bone.ashearX = dec[0]; bone.ascaleX = dec[1]; bone.ascaleY = dec[2]; bone.ashearY = dec[3];
      }
    }
  }

  localToWorld(b, lx, ly) { return [lx * b.a + ly * b.b + b.worldX, lx * b.c + ly * b.d + b.worldY]; }

  // ---- physics: a spring and damper on one bone, in fixed steps ----
  _applyPhysics(index) {
    const d = this.data.physics[index], c = this.physics[index];
    if (!c.active) return;
    const bone = this.bones[d.bone];
    const moveX = d.x > 0, moveY = d.y > 0, turns = d.rotate > 0 || d.shearX > 0, scales = d.scaleX > 0;
    const length = this.data.bones[d.bone].length;
    const armX = bone.a * length, armY = bone.c * length, arm = Math.sqrt(armX * armX + armY * armY);
    const angular = (turns || scales) && arm > 0.0001;
    const bx = bone.worldX, by = bone.worldY;
    const delta = this.time - c.lastTime;
    c.lastTime = this.time;
    if (c.reset || delta < 0) c.reset = false;
    else if (delta > 0) {
      const maxMove = d.limit * Math.min(delta, 1), inertia = c.inertia;
      const limited = (x, y) => { const l2 = x * x + y * y; if (l2 > maxMove * maxMove && l2 > 0) { const s = maxMove / Math.sqrt(l2); return [x * s, y * s]; } return [x, y]; };
      if (moveX || moveY) {
        const [dx, dy] = limited(c.ux - bx, c.uy - by);
        if (moveX) c.xOffset += dx * inertia;
        if (moveY) c.yOffset += dy * inertia;
      }
      if (angular) {
        const [mx, my] = limited(c.cx - bx - armX, c.cy - by - armY);
        const px = armX + mx, py = armY + my;
        if (turns) c.rotateOffset += Math.atan2(armX * py - armY * px, armX * px + armY * py) * inertia;
        if (scales) c.scaleOffset += ((px * armX + py * armY) / (arm * arm) - 1) * inertia;
      }
      c.remaining += Math.min(delta, 1);
      const step = d.step > 0 ? d.step : 1 / 60, m = c.massInverse * step, k = c.strength;
      const damp = Math.pow(Math.min(1, Math.max(0, c.damping)), 60 * step), ref = this.data.referenceScale;
      const fx = c.wind * ref * this.scaleX, fy = -c.gravity * ref * this.scaleY;
      const ux = arm > 0 ? armX / arm : 1, uy = arm > 0 ? armY / arm : 0;
      const torque = angular ? (ux * fy - uy * fx) / arm : 0, stretch = angular ? (ux * fx + uy * fy) / arm : 0;
      while (c.remaining >= step - 1e-4) {
        c.remaining -= step;
        if (moveX) { c.xVelocity += (fx - c.xOffset * k) * m; c.xOffset += c.xVelocity * step; c.xVelocity *= damp; }
        if (moveY) { c.yVelocity += (fy - c.yOffset * k) * m; c.yOffset += c.yVelocity * step; c.yVelocity *= damp; }
        if (turns) { c.rotateVelocity += (torque - c.rotateOffset * k) * m; c.rotateOffset += c.rotateVelocity * step; c.rotateVelocity *= damp; }
        if (scales) { c.scaleVelocity += (stretch - c.scaleOffset * k) * m; c.scaleOffset += c.scaleVelocity * step; c.scaleVelocity *= damp; }
      }
    }
    c.ux = bx; c.uy = by; c.cx = bx + armX; c.cy = by + armY; // the pose without physics, for the next frame's motion
    const mix = c.mix;
    if (mix === 0) return;
    if (moveX) bone.worldX += c.xOffset * mix * d.x;
    if (moveY) bone.worldY += c.yOffset * mix * d.y;
    if (angular) {
      const r = c.rotateOffset * mix * d.rotate;
      if (r !== 0) {
        const cs = Math.cos(r), sn = Math.sin(r), a = bone.a, b = bone.b, cc = bone.c, dd = bone.d;
        bone.a = cs * a - sn * cc; bone.b = cs * b - sn * dd; bone.c = sn * a + cs * cc; bone.d = sn * b + cs * dd;
      }
      const sh = c.rotateOffset * mix * d.shearX;
      if (sh !== 0) { const cs = Math.cos(sh), sn = Math.sin(sh), a = bone.a, cc = bone.c; bone.a = cs * a - sn * cc; bone.c = sn * a + cs * cc; }
      if (scales) { const s = 1 + c.scaleOffset * mix * d.scaleX; if (s > 0) { bone.a *= s; bone.c *= s; } }
    }
    this.updateAppliedTransform(bone);
  }

  // ---- IK ----
  _applyIk(index) {
    const d = this.data.ik[index], c = this.ik[index];
    if (c.mix === 0) return;
    const target = this.bones[d.target];
    if (d.bones.length === 1) this._applyIk1(this.bones[d.bones[0]], target.worldX, target.worldY, c.compress, c.stretch, d.uniform, c.mix);
    else this._applyIk2(this.bones[d.bones[0]], this.bones[d.bones[1]], target.worldX, target.worldY, c.bendDirection, c.stretch, d.uniform, c.softness, c.mix);
  }

  _applyIk1(bone, targetX, targetY, compress, stretch, uniform, alpha) {
    const pm = this._parentMatrix(bone);
    let pa = pm[0], pb = pm[1], pc = pm[2], pd = pm[3];
    let rotationIk = -bone.ashearX - bone.arotation, tx, ty;
    if (bone.inherit === Inherit.ONLY_TRANSLATION) {
      tx = (targetX - bone.worldX) * (this.scaleX < 0 ? -1 : 1);
      ty = (targetY - bone.worldY) * (this.scaleY < 0 ? -1 : 1);
    } else {
      if (bone.inherit === Inherit.NO_ROTATION_OR_REFLECTION) {
        const s = Math.abs(pa * pd - pb * pc) / Math.max(0.0001, pa * pa + pc * pc);
        const sa = pa / this.scaleX, sc = pc / this.scaleY;
        pb = -sc * s * this.scaleX; pd = sa * s * this.scaleY;
        rotationIk += atan2Deg(sc, sa);
      }
      const xx = targetX - pm[4], yy = targetY - pm[5], dd = pa * pd - pb * pc;
      if (Math.abs(dd) <= 0.0001) { tx = 0; ty = 0; }
      else { tx = (xx * pd - yy * pb) / dd - bone.ax; ty = (yy * pa - xx * pc) / dd - bone.ay; }
    }
    rotationIk += atan2Deg(ty, tx);
    if (bone.ascaleX < 0) rotationIk += 180;
    if (rotationIk > 180) rotationIk -= 360;
    else if (rotationIk < -180) rotationIk += 360;
    let sx = bone.ascaleX, sy = bone.ascaleY;
    if (compress || stretch) {
      if (bone.inherit === Inherit.NO_SCALE || bone.inherit === Inherit.NO_SCALE_OR_REFLECTION) { tx = targetX - bone.worldX; ty = targetY - bone.worldY; }
      const b = this.data.bones[bone.index].length * sx;
      if (b > 0.0001) {
        const dd = tx * tx + ty * ty;
        if ((compress && dd < b * b) || (stretch && dd > b * b)) {
          const s = (Math.sqrt(dd) / b - 1) * alpha + 1;
          sx *= s;
          if (uniform) sy *= s;
        }
      }
    }
    this.updateBone(bone, bone.ax, bone.ay, bone.arotation + rotationIk * alpha, sx, sy, bone.ashearX, bone.ashearY);
  }

  _applyIk2(parent, child, targetX, targetY, bendDir, stretch, uniform, softness, alpha) {
    if (parent.inherit !== Inherit.NORMAL || child.inherit !== Inherit.NORMAL) return;
    const px = parent.ax, py = parent.ay;
    let psx = parent.ascaleX, psy = parent.ascaleY, sx = psx, sy = psy, csx = child.ascaleX;
    let os1, os2, s2;
    if (psx < 0) { psx = -psx; os1 = 180; s2 = -1; } else { os1 = 0; s2 = 1; }
    if (psy < 0) { psy = -psy; s2 = -s2; }
    if (csx < 0) { csx = -csx; os2 = 180; } else os2 = 0;
    const cx = child.ax;
    let cy, cwx, cwy;
    let a = parent.a, b = parent.b, c = parent.c, d = parent.d;
    const u = Math.abs(psx - psy) <= 0.0001;
    if (!u || stretch) { cy = 0; cwx = a * cx + parent.worldX; cwy = c * cx + parent.worldY; }
    else { cy = child.ay; cwx = a * cx + b * cy + parent.worldX; cwy = c * cx + d * cy + parent.worldY; }
    const pp = this._parentMatrix(parent);
    a = pp[0]; b = pp[1]; c = pp[2]; d = pp[3];
    let id = a * d - b * c;
    let x = cwx - pp[4], y = cwy - pp[5];
    id = Math.abs(id) <= 0.0001 ? 0 : 1 / id;
    const dx = (x * d - y * b) * id - px, dy = (y * a - x * c) * id - py;
    const l1 = Math.sqrt(dx * dx + dy * dy);
    let l2 = this.data.bones[child.index].length * csx;
    let a1 = 0, a2 = 0;
    if (l1 < 0.0001) {
      this._applyIk1(parent, targetX, targetY, false, stretch, false, alpha);
      this.updateBone(child, cx, cy, 0, child.ascaleX, child.ascaleY, child.ashearX, child.ashearY);
      return;
    }
    x = targetX - pp[4]; y = targetY - pp[5];
    let tx = (x * d - y * b) * id - px, ty = (y * a - x * c) * id - py;
    let dd = tx * tx + ty * ty;
    if (softness !== 0) {
      softness *= psx * (csx + 1) * 0.5;
      const td = Math.sqrt(dd), sd = td - l1 - l2 * psy + softness;
      if (sd > 0) {
        let p = Math.min(1, sd / (softness * 2)) - 1;
        p = (sd - softness * (1 - p * p)) / td;
        tx -= p * tx; ty -= p * ty;
        dd = tx * tx + ty * ty;
      }
    }
    if (u) {
      l2 *= psx;
      let cs = (dd - l1 * l1 - l2 * l2) / (2 * l1 * l2);
      if (cs < -1) { cs = -1; a2 = Math.PI * bendDir; }
      else if (cs > 1) {
        cs = 1; a2 = 0;
        if (stretch) { a = (Math.sqrt(dd) / (l1 + l2) - 1) * alpha + 1; sx *= a; if (uniform) sy *= a; }
      } else a2 = Math.acos(cs) * bendDir;
      a = l1 + l2 * cs;
      b = l2 * Math.sin(a2);
      a1 = Math.atan2(ty * a - tx * b, tx * a + ty * b);
    } else {
      a = psx * l2; b = psy * l2;
      const aa = a * a, bb = b * b, ta = Math.atan2(ty, tx);
      c = bb * l1 * l1 + aa * dd - aa * bb;
      const c1 = -2 * bb * l1, c2 = bb - aa;
      d = c1 * c1 - 4 * c2 * c;
      let solved = false;
      if (d >= 0) {
        let q = Math.sqrt(d);
        if (c1 < 0) q = -q;
        q = -(c1 + q) * 0.5;
        let r0 = q / c2;
        const r1 = c / q, r = Math.abs(r0) < Math.abs(r1) ? r0 : r1;
        r0 = dd - r * r;
        if (r0 >= 0) { y = Math.sqrt(r0) * bendDir; a1 = ta - Math.atan2(y, r); a2 = Math.atan2(y / psy, (r - l1) / psx); solved = true; }
      }
      if (!solved) {
        let minAngle = Math.PI, minX = l1 - a, minDist = minX * minX, minY = 0;
        let maxAngle = 0, maxX = l1 + a, maxDist = maxX * maxX, maxY = 0;
        c = -a * l1 / (aa - bb);
        if (c >= -1 && c <= 1) {
          c = Math.acos(c);
          x = a * Math.cos(c) + l1; y = b * Math.sin(c);
          d = x * x + y * y;
          if (d < minDist) { minAngle = c; minDist = d; minX = x; minY = y; }
          if (d > maxDist) { maxAngle = c; maxDist = d; maxX = x; maxY = y; }
        }
        if (dd <= (minDist + maxDist) * 0.5) { a1 = ta - Math.atan2(minY * bendDir, minX); a2 = minAngle * bendDir; }
        else { a1 = ta - Math.atan2(maxY * bendDir, maxX); a2 = maxAngle * bendDir; }
      }
    }
    const os = Math.atan2(cy, cx) * s2;
    let rotation = parent.arotation;
    a1 = (a1 - os) * RAD_DEG + os1 - rotation;
    if (a1 > 180) a1 -= 360; else if (a1 < -180) a1 += 360;
    this.updateBone(parent, px, py, rotation + a1 * alpha, sx, sy, 0, 0);
    rotation = child.arotation;
    a2 = ((a2 + os) * RAD_DEG - child.ashearX) * s2 + os2 - rotation;
    if (a2 > 180) a2 -= 360; else if (a2 < -180) a2 += 360;
    this.updateBone(child, cx, cy, rotation + a2 * alpha, child.ascaleX, child.ascaleY, child.ashearX, child.ashearY);
  }

  // ---- transform constraints ----
  _applyTransform(index) {
    const d = this.data.transforms[index], c = this.transforms[index];
    if (c.mixRotate === 0 && c.mixX === 0 && c.mixY === 0 && c.mixScaleX === 0 && c.mixScaleY === 0 && c.mixShearY === 0) return;
    if (d.local) this._transformLocal(d, c, d.relative);
    else this._transformWorld(d, c, d.relative);
  }

  _transformWorld(d, c, relative) {
    const t = this.bones[d.target];
    const ta = t.a, tb = t.b, tc = t.c, td = t.d;
    const degRadReflect = ta * td - tb * tc > 0 ? DEG_RAD : -DEG_RAD;
    const offsetRotation = d.offsetRotation * degRadReflect, offsetShearY = d.offsetShearY * degRadReflect;
    for (const bi of d.bones) {
      const b = this.bones[bi];
      if (c.mixRotate !== 0) {
        const a = b.a, bb = b.b, cc = b.c, dd = b.d;
        const r = relative ? wrapRad(Math.atan2(tc, ta) + offsetRotation) * c.mixRotate : wrapRad(Math.atan2(tc, ta) - Math.atan2(cc, a) + offsetRotation) * c.mixRotate;
        const cs = Math.cos(r), sn = Math.sin(r);
        b.a = cs * a - sn * cc; b.b = cs * bb - sn * dd; b.c = sn * a + cs * cc; b.d = sn * bb + cs * dd;
      }
      if (c.mixX !== 0 || c.mixY !== 0) {
        const w = this.localToWorld(t, d.offsetX, d.offsetY);
        if (relative) { b.worldX += w[0] * c.mixX; b.worldY += w[1] * c.mixY; }
        else { b.worldX += (w[0] - b.worldX) * c.mixX; b.worldY += (w[1] - b.worldY) * c.mixY; }
      }
      if (c.mixScaleX !== 0) {
        let s;
        if (relative) s = (Math.sqrt(ta * ta + tc * tc) - 1 + d.offsetScaleX) * c.mixScaleX + 1;
        else { s = Math.sqrt(b.a * b.a + b.c * b.c); if (s !== 0) s = (s + (Math.sqrt(ta * ta + tc * tc) - s + d.offsetScaleX) * c.mixScaleX) / s; }
        b.a *= s; b.c *= s;
      }
      if (c.mixScaleY !== 0) {
        let s;
        if (relative) s = (Math.sqrt(tb * tb + td * td) - 1 + d.offsetScaleY) * c.mixScaleY + 1;
        else { s = Math.sqrt(b.b * b.b + b.d * b.d); if (s !== 0) s = (s + (Math.sqrt(tb * tb + td * td) - s + d.offsetScaleY) * c.mixScaleY) / s; }
        b.b *= s; b.d *= s;
      }
      if (c.mixShearY > 0) {
        const by = Math.atan2(b.d, b.b);
        let r;
        if (relative) { r = wrapRad(Math.atan2(td, tb) - Math.atan2(tc, ta)); r = by + (r - Math.PI / 2 + offsetShearY) * c.mixShearY; }
        else { r = Math.atan2(td, tb) - Math.atan2(tc, ta) - (by - Math.atan2(b.c, b.a)); r = wrapRad(r); r = by + (r + offsetShearY) * c.mixShearY; }
        const s = Math.sqrt(b.b * b.b + b.d * b.d);
        b.b = Math.cos(r) * s; b.d = Math.sin(r) * s;
      }
      this.updateAppliedTransform(b);
    }
  }

  _transformLocal(d, c, relative) {
    const t = this.bones[d.target];
    for (const bi of d.bones) {
      const b = this.bones[bi];
      let rotation = b.arotation, x = b.ax, y = b.ay, sx = b.ascaleX, sy = b.ascaleY, shy = b.ashearY;
      if (relative) {
        rotation += (t.arotation + d.offsetRotation) * c.mixRotate;
        x += (t.ax + d.offsetX) * c.mixX;
        y += (t.ay + d.offsetY) * c.mixY;
        sx *= ((t.ascaleX - 1 + d.offsetScaleX) * c.mixScaleX) + 1;
        sy *= ((t.ascaleY - 1 + d.offsetScaleY) * c.mixScaleY) + 1;
        shy += (t.ashearY + d.offsetShearY) * c.mixShearY;
      } else {
        if (c.mixRotate !== 0) rotation += wrapDeg(t.arotation - rotation + d.offsetRotation) * c.mixRotate;
        x += (t.ax - x + d.offsetX) * c.mixX;
        y += (t.ay - y + d.offsetY) * c.mixY;
        if (c.mixScaleX !== 0 && sx !== 0) sx = (sx + (t.ascaleX - sx + d.offsetScaleX) * c.mixScaleX) / sx * sx;
        if (c.mixScaleY !== 0 && sy !== 0) sy = (sy + (t.ascaleY - sy + d.offsetScaleY) * c.mixScaleY) / sy * sy;
        if (c.mixShearY !== 0) shy += wrapDeg(t.ashearY - shy + d.offsetShearY) * c.mixShearY;
      }
      this.updateBone(b, x, y, rotation, sx, sy, b.ashearX, shy);
    }
  }

  // ---- attachments / geometry ----
  attachmentFor(slot) { return this.data.findAttachment(this.skin, slot.index, slot.attachment); }

  /** A linked mesh uses the geometry of its parent mesh. */
  geometry(slot, att) {
    if (att.type !== AttachmentType.LINKED_MESH) return att;
    const ps = att.parentSkin === "" ? 0 : this.data.findSkin(att.parentSkin);
    return this.data.findAttachment(ps, slot.index, att.parentMesh);
  }

  /** World vertices (x,y pairs) of a region (4 corners BL,TL,TR,BR), mesh or linked mesh; [] if not drawable. */
  worldVertices(slot, att) {
    const bone = this.bones[slot.bone];
    if (att.type === AttachmentType.REGION) {
      const hw = att.width / 2 * att.scaleX, hh = att.height / 2 * att.scaleY;
      const c = Math.cos(att.rotation * DEG_RAD), s = Math.sin(att.rotation * DEG_RAD);
      const pts = [-hw, -hh, -hw, hh, hw, hh, hw, -hh], out = new Array(8);
      for (let i = 0; i < 8; i += 2) {
        const lx = pts[i] * c - pts[i + 1] * s + att.x, ly = pts[i] * s + pts[i + 1] * c + att.y;
        out[i] = lx * bone.a + ly * bone.b + bone.worldX;
        out[i + 1] = lx * bone.c + ly * bone.d + bone.worldY;
      }
      return out;
    }
    if (att.type !== AttachmentType.MESH && att.type !== AttachmentType.LINKED_MESH) return [];
    const geom = this.geometry(slot, att);
    if (!geom) return [];
    return this._vertexWorld(slot, att, geom);
  }

  /** World vertices of a vertex attachment `att` whose geometry is `geom` (weighted or not, with the slot's deform). */
  _vertexWorld(slot, att, geom) {
    const bone = this.bones[slot.bone];
    const useDeform = slot.deform.length > 0 && slot.deformFor === att.name && slot.deform.length === geom.deformLength();
    const count = geom.worldVerticesLength, out = new Array(count).fill(0);
    if (!geom.isWeighted()) {
      const v = geom.vertices;
      for (let i = 0; i + 1 < count && i + 1 < v.length; i += 2) {
        let vx = v[i], vy = v[i + 1];
        if (useDeform) { vx += slot.deform[i]; vy += slot.deform[i + 1]; }
        out[i] = vx * bone.a + vy * bone.b + bone.worldX;
        out[i + 1] = vx * bone.c + vy * bone.d + bone.worldY;
      }
      return out;
    }
    let b = 0, vi = 0, fi = 0;
    for (let w = 0; w < count; w += 2) {
      let wx = 0, wy = 0;
      const n = geom.bones[b++];
      for (let k = 0; k < n; k++) {
        const bn = this.bones[geom.bones[b++]];
        let vx = geom.vertices[vi], vy = geom.vertices[vi + 1];
        const weight = geom.vertices[vi + 2];
        if (useDeform) { vx += slot.deform[fi]; vy += slot.deform[fi + 1]; }
        wx += (vx * bn.a + vy * bn.b + bn.worldX) * weight;
        wy += (vx * bn.c + vy * bn.d + bn.worldY) * weight;
        vi += 3; fi += 2;
      }
      out[w] = wx; out[w + 1] = wy;
    }
    return out;
  }

  /** Axis-aligned bounds {x, y, width, height} of everything drawn (regions and meshes), or null when nothing is. */
  bounds() {
    let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
    for (const si of this.drawOrder) {
      const slot = this.slots[si];
      if (!this.bones[slot.bone].active) continue;
      const att = this.attachmentFor(slot);
      if (!att) continue;
      const v = this.worldVertices(slot, att);
      for (let i = 0; i + 1 < v.length; i += 2) { x0 = Math.min(x0, v[i]); x1 = Math.max(x1, v[i]); y0 = Math.min(y0, v[i + 1]); y1 = Math.max(y1, v[i + 1]); }
    }
    return x0 > x1 ? null : { x: x0, y: y0, width: x1 - x0, height: y1 - y0 };
  }

  // ---- hitboxes / hurtboxes ----

  /**
   * The bounding boxes the slots show right now, in world space (call after updateWorldTransform). With a prefix such as
   * "hit_", only boxes whose attachment or slot name starts with it (case-insensitive). Each is
   * {name, slot, kind, polygon: [x, y, ...]}; kind is "hit", "hurt", "push" (from the "hit_", "hurt_", "push_" name prefix,
   * attachment first, then slot) or "" for a box without one.
   */
  getBoxes(prefix = "") {
    const out = [], pre = prefix.toLowerCase();
    for (const slot of this.slots) {
      if (slot.attachment === "" || !this.bones[slot.bone].active) continue;
      const att = this.attachmentFor(slot);
      if (!att || att.type !== AttachmentType.BOUNDING_BOX) continue;
      const slotName = this.data.slots[slot.index].name;
      if (pre !== "" && !att.name.toLowerCase().startsWith(pre) && !slotName.toLowerCase().startsWith(pre)) continue;
      const polygon = this._vertexWorld(slot, att, att);
      if (polygon.length < 6) continue;
      out.push({ name: att.name, slot: slot.index, kind: boxKind(att.name) || boxKind(slotName), polygon });
    }
    return out;
  }
}

/** "hit", "hurt" or "push" from a name's prefix ("hit_", "hurt_", "push_", any case), or "". */
export function boxKind(name) {
  const n = name.toLowerCase();
  for (const k of ["hit", "hurt", "push"]) if (n.startsWith(k + "_")) return k;
  return "";
}

/** True when two polygons ([x, y, ...]) overlap or touch: the separating axis test (exact for convex polygons). */
export function overlaps(a, b) {
  if (a.length < 6 || b.length < 6) return false;
  const separated = (p) => {
    const n = p.length >> 1;
    for (let i = 0; i < n; i++) {
      const j = (i + 1) % n, ax = -(p[j * 2 + 1] - p[i * 2 + 1]), ay = p[j * 2] - p[i * 2];
      if (ax === 0 && ay === 0) continue;
      let amn = Infinity, amx = -Infinity, bmn = Infinity, bmx = -Infinity;
      for (let k = 0; k + 1 < a.length; k += 2) { const d = a[k] * ax + a[k + 1] * ay; amn = Math.min(amn, d); amx = Math.max(amx, d); }
      for (let k = 0; k + 1 < b.length; k += 2) { const d = b[k] * ax + b[k + 1] * ay; bmn = Math.min(bmn, d); bmx = Math.max(bmx, d); }
      if (amx < bmn || bmx < amn) return true;
    }
    return false;
  };
  return !separated(a) && !separated(b);
}

// ---------------------------------------------------------------- animation

export class FiredEvent {
  constructor() { this.eventIndex = -1; this.name = ""; this.time = 0; this.intValue = 0; this.floatValue = 0; this.stringValue = ""; this.volume = 1; this.balance = 0; }
}

function keyBefore(keys, time) {
  let i = -1;
  for (let k = 0; k < keys.length; k++) { if (keys[k].time <= time) i = k; else break; }
  return i;
}

function bezierValue(time, t0, v0, cx1, cy1, cx2, cy2, t1, v1) {
  if (time <= t0) return v0;
  if (time >= t1) return v1;
  let s = (time - t0) / (t1 - t0);
  for (let i = 0; i < 8; i++) {
    const u = 1 - s;
    const d = 3 * u * u * (cx1 - t0) + 6 * u * s * (cx2 - cx1) + 3 * s * s * (t1 - cx2);
    if (Math.abs(d) < 1e-9) break;
    const bx0 = u * u * u * t0 + 3 * u * u * s * cx1 + 3 * u * s * s * cx2 + s * s * s * t1;
    const ns = s - (bx0 - time) / d;
    if (ns < 0 || ns > 1) break;
    s = ns;
  }
  const u2 = 1 - s;
  const bxs = u2 * u2 * u2 * t0 + 3 * u2 * u2 * s * cx1 + 3 * u2 * s * s * cx2 + s * s * s * t1;
  if (Math.abs(bxs - time) > 1e-6) {
    let lo = 0, hi = 1;
    for (let i = 0; i < 50; i++) {
      s = (lo + hi) / 2;
      const uu = 1 - s;
      const bx = uu * uu * uu * t0 + 3 * uu * uu * s * cx1 + 3 * uu * s * s * cx2 + s * s * s * t1;
      if (bx < time) lo = s; else hi = s;
    }
  }
  const w = 1 - s;
  return w * w * w * v0 + 3 * w * w * s * cy1 + 3 * w * s * s * cy2 + s * s * s * v1;
}

function value(tl, vi, time) {
  const keys = tl.keys;
  if (keys.length === 0) return 0;
  const i = keyBefore(keys, time);
  if (i < 0) return keys[0].v[vi];
  const k0 = keys[i];
  if (i + 1 >= keys.length) return k0.v[vi];
  const k1 = keys[i + 1];
  if (k0.curve === CurveType.STEPPED) return k0.v[vi];
  if (k0.curve === CurveType.BEZIER && k0.bezier.length >= vi * 4 + 4) {
    const o = vi * 4;
    return bezierValue(time, k0.time, k0.v[vi], k0.bezier[o], k0.bezier[o + 1], k0.bezier[o + 2], k0.bezier[o + 3], k1.time, k1.v[vi]);
  }
  const span = k1.time - k0.time, t = span > 0 ? (time - k0.time) / span : 0;
  return k0.v[vi] + (k1.v[vi] - k0.v[vi]) * t;
}

function curvePercent(tl, i, time) {
  const k0 = tl.keys[i], k1 = tl.keys[i + 1];
  if (k0.curve === CurveType.STEPPED) return 0;
  const span = k1.time - k0.time;
  if (span <= 0) return 0;
  if (k0.curve === CurveType.BEZIER && k0.bezier.length >= 4) return bezierValue(time, k0.time, 0, k0.bezier[0], k0.bezier[1], k0.bezier[2], k0.bezier[3], k1.time, 1);
  return (time - k0.time) / span;
}

function applyRotate(tl, sk, time, alpha, blend) {
  const bone = sk.bones[tl.target];
  if (!bone.active) return;
  const bd = sk.data.bones[tl.target];
  if (time < tl.keys[0].time) {
    if (blend === MixBlend.SETUP) bone.rotation = bd.rotation;
    else if (blend === MixBlend.FIRST) bone.rotation += (bd.rotation - bone.rotation) * alpha;
    return;
  }
  let r = value(tl, 0, time);
  switch (blend) {
    case MixBlend.SETUP: bone.rotation = bd.rotation + r * alpha; break;
    case MixBlend.FIRST: case MixBlend.REPLACE: r += bd.rotation - bone.rotation; bone.rotation += r * alpha; break;
    case MixBlend.ADD: bone.rotation += r * alpha; break;
  }
}

/** Translate and shear are additive offsets from the setup pose. */
function offsetValue(cur, setup, v, alpha, blend, before) {
  if (before) { if (blend === MixBlend.SETUP) return setup; if (blend === MixBlend.FIRST) return cur + (setup - cur) * alpha; return cur; }
  switch (blend) {
    case MixBlend.SETUP: return setup + v * alpha;
    case MixBlend.FIRST: case MixBlend.REPLACE: return cur + (setup + v - cur) * alpha;
    default: return cur + v * alpha;
  }
}

/** Scale is multiplicative relative to the setup pose. */
function scaleValue(cur, setup, v, alpha, blend, before) {
  if (before) { if (blend === MixBlend.SETUP) return setup; if (blend === MixBlend.FIRST) return cur + (setup - cur) * alpha; return cur; }
  const x = v * setup;
  if (alpha === 1) return blend === MixBlend.ADD ? cur + x - setup : x;
  switch (blend) {
    case MixBlend.SETUP: return setup + (x - setup) * alpha;
    case MixBlend.FIRST: case MixBlend.REPLACE: return cur + (x - cur) * alpha;
    default: return cur + (x - setup) * alpha;
  }
}

function applyBone(tl, sk, time, alpha, blend) {
  const b = sk.bones[tl.target];
  if (!b.active) return;
  const d = sk.data.bones[tl.target], T = TimelineType;
  const before = time < tl.keys[0].time;
  const v = (i, def) => (before ? def : value(tl, i, time));
  switch (tl.type) {
    case T.ROTATE: applyRotate(tl, sk, time, alpha, blend); break;
    case T.TRANSLATE: b.x = offsetValue(b.x, d.x, v(0, 0), alpha, blend, before); b.y = offsetValue(b.y, d.y, v(1, 0), alpha, blend, before); break;
    case T.TRANSLATE_X: b.x = offsetValue(b.x, d.x, v(0, 0), alpha, blend, before); break;
    case T.TRANSLATE_Y: b.y = offsetValue(b.y, d.y, v(0, 0), alpha, blend, before); break;
    case T.SCALE: b.scaleX = scaleValue(b.scaleX, d.scaleX, v(0, 1), alpha, blend, before); b.scaleY = scaleValue(b.scaleY, d.scaleY, v(1, 1), alpha, blend, before); break;
    case T.SCALE_X: b.scaleX = scaleValue(b.scaleX, d.scaleX, v(0, 1), alpha, blend, before); break;
    case T.SCALE_Y: b.scaleY = scaleValue(b.scaleY, d.scaleY, v(0, 1), alpha, blend, before); break;
    case T.SHEAR: b.shearX = offsetValue(b.shearX, d.shearX, v(0, 0), alpha, blend, before); b.shearY = offsetValue(b.shearY, d.shearY, v(1, 0), alpha, blend, before); break;
    case T.SHEAR_X: b.shearX = offsetValue(b.shearX, d.shearX, v(0, 0), alpha, blend, before); break;
    case T.SHEAR_Y: b.shearY = offsetValue(b.shearY, d.shearY, v(0, 0), alpha, blend, before); break;
    case T.INHERIT:
      if (before) { if (blend === MixBlend.SETUP || blend === MixBlend.FIRST) b.inherit = d.inherit; }
      else b.inherit = tl.keys[keyBefore(tl.keys, time)].intValue;
      break;
  }
}

function mixColor(c, setup, v, alpha, blend, rgbOnly) {
  const out = c.copy();
  if (alpha === 1) { out.r = v.r; out.g = v.g; out.b = v.b; if (!rgbOnly) out.a = v.a; return out; }
  if (blend === MixBlend.SETUP) { out.r = setup.r; out.g = setup.g; out.b = setup.b; if (!rgbOnly) out.a = setup.a; }
  out.r += (v.r - out.r) * alpha; out.g += (v.g - out.g) * alpha; out.b += (v.b - out.b) * alpha;
  if (!rgbOnly) out.a += (v.a - out.a) * alpha;
  return out;
}

function applySlot(tl, sk, time, alpha, blend) {
  const s = sk.slots[tl.target];
  if (!sk.bones[s.bone].active) return;
  const sd = sk.data.slots[tl.target], T = TimelineType;
  const before = time < tl.keys[0].time;
  if (tl.type === T.ATTACHMENT) {
    if (before) { if (blend === MixBlend.SETUP || blend === MixBlend.FIRST) s.attachment = sd.attachment; return; }
    const n = tl.keys[keyBefore(tl.keys, time)].sval;
    if (s.attachment !== n) { s.attachment = n; s.deform = []; s.deformFor = ""; }
    return;
  }
  if (before) {
    if (blend === MixBlend.SETUP) { s.color = sd.color.copy(); s.dark = sd.dark.copy(); }
    else if (blend === MixBlend.FIRST) { s.color = mixColor(s.color, sd.color, sd.color, alpha, blend, false); s.dark = mixColor(s.dark, sd.dark, sd.dark, alpha, blend, true); }
    return;
  }
  if (tl.type === T.ALPHA) {
    const a = value(tl, 0, time);
    if (alpha === 1) s.color.a = a;
    else { if (blend === MixBlend.SETUP) s.color.a = sd.color.a; s.color.a += (a - s.color.a) * alpha; }
    return;
  }
  const hasAlpha = tl.type === T.RGBA || tl.type === T.RGBA2;
  const light = new Color(value(tl, 0, time), value(tl, 1, time), value(tl, 2, time), hasAlpha ? value(tl, 3, time) : s.color.a);
  s.color = mixColor(s.color, sd.color, light, alpha, blend, !hasAlpha);
  if (tl.type === T.RGBA2 || tl.type === T.RGB2) {
    const o = hasAlpha ? 4 : 3;
    s.dark = mixColor(s.dark, sd.dark, new Color(value(tl, o, time), value(tl, o + 1, time), value(tl, o + 2, time), 1), alpha, blend, true);
  }
}

function applyDeform(tl, sk, time, alpha, blend) {
  const s = sk.slots[tl.target];
  if (!sk.bones[s.bone].active) return;
  const cur = sk.attachmentFor(s);
  if (!cur) return;
  let match = cur.name === tl.attachment;
  if (!match && cur.type === AttachmentType.LINKED_MESH && cur.inheritTimelines) match = cur.parentMesh === tl.attachment;
  if (!match) return;
  const geom = sk.geometry(s, cur);
  if (!geom) return;
  const n = geom.deformLength();
  if (s.deformFor !== cur.name) { s.deform = []; s.deformFor = cur.name; }
  if (s.deform.length !== n) s.deform = new Array(n).fill(0);
  const target = new Array(n).fill(0);
  if (time >= tl.keys[0].time) {
    const i = keyBefore(tl.keys, time);
    if (i + 1 >= tl.keys.length) { const kd = tl.keys[i].deform; for (let j = 0; j < n; j++) target[j] = j < kd.length ? kd[j] : 0; }
    else {
      const p = curvePercent(tl, i, time), ka = tl.keys[i].deform, kb = tl.keys[i + 1].deform;
      for (let j = 0; j < n; j++) { const av = j < ka.length ? ka[j] : 0, bv = j < kb.length ? kb[j] : 0; target[j] = av + (bv - av) * p; }
    }
  } else if (blend !== MixBlend.SETUP && blend !== MixBlend.FIRST) return;
  for (let j = 0; j < n; j++) {
    if (blend === MixBlend.SETUP) s.deform[j] = target[j] * alpha;
    else if (blend === MixBlend.ADD) s.deform[j] += target[j] * alpha;
    else s.deform[j] += (target[j] - s.deform[j]) * alpha;
  }
}

function applySequence(tl, sk, time, blend) {
  const s = sk.slots[tl.target];
  if (!sk.bones[s.bone].active) return;
  const att = sk.attachmentFor(s);
  if (!att || att.seqCount <= 0) return;
  if (time < tl.keys[0].time) { if (blend === MixBlend.SETUP || blend === MixBlend.FIRST) s.sequenceIndex = -1; return; }
  const k = tl.keys[keyBefore(tl.keys, time)], count = att.seqCount, mode = k.sval;
  let index = k.intValue;
  if (mode !== "hold" && mode !== "" && k.v[0] > 0) {
    index += Math.trunc((time - k.time) / k.v[0] + 0.0001);
    const n = count * 2 - 2;
    switch (mode) {
      case "once": index = Math.min(count - 1, index); break;
      case "loop": index = index % count; break;
      case "pingpong": index = n === 0 ? 0 : index % n; if (index >= count) index = n - index; break;
      case "onceReverse": index = Math.max(count - 1 - index, 0); break;
      case "loopReverse": index = count - 1 - (index % count); break;
      case "pingpongReverse": index = n === 0 ? 0 : (index + count - 1) % n; if (index >= count) index = n - index; break;
    }
  }
  s.sequenceIndex = Math.max(0, Math.min(count - 1, index));
}

function applyDrawOrder(tl, sk, time, blend) {
  const reset = () => { for (let i = 0; i < sk.drawOrder.length; i++) sk.drawOrder[i] = i; };
  if (time < tl.keys[0].time) { if (blend === MixBlend.SETUP || blend === MixBlend.FIRST) reset(); return; }
  const k = tl.keys[keyBefore(tl.keys, time)];
  if (!k.drawOrder || k.drawOrder.length !== sk.drawOrder.length) reset();
  else sk.drawOrder = k.drawOrder.slice();
}

function fireEvents(tl, data, lastTime, time, out) {
  for (const k of tl.keys) {
    if (!(k.time > lastTime && k.time <= time)) continue;
    const e = new FiredEvent();
    e.eventIndex = data.findEvent(k.sval); e.name = k.sval; e.time = k.time; e.intValue = k.intValue; e.floatValue = k.v[0]; e.volume = k.volume; e.balance = k.balance;
    if (e.eventIndex >= 0) {
      const ed = data.events[e.eventIndex];
      if (!k.flag1) e.intValue = ed.intValue;
      if (!k.flag2) e.floatValue = ed.floatValue;
      e.stringValue = k.flag3 ? k.sval2 : ed.stringValue;
    }
    out.push(e);
  }
}

function mixValue(cur, setup, target, before, alpha, blend) {
  if (before) { if (blend === MixBlend.SETUP) return setup; if (blend === MixBlend.FIRST) return cur + (setup - cur) * alpha; return cur; }
  return blend === MixBlend.SETUP ? setup + (target - setup) * alpha : cur + (target - cur) * alpha;
}

function applyConstraint(tl, sk, time, alpha, blend) {
  const before = time < tl.keys[0].time;
  const v = (i) => (before ? 0 : value(tl, i, time));
  if (tl.type === TimelineType.IK) {
    if (tl.target >= sk.ik.length) return;
    const c = sk.ik[tl.target], d = sk.data.ik[tl.target];
    c.mix = mixValue(c.mix, d.mix, v(0), before, alpha, blend);
    c.softness = mixValue(c.softness, d.softness, v(1), before, alpha, blend);
    if (before) { if (blend === MixBlend.SETUP || blend === MixBlend.FIRST) { c.bendDirection = d.bendDirection; c.compress = d.compress; c.stretch = d.stretch; } }
    else { const k = tl.keys[keyBefore(tl.keys, time)]; c.bendDirection = k.flag1 ? 1 : -1; c.compress = k.flag2; c.stretch = k.flag3; }
  } else if (tl.type === TimelineType.TRANSFORM) {
    if (tl.target >= sk.transforms.length) return;
    const c = sk.transforms[tl.target], d = sk.data.transforms[tl.target];
    c.mixRotate = mixValue(c.mixRotate, d.mixRotate, v(0), before, alpha, blend);
    c.mixX = mixValue(c.mixX, d.mixX, v(1), before, alpha, blend);
    c.mixY = mixValue(c.mixY, d.mixY, v(2), before, alpha, blend);
    c.mixScaleX = mixValue(c.mixScaleX, d.mixScaleX, v(3), before, alpha, blend);
    c.mixScaleY = mixValue(c.mixScaleY, d.mixScaleY, v(4), before, alpha, blend);
    c.mixShearY = mixValue(c.mixShearY, d.mixShearY, v(5), before, alpha, blend);
  }
}

function applyPhysicsKeys(tl, sk, lastTime, time, alpha, blend) {
  const T = TimelineType, all = tl.target < 0; // the row for all: the constraints that marked the property global
  if (tl.type === T.PHYSICS_RESET) {
    const hit = tl.keys.some((k) => (lastTime === time ? Math.abs(k.time - time) < 1e-4 : k.time > lastTime && k.time <= time));
    if (hit) sk.physics.forEach((c, i) => { if (all || i === tl.target) c.reset = true; });
    return;
  }
  const [name, field] = PHYSICS_PROPS[tl.type - T.PHYSICS_INERTIA];
  const before = time < tl.keys[0].time;
  let target = value(tl, 0, time);
  if (name === "mass") target = target > 1e-6 ? 1 / target : 1e6;
  for (let i = all ? 0 : tl.target; i < (all ? sk.physics.length : tl.target + 1); i++) {
    const c = sk.physics[i], d = sk.data.physics[i];
    if (!c || !c.active || d.global[name] !== all) continue;
    c[field] = mixValue(c[field], d[field], target, before, alpha, blend);
  }
}

/** A bone mask for applyAnimation and AnimationState.setTrackMask: an array with 1 for each named bone and, with `children`,
 *  every bone below it. Only those bones and the slots on them are animated; draw order and constraint keys are left out. */
export function boneMask(data, names, children = true) {
  const m = [];
  data.bones.forEach((b, i) => m.push(names.includes(b.name) || (children && b.parent >= 0 && m[b.parent]) ? 1 : 0));
  return m;
}

/** Applies an animation to the skeleton's local pose. Events the playhead passed are appended to `events` (may be null). */
export function applyAnimation(anim, sk, lastTime, time, loop, events, alpha, blend, mask = null) {
  const duration = anim.duration, T = TimelineType;
  if (loop && duration > 0) { time = time % duration; if (lastTime > 0) lastTime = lastTime % duration; }
  for (const tl of anim.timelines) {
    if (tl.keys.length === 0) continue;
    if (mask && tl.type !== T.EVENT) {
      const onSlot = tl.type >= T.ATTACHMENT && tl.type <= T.SEQUENCE;
      if (tl.type > T.SEQUENCE || !mask[onSlot ? sk.slots[tl.target].bone : tl.target]) continue;
    }
    switch (tl.type) {
      case T.EVENT:
        if (events) {
          if (lastTime > time) { fireEvents(tl, sk.data, lastTime, duration, events); fireEvents(tl, sk.data, -1, time, events); }
          else fireEvents(tl, sk.data, lastTime, time, events);
        }
        break;
      case T.ROTATE: case T.TRANSLATE: case T.TRANSLATE_X: case T.TRANSLATE_Y: case T.SCALE: case T.SCALE_X: case T.SCALE_Y:
      case T.SHEAR: case T.SHEAR_X: case T.SHEAR_Y: case T.INHERIT:
        if (tl.target >= 0 && tl.target < sk.bones.length) applyBone(tl, sk, time, alpha, blend);
        break;
      case T.ATTACHMENT: case T.RGBA: case T.RGB: case T.ALPHA: case T.RGBA2: case T.RGB2:
        if (tl.target >= 0 && tl.target < sk.slots.length) applySlot(tl, sk, time, alpha, blend);
        break;
      case T.DEFORM: if (tl.target >= 0 && tl.target < sk.slots.length) applyDeform(tl, sk, time, alpha, blend); break;
      case T.SEQUENCE: if (tl.target >= 0 && tl.target < sk.slots.length) applySequence(tl, sk, time, blend); break;
      case T.DRAW_ORDER: if (alpha >= 0.5 || blend === MixBlend.SETUP) applyDrawOrder(tl, sk, time, blend); break;
      case T.IK: case T.TRANSFORM: applyConstraint(tl, sk, time, alpha, blend); break;
      default: applyPhysicsKeys(tl, sk, lastTime, time, alpha, blend);
    }
  }
}

// ---------------------------------------------------------------- animation state

export class TrackEntry {
  constructor() {
    this.animation = -1; this.loop = true; this.trackTime = 0; this.lastTime = -1; this.timeScale = 1; this.alpha = 1;
    this.mixTime = 0; this.mixDuration = 0; this.delay = 0; this.animationStart = 0; this.animationEnd = 0; this.from = null; this.next = null;
    this.blend = []; this.blendValue = 0; // a 1D blend: [{animation, at}] sorted by `at`; see AnimationState.setBlend
    this._mixTurns = []; this._blendTurns = []; this._blendPair = -1; this._started = false;
  }
}

/** Everything an animation can change on a skeleton, for mixing whole poses. */
class SkeletonPose {
  constructor() { this.bones = []; this.slots = []; this.drawOrder = []; this.ik = []; this.transforms = []; this.physics = []; }

  save(sk) {
    const B = this.bones;
    let o = 0;
    for (const b of sk.bones) { B[o++] = b.x; B[o++] = b.y; B[o++] = b.rotation; B[o++] = b.scaleX; B[o++] = b.scaleY; B[o++] = b.shearX; B[o++] = b.shearY; B[o++] = b.inherit; }
    sk.slots.forEach((s, i) => {
      const p = this.slots[i] || (this.slots[i] = {}), c = s.color, d = s.dark;
      p.r = c.r; p.g = c.g; p.b = c.b; p.a = c.a; p.dr = d.r; p.dg = d.g; p.db = d.b;
      p.attachment = s.attachment; p.deform = s.deform.length > 0 ? s.deform.slice() : s.deform; p.deformFor = s.deformFor; p.sequenceIndex = s.sequenceIndex;
    });
    this.drawOrder = sk.drawOrder.slice();
    sk.ik.forEach((c, i) => { this.ik[i] = Object.assign(this.ik[i] || {}, c); });
    sk.transforms.forEach((c, i) => { this.transforms[i] = Object.assign(this.transforms[i] || {}, c); });
    sk.physics.forEach((c, i) => { this.physics[i] = Object.assign(this.physics[i] || {}, c); });
  }

  restore(sk) {
    const B = this.bones;
    let o = 0;
    for (const b of sk.bones) { b.x = B[o++]; b.y = B[o++]; b.rotation = B[o++]; b.scaleX = B[o++]; b.scaleY = B[o++]; b.shearX = B[o++]; b.shearY = B[o++]; b.inherit = B[o++]; }
    sk.slots.forEach((s, i) => {
      const p = this.slots[i];
      s.color = new Color(p.r, p.g, p.b, p.a); s.dark = new Color(p.dr, p.dg, p.db, s.dark.a);
      s.attachment = p.attachment; s.deform = p.deform.slice(); s.deformFor = p.deformFor; s.sequenceIndex = p.sequenceIndex;
    });
    sk.drawOrder = this.drawOrder.slice();
    sk.ik.forEach((c, i) => Object.assign(c, this.ik[i]));
    sk.transforms.forEach((c, i) => Object.assign(c, this.transforms[i]));
    sk.physics.forEach((c, i) => { const reset = c.reset || this.physics[i].reset; Object.assign(c, this.physics[i]); c.reset = reset; });
  }

  /** sk = this pose + (sk - this pose) * w. Rotations take the short way; `turns` remembers the way chosen at the start so
   *  it does not flip half way. Things that cannot be mixed (attachments, draw order) are sk's. */
  mixInto(sk, w, turns) {
    const B = this.bones, mix = (to, from) => from + (to - from) * w;
    let o = 0;
    for (let i = 0; i < sk.bones.length; i++, o += 8) {
      const b = sk.bones[i];
      b.x = mix(b.x, B[o]); b.y = mix(b.y, B[o + 1]);
      let turn = b.rotation - B[o + 2];
      const way = (turn - (turns[i] || 0)) / 360;
      turn -= Math.sign(way) * Math.round(Math.abs(way)) * 360;
      turns[i] = turn;
      b.rotation = B[o + 2] + turn * w;
      b.scaleX = mix(b.scaleX, B[o + 3]); b.scaleY = mix(b.scaleY, B[o + 4]); b.shearX = mix(b.shearX, B[o + 5]); b.shearY = mix(b.shearY, B[o + 6]);
    }
    for (let i = 0; i < sk.slots.length; i++) {
      const s = sk.slots[i], p = this.slots[i], c = s.color, d = s.dark;
      c.r = mix(c.r, p.r); c.g = mix(c.g, p.g); c.b = mix(c.b, p.b); c.a = mix(c.a, p.a);
      d.r = mix(d.r, p.dr); d.g = mix(d.g, p.dg); d.b = mix(d.b, p.db);
      if (s.attachment !== p.attachment) continue;
      const here = s.deform.length > 0, there = p.deform.length > 0;
      if (!here && !there) continue;
      if (here && there && (s.deform.length !== p.deform.length || s.deformFor !== p.deformFor)) continue;
      if (!here) { s.deform = new Array(p.deform.length).fill(0); s.deformFor = p.deformFor; } // no deform is a deform of zeros
      for (let k = 0; k < s.deform.length; k++) s.deform[k] = mix(s.deform[k], there ? p.deform[k] : 0);
    }
    const fields = (list, from, names) => list.forEach((c, i) => { for (const n of names) c[n] = mix(c[n], from[i][n]); });
    fields(sk.ik, this.ik, ["mix", "softness"]);
    fields(sk.transforms, this.transforms, ["mixRotate", "mixX", "mixY", "mixScaleX", "mixScaleY", "mixShearY"]);
    fields(sk.physics, this.physics, ["inertia", "strength", "damping", "massInverse", "wind", "gravity", "mix"]);
    sk.physics.forEach((c, i) => { c.reset = c.reset || this.physics[i].reset; });
  }
}

/** Track based playback with crossfades. Set onEvent = (track, FiredEvent) => {} to hear animation events. */
export class AnimationState {
  constructor(data) {
    this.data = data; this.timeScale = 1; this.defaultMix = 0.2; this.mixes = new Map(); this.tracks = []; this.onEvent = null;
    this.onComplete = null; // (track, entry) => {} when an animation reaches its end: once, or every pass when it loops
    this._options = []; this._base = new SkeletonPose(); this._mixed = new SkeletonPose(); this._start = new SkeletonPose(); this._low = new SkeletonPose();
  }

  setMix(fromName, toName, duration) { this.mixes.set(this.data.findAnimation(fromName) + ">" + this.data.findAnimation(toName), duration); }
  mixDuration(fromAnim, toAnim) { const k = fromAnim + ">" + toAnim; return this.mixes.has(k) ? this.mixes.get(k) : this.defaultMix; }

  setAnimationByName(track, name, loop) {
    const a = this.data.findAnimation(name);
    if (a < 0) throw new Error("Osteon2D: animation not found: " + name);
    return this.setAnimation(track, a, loop);
  }

  setAnimation(track, animation, loop) {
    while (this.tracks.length <= track) this.tracks.push(null);
    const e = new TrackEntry();
    e.animation = animation; e.loop = loop;
    if (animation >= 0) e.animationEnd = this.data.animations[animation].duration;
    let cur = this.tracks[track];
    if (cur) {
      e.mixDuration = this.mixDuration(cur.animation, animation);
      cur.next = null;
      while (cur.from && cur.mixTime <= 0 && cur.mixDuration > 0) cur = cur.from; // a crossfade that has not advanced does not show
      e.from = cur;
    }
    this.tracks[track] = e;
    return e;
  }

  addAnimationByName(track, name, loop, delay = 0) {
    const animation = this.data.findAnimation(name);
    if (animation < 0) throw new Error("Osteon2D: animation not found: " + name);
    if (this.tracks.length <= track || !this.tracks[track]) return this.setAnimation(track, animation, loop);
    let last = this.tracks[track];
    while (last.next) last = last.next;
    const e = new TrackEntry();
    e.animation = animation; e.loop = loop; e.animationEnd = this.data.animations[animation].duration;
    if (delay <= 0) delay = Math.max(0, last.animationEnd - last.animationStart + delay - this.mixDuration(last.animation, animation));
    e.delay = delay;
    last.next = e;
    return e;
  }

  /** Fades the track out over `mix` seconds, back to the pose of the tracks below it (the setup pose for track 0). */
  setEmpty(track, mix = this.defaultMix) {
    const e = this.setAnimation(track, -1, false);
    e.mixDuration = Math.max(0, mix);
    if (e.mixDuration <= 0) e.from = null;
    return e;
  }

  /** Plays a 1D blend: clips are [{animation: name or index, at}], for example idle at 0, walk at 1 and run at 3. The two clips
   *  around `value` are mixed and kept in step. Change the value with setBlendValue(entry, value). */
  setBlend(track, clips, value, loop = true) {
    const list = clips.map((c) => ({ animation: typeof c.animation === "string" ? this.data.findAnimation(c.animation) : c.animation, at: c.at }))
      .filter((c) => c.animation >= 0 && c.animation < this.data.animations.length).sort((x, y) => x.at - y.at);
    const e = this.setAnimation(track, list.length > 0 ? list[0].animation : -1, loop);
    e.blend = list; e.blendValue = value;
    e.animationEnd = this.entryDuration(e);
    return e;
  }

  /** Moves a blend to another value, keeping its place in the cycle. */
  setBlendValue(e, value) {
    if (e.blend.length === 0 || e.blendValue === value) return;
    const before = this.entryDuration(e);
    e.blendValue = value;
    const after = this.entryDuration(e);
    if (before > 0 && after > 0) { e.trackTime *= after / before; if (e.lastTime > 0) e.lastTime *= after / before; }
    e.animationEnd = after;
  }

  /** How long one pass of the entry lasts now, in seconds. */
  entryDuration(e) {
    const length = (i) => (i >= 0 && i < this.data.animations.length ? this.data.animations[i].duration : 0);
    if (e.blend.length === 0) return length(e.animation);
    const [a, b, w] = AnimationState._blendClips(e), da = length(e.blend[a].animation);
    return da + (length(e.blend[b].animation) - da) * w;
  }

  static _blendClips(e) { // [index, index, weight of the second]
    const n = e.blend.length;
    let b = 0;
    while (b < n && e.blend[b].at <= e.blendValue) b++;
    if (b === 0) return [0, 0, 0];
    if (b === n) return [n - 1, n - 1, 0];
    const span = e.blend[b].at - e.blend[b - 1].at;
    return [b - 1, b, span > 0 ? (e.blendValue - e.blend[b - 1].at) / span : 0];
  }

  _option(track) { while (this._options.length <= track) this._options.push({ additive: false, mask: null }); return this._options[track]; }
  /** An additive track adds its animations to the tracks below instead of replacing them (breathing, recoil). */
  setTrackAdditive(track, additive) { this._option(track).additive = additive; }
  /** Limits a track to some bones and the slots on them: setTrackMask(1, ["arm"]) animates the arm and everything below it.
   *  null means all bones. It stays when the track's animation changes. */
  setTrackMask(track, bones, children = true) { this._option(track).mask = bones && bones.length > 0 ? (typeof bones[0] === "string" ? boneMask(this.data, bones, children) : bones) : null; }

  clearTrack(track) { if (track < this.tracks.length) this.tracks[track] = null; }
  clearTracks() { this.tracks.length = 0; }

  update(delta) {
    delta *= this.timeScale;
    for (let i = 0; i < this.tracks.length; i++) {
      const t = this.tracks[i];
      if (!t) continue;
      // Every clip still fading out keeps its own speed; crossfades run in real time whatever the clips' speeds are.
      for (let e = t; e; e = e.from) {
        e.lastTime = e.trackTime;
        e.trackTime += delta * e.timeScale;
        if (!e.from) break;
        e.mixTime += delta;
        if (e.mixTime >= e.mixDuration) e.from = null;
      }
      const length = this.entryDuration(t);
      const ended = length > 0 ? (t.loop ? Math.floor(t.trackTime / length) > Math.floor(t.lastTime / length) : t.lastTime < length && t.trackTime >= length)
        : !t.loop && !t._started && t.animation >= 0;
      t._started = true;
      if (t.next) {
        const dur = t.animationEnd - t.animationStart;
        if (t.trackTime >= t.next.delay || (!t.loop && t.trackTime >= dur && t.next.delay <= t.trackTime)) {
          const n = t.next;
          n.from = t; n.mixDuration = this.mixDuration(t.animation, n.animation);
          t.next = null;
          this.tracks[i] = n;
        }
      }
      if (ended && this.onComplete) this.onComplete(i, t);
    }
  }

  _applyClip(t, animation, scale, sk, blend, mask, events) { // scale: this clip's seconds per second of the entry
    const a = this.data.animations[animation], dur = a.duration;
    const track = t.trackTime * scale, lastTrack = t.lastTime < 0 ? -1 : t.lastTime * scale;
    applyAnimation(a, sk, lastTrack < 0 ? -1 : (t.loop ? lastTrack : Math.min(lastTrack, dur)), t.loop ? track : Math.min(track, dur), t.loop, events, t.alpha, blend, mask);
  }

  _applyEntry(t, sk, blend, mask, events) {
    if (t.animation < 0 || t.animation >= this.data.animations.length) return;
    if (t.blend.length === 0) { this._applyClip(t, t.animation, 1, sk, blend, mask, events); return; }
    const [a, b, w] = AnimationState._blendClips(t), dur = this.entryDuration(t);
    const scaleOf = (i) => (dur > 0 ? this.data.animations[t.blend[i].animation].duration / dur : 1);
    if (a === b || w <= 0) { this._applyClip(t, t.blend[a].animation, scaleOf(a), sk, blend, mask, events); return; }
    if (t._blendPair !== a) { t._blendPair = a; t._blendTurns.length = 0; }
    this._start.save(sk);
    this._applyClip(t, t.blend[a].animation, scaleOf(a), sk, blend, mask, w < 0.5 ? events : null); // the stronger clip's events
    this._low.save(sk);
    this._start.restore(sk);
    this._applyClip(t, t.blend[b].animation, scaleOf(b), sk, blend, mask, w < 0.5 ? null : events);
    this._low.mixInto(sk, w, t._blendTurns);
  }

  apply(sk) {
    for (let ti = 0; ti < this.tracks.length; ti++) {
      const t = this.tracks[ti];
      if (!t) continue;
      const o = this._options[ti], mask = o ? o.mask : null, events = [];
      const blend = o && o.additive ? MixBlend.ADD : ti === 0 ? MixBlend.FIRST : MixBlend.REPLACE;
      if (!t.from) this._applyEntry(t, sk, blend, mask, events);
      else {
        // A crossfade mixes whole poses, each clip applied on its own to the pose below the track. So a bone that only the
        // old clip moves glides back, and a crossfade that is cut short goes on from the pose it had reached.
        const chain = [];
        for (let e = t; e; e = e.from) chain.push(e);
        this._base.save(sk);
        for (let i = chain.length - 1; i >= 0; i--) {
          const e = chain[i], oldest = i === chain.length - 1;
          if (!oldest) { this._mixed.save(sk); this._base.restore(sk); }
          this._applyEntry(e, sk, blend, mask, i === 0 ? events : null);
          if (!oldest) this._mixed.mixInto(sk, e.mixDuration > 0 ? Math.min(1, e.mixTime / e.mixDuration) : 1, e._mixTurns);
        }
      }
      if (this.onEvent) for (const ev of events) this.onEvent(ti, ev);
    }
  }
}

// ---------------------------------------------------------------- state machine

/** A state machine made in Osteon2D (<name>.states.json next to the exported skeleton). */
export class StateMachine {
  constructor() { this.parameters = []; this.states = []; this.transitions = []; this.entry = ""; }

  static fromJson(json) {
    const j = typeof json === "string" ? JSON.parse(json) : json, m = new StateMachine();
    if (!isObj(j) || !Array.isArray(j.states)) throw new Error("Osteon2D: not a state machine");
    if (int(j, "osteonStateMachine", 1) > 1) throw new Error("Osteon2D: this state machine was made by a newer Osteon2D; update the runtime");
    m.entry = str(j, "entry", "");
    for (const p of j.parameters || []) m.parameters.push({ name: str(p, "name", ""), type: str(p, "type", "bool"), def: str(p, "type", "") === "trigger" ? 0 : typeof p.default === "boolean" ? +p.default : num(p, "default", 0) });
    for (const s of j.states)
      m.states.push({ name: str(s, "name", ""), animation: str(s, "animation", ""), loop: bool(s, "loop", true), speed: num(s, "speed", 1), blendParameter: str(s, "blendParameter", ""),
        blend: (s.blend || []).map((c) => ({ animation: str(c, "animation", ""), at: num(c, "at", 0) })) });
    for (const t of j.transitions || [])
      m.transitions.push({ anyState: bool(t, "anyState", false), from: str(t, "from", ""), to: str(t, "to", ""), hasExitTime: "exitTime" in t, exitTime: num(t, "exitTime", 1), mix: num(t, "mix", 0.2),
        interruptible: bool(t, "interruptible", false), conditions: (t.conditions || []).map((c) => ({ param: str(c, "param", ""), op: str(c, "op", "true"), value: num(c, "value", 0) })) });
    return m;
  }

  findState(name) { return this.states.findIndex((s) => s.name === name); }
}

/**
 * Plays a StateMachine on track 0 of an AnimationState:
 *   const runner = new StateMachineRunner(StateMachine.fromJson(text));
 *   runner.setFloat("speed", 1); runner.setTrigger("jump");
 *   runner.update(dt, state);       // instead of state.update(dt)
 * onEnter(name) and onExit(name) are called when the state changes.
 */
export class StateMachineRunner {
  constructor(machine) { this.machine = machine; this.onEnter = null; this.onExit = null; this.reset(); }

  /** Parameter defaults, triggers unset, and back to the entry state on the next update. */
  reset() { this._values = new Map(); this.currentState = ""; this.previousState = ""; this._transition = null; this._phase = 0; this._prevPhase = -1; this._started = false; }

  setBool(name, v) { this._values.set(name, v ? 1 : 0); }
  setFloat(name, v) { this._values.set(name, v); }
  setInt(name, v) { this._values.set(name, v); }
  setTrigger(name) { this._values.set(name, 1); }
  resetTrigger(name) { this._values.set(name, 0); }
  /** The current value (the parameter's default if it was never set; 0 for unknown names). */
  value(name) {
    if (this._values.has(name)) return this._values.get(name);
    const p = this.machine.parameters.find((x) => x.name === name);
    return p ? p.def : 0;
  }
  /** 0..1 through the crossfade, or -1 when none is running. */
  transitionProgress(state) { const e = state.tracks[0]; return this._transition && e && e.from && e.mixDuration > 0 ? Math.min(1, e.mixTime / e.mixDuration) : -1; }

  _passes(t) {
    const whole = (v) => Math.sign(v) * Math.round(Math.abs(v));
    for (const c of t.conditions) {
      const v = this.value(c.param);
      let ok = false;
      switch (c.op) {
        case "true": case "triggered": ok = v !== 0; break;
        case "false": ok = v === 0; break;
        case ">": ok = v > c.value; break;
        case "<": ok = v < c.value; break;
        case "==": ok = whole(v) === whole(c.value); break;
        case "!=": ok = whole(v) !== whole(c.value); break;
      }
      if (!ok) return false;
    }
    return true;
  }

  _exitReached(t, s) {
    if (this._phase < 0) return true;
    if (this._phase < t.exitTime) return false;
    return !s.loop || Math.floor(this._phase - t.exitTime) > Math.floor(this._prevPhase - t.exitTime);
  }

  _enter(index, transition, state) {
    const s = this.machine.states[index];
    const e = s.blend.length > 0 ? state.setBlend(0, s.blend, this.value(s.blendParameter), s.loop) : state.setAnimation(0, state.data.findAnimation(s.animation), s.loop);
    e.timeScale = s.speed;
    e.mixDuration = transition ? Math.max(0, transition.mix) : 0;
    if (e.mixDuration <= 0) e.from = null;
    this._transition = e.from ? transition : null;
    this.previousState = this.currentState;
    this.currentState = s.name;
    this._phase = 0; this._prevPhase = -1e-6;
    if (this.previousState !== "" && this.onExit) this.onExit(this.previousState);
    if (this.onEnter) this.onEnter(this.currentState);
  }

  /** Advances `state` by `delta` seconds, then takes at most one transition whose conditions pass. */
  update(delta, state) {
    const m = this.machine;
    let cur = m.findState(this.currentState);
    if (!this._started || cur < 0 || !state.tracks[0]) {
      if (!this._started || cur < 0) cur = m.states.length > 0 ? Math.max(0, m.findState(m.entry)) : -1;
      if (cur < 0) return;
      this._enter(cur, null, state);
      this._started = true;
    } else {
      const s = m.states[cur];
      if (s.blend.length > 0) state.setBlendValue(state.tracks[0], this.value(s.blendParameter));
      this._prevPhase = Math.max(0, this._phase);
    }
    state.update(delta);
    const e = state.tracks[0];
    if (!e) return; // a callback cleared the track
    const length = state.entryDuration(e);
    this._phase = length > 0 ? e.trackTime / length : -1;
    if (!e.from) this._transition = null;
    if (this._transition && !this._transition.interruptible) return; // the crossfade finishes first
    const s = m.states[cur];
    for (const any of [true, false]) // Any State transitions first, then the current state's, each in list order
      for (const t of m.transitions) {
        if (t.anyState !== any || (!any && t.from !== this.currentState)) continue;
        const to = m.findState(t.to);
        if (to < 0 || (any && to === cur)) continue;
        if (t.hasExitTime && !this._exitReached(t, s)) continue;
        if (!this._passes(t)) continue;
        for (const c of t.conditions) if (c.op === "triggered") this._values.set(c.param, 0); // used up by the transition it fires
        this._enter(to, t, state);
        return;
      }
  }
}

// ---------------------------------------------------------------- root motion

/**
 * Root motion: lets a walk or run that moves forward play in place while the game moves the object instead.
 * It reads the travel of one bone (its translate keys) from the exported animation, so it works for any animation.
 *   const rm = new RootMotion(state, skeleton, "hips", { x: true, y: false });
 *   // each frame: state.update(dt); skeleton.setToSetupPose(); state.apply(skeleton);
 *   const d = rm.update();               // before skeleton.updateWorldTransform()
 *   skeleton.updateWorldTransform();
 *   player.x += d.x; player.y += d.y;    // skeleton units, y up (multiply by your own scale)
 * Options: x, y (axes, default x only), track (default 0), mode: "linear" (default: only the steady travel moves the
 * object, the bob and the push of each step stay in the pose) or "all" (all of the bone's motion on those axes).
 * A null bone name picks, per animation, the first child of the root whose translate keys move (else the root).
 */
export class RootMotion {
  constructor(state, skeleton, boneName = null, options = {}) {
    this.state = state; this.skeleton = skeleton; this.data = state.data;
    this.x = options.x !== undefined ? !!options.x : true;
    this.y = options.y !== undefined ? !!options.y : false;
    this.track = options.track !== undefined ? options.track : 0;
    this.mode = options.mode === "all" ? "all" : "linear";
    this.boneName = boneName;
    this.fixedBone = -1;
    if (boneName != null) {
      this.fixedBone = this.data.findBone(boneName);
      if (this.fixedBone < 0) throw new Error("Osteon2D: bone not found: " + boneName);
    }
    this.delta = { x: 0, y: 0 };      // last update, in the bone's parent space
    this.worldDelta = { x: 0, y: 0 }; // last update, in skeleton units
    this.pending = { x: 0, y: 0 };    // summed since the last take()
    this._seen = []; // {entry, animation, pos} of the last update
  }

  /** The bone used for animation `anim` (an index or a name), or -1. */
  boneFor(anim) {
    if (this.fixedBone >= 0) return this.fixedBone;
    const a = typeof anim === "string" ? this.data.animations[this.data.findAnimation(anim)] : this.data.animations[anim];
    return a ? RootMotion.defaultBone(this.data, a) : -1;
  }

  static defaultBone(data, anim) {
    const moves = (bone) => anim.timelines.some((tl) => tl.target === bone && tl.keys.length > 0 &&
      (tl.type === TimelineType.TRANSLATE || tl.type === TimelineType.TRANSLATE_X || tl.type === TimelineType.TRANSLATE_Y) &&
      tl.keys.some((k) => Math.abs(k.v[0] - tl.keys[0].v[0]) > 1e-3 || Math.abs(k.v[1] - tl.keys[0].v[1]) > 1e-3));
    for (let i = 1; i < data.bones.length; i++) if (data.bones[i].parent === 0 && moves(i)) return i;
    return data.bones.length > 0 && moves(0) ? 0 : -1;
  }

  /** The bone's translate offset at `t` minus the one at 0: [x, y], in its parent's space. */
  static travel(anim, bone, t) {
    const out = [0, 0];
    for (let axis = 0; axis < 2; axis++) {
      let src = null, vi = 0;
      for (const tl of anim.timelines) {
        if (tl.target !== bone || tl.keys.length === 0) continue;
        if (tl.type === TimelineType.TRANSLATE) { src = tl; vi = axis; }
        else if (tl.type === (axis === 0 ? TimelineType.TRANSLATE_X : TimelineType.TRANSLATE_Y)) { src = tl; vi = 0; }
      }
      if (src) out[axis] = value(src, vi, t) - value(src, vi, 0);
    }
    return out;
  }

  /** Travel over one loop of an animation (name or index): { x, y }, with the axes this helper uses. */
  distance(anim) {
    const ai = typeof anim === "string" ? this.data.findAnimation(anim) : anim;
    const a = this.data.animations[ai], bone = this.boneFor(ai);
    if (!a || bone < 0) return { x: 0, y: 0 };
    const d = RootMotion.travel(a, bone, a.duration);
    return { x: this.x ? d[0] : 0, y: this.y ? d[1] : 0 };
  }

  /** Units per second over one loop. */
  speed(anim) {
    const ai = typeof anim === "string" ? this.data.findAnimation(anim) : anim, a = this.data.animations[ai];
    if (!a || a.duration <= 0) return 0;
    const d = this.distance(ai);
    return Math.hypot(d.x, d.y) / a.duration;
  }

  // Where the bone has got to in one clip (loops played included), and the travel inside the current loop to cancel.
  _sample(animation, t, loop) {
    const a = this.data.animations[animation], bone = this.boneFor(animation), D = a.duration;
    if (bone < 0) return null;
    const dist = RootMotion.travel(a, bone, D);
    let loops = 0;
    if (loop && D > 0) { loops = Math.floor(t / D); t -= loops * D; } else t = Math.min(t, D);
    const inLoop = this.mode === "linear" ? (D > 0 ? [dist[0] * t / D, dist[1] * t / D] : [0, 0]) : RootMotion.travel(a, bone, t);
    return { bone, pos: [loops * dist[0] + inLoop[0], loops * dist[1] + inLoop[1]], inLoop };
  }

  // The clips that make up the track's pose now, with their shares: crossfades and blends play several.
  _parts() {
    const out = [], count = this.data.animations.length;
    let rest = 1;
    for (let e = this.state.tracks[this.track]; e && rest > 0; e = e.from) {
      const w = e.from ? (e.mixDuration > 0 ? Math.min(1, e.mixTime / e.mixDuration) : 1) : 1, share = rest * w * e.alpha;
      rest *= 1 - w;
      if (e.animation < 0 || e.animation >= count) continue;
      if (e.blend.length === 0) { out.push({ entry: e, animation: e.animation, time: e.trackTime, share }); continue; }
      const [a, b, bw] = AnimationState._blendClips(e), dur = this.state.entryDuration(e);
      for (const [i, part] of a === b ? [[a, 1]] : [[a, 1 - bw], [b, bw]]) {
        const animation = e.blend[i].animation;
        out.push({ entry: e, animation, time: dur > 0 ? e.trackTime * this.data.animations[animation].duration / dur : 0, share: share * part });
      }
    }
    return out;
  }

  /** Call after state.apply(skeleton), before skeleton.updateWorldTransform(). Keeps the bone in place on the chosen
   *  axes and returns how far it moved since the last call, in skeleton units: { x, y }. */
  update() {
    this.delta = { x: 0, y: 0 }; this.worldDelta = { x: 0, y: 0 };
    const seen = [];
    for (const p of this._parts()) {
      const s = this._sample(p.animation, p.time, p.entry.loop);
      if (!s) continue;
      const old = this._seen.find((o) => o.entry === p.entry && o.animation === p.animation);
      // A new animation starts from its own beginning; a clip that joins a running blend starts where it is.
      const from = old ? old.pos : this._seen.some((o) => o.entry === p.entry) ? s.pos : [0, 0];
      seen.push({ entry: p.entry, animation: p.animation, pos: s.pos });
      const dx = this.x ? (s.pos[0] - from[0]) * p.share : 0, dy = this.y ? (s.pos[1] - from[1]) * p.share : 0;
      const b = this.skeleton.bones[s.bone];
      if (this.x) b.x -= s.inLoop[0] * p.share;
      if (this.y) b.y -= s.inLoop[1] * p.share;
      const q = b.parent >= 0 ? this.skeleton.bones[b.parent] : null;
      const pa = q ? q.a : this.skeleton.scaleX, pb = q ? q.b : 0, pc = q ? q.c : 0, pd = q ? q.d : this.skeleton.scaleY;
      this.delta.x += dx; this.delta.y += dy;
      this.worldDelta.x += pa * dx + pb * dy; this.worldDelta.y += pc * dx + pd * dy;
    }
    this._seen = seen;
    this.pending.x += this.worldDelta.x; this.pending.y += this.worldDelta.y;
    return this.worldDelta;
  }

  /** The movement summed since the last take() (skeleton units), and starts the sum again. */
  take() { const p = this.pending; this.pending = { x: 0, y: 0 }; return p; }
}

// ---------------------------------------------------------------- ragdoll

const RAG_STEP = 1 / 60, RAG_MAX_STEPS = 5, RAG_REST = 0.5, RAG_LIMIT_RETURN = 6, RAG_MUSCLE = 60, RAG_GRAB = 120;
const ragWrap = (a) => a - 2 * Math.PI * Math.floor((a + Math.PI) / (2 * Math.PI));
const ragSnapAngle = (v) => Math.floor(v * 1024 + 0.381966) / 1024; // not 0.5: round numbers stay off the edge
const ragFine = (v, g) => Math.floor(v * g + 0.381966) / g;
const ragSnapArea = (v) => Math.floor(v * 4096 + 0.381966) / 4096;
const f32 = Math.fround; // the other runtimes keep settings as 32 bit numbers
const ragClamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
const ragHypot = (x, y) => Math.sqrt(x * x + y * y);

/** The ragdoll settings Osteon exports as <name>.ragdoll.json: body parts by bone name, their weights and joint limits. */
export class RagdollData {
  constructor() { this.gravity = 1000; this.airDrag = 0.1; this.jointDamping = 3; this.substeps = 8; this.bodies = []; }
  static fromJson(json) {
    const j = typeof json === "string" ? JSON.parse(json) : json;
    if (!j || !Array.isArray(j.bodies)) throw new Error("Osteon2D: this is not a ragdoll file");
    const r = new RagdollData(), num = (o, k, def) => f32(Number.isFinite(o[k]) ? o[k] : def);
    r.gravity = num(j, "gravity", r.gravity); r.airDrag = num(j, "airDrag", r.airDrag);
    r.jointDamping = num(j, "jointDamping", r.jointDamping); r.substeps = num(j, "substeps", r.substeps);
    for (const b of j.bodies) r.bodies.push({
      bone: b.bone, shape: b.shape || "capsule", x: num(b, "x", 0), y: num(b, "y", 0), rotation: num(b, "rotation", 0), length: num(b, "length", 50), width: num(b, "width", 20),
      mass: num(b, "mass", 1), friction: num(b, "friction", 0.2), bounce: num(b, "bounce", 0.05), strength: num(b, "strength", 0),
      limited: b.limited !== false, min: num(b, "min", -45), max: num(b, "max", 45),
    });
    return r;
  }
}

class RagdollPart {
  constructor(bone, set) {
    this.bone = bone; this.parent = -1; this.set = set;
    this.ref = 0; this.sign = 1; this.lo = 0; this.hi = 0; this.loose = false; this.im = 0; this.ii = 0;
    this.cx = 0; this.cy = 0; this.jx = 0; this.jy = 0; this.kx = 0; this.ky = 0; this.slackLo = 0; this.slackHi = 0;
    this.x = 0; this.y = 0; this.a = 0; this.vx = 0; this.vy = 0; this.va = 0; this.sx = 0; this.sy = 0; this.sa = 0;
    this.ox = 0; this.oy = 0; this.oa = 0; this.tx = 0; this.ty = 0; this.ta = 0;
    this.la = 1; this.lb = 0; this.lc = 0; this.ld = 1; this.bx = 0; this.by = 0; this.fa = 0; this.pull = 0; this.damp = 0;
  }
}

/**
 * Turns a posed skeleton into falling body parts and back. The same small solver as in the Osteon editor and every other
 * runtime: fixed steps, no physics engine, the same fall everywhere.
 *   const rag = new Ragdoll(data, RagdollData.fromJson(text)); rag.colliders.push({ type: "ground", x: 0, y: 0, nx: 0, ny: 1 });
 *   rag.start(skeleton);                       // the character goes limp
 *   every frame: skeleton.update(dt); skeleton.setToSetupPose(); state.apply(skeleton); rag.update(skeleton, dt); skeleton.updateWorldTransform();
 *   rag.getUp(0.4);                            // blend back into the animation
 * colliders (world space): {type: "ground", x, y, nx, ny}, {type: "box", x, y, w, h, angle}, {type: "circle", x, y, w: radius}.
 * collide(body, x, y, radius) may return [nx, ny, d]: the surface within radius of a point (nx * x + ny * y = d), or null.
 */
export class Ragdoll {
  constructor(data = null, settings = null) {
    this.colliders = []; this.collide = null;
    this.strength = -1;     // muscles of all parts: -1 as set for each part, else 0 limp .. 1 stiff
    this.gravityScale = 1;
    this.gravityX = 0; this.gravityY = -1; // which way is down, for a character that is turned
    this.parts = []; this._points = []; this._names = []; this._partOfBone = [];
    this._gravity = 0; this._air = 0; this._damping = 0; this._unit = 1; this._grid = 64; this._substeps = 8;
    this._on = false; this._whole = false; this._asleep = false; this._frozen = false;
    this._rest = 0; this._settle = 0; this._clock = 0; this._weight = 0; this._rate = 0; this._hold = -1; this._fade = 0; this._hitStrength = -1;
    this._scX = 1; this._scY = 1; this._offX = 0; this._offY = 0; this._lastStrength = -1; this._lastGravity = 1;
    this._grab = -1; this._grabX = 0; this._grabY = 0; this._grabTx = 0; this._grabTy = 0;
    if (data) this.configure(data, settings);
  }

  /** Takes new settings (stops a running ragdoll). */
  configure(data, s) {
    this.parts = []; this._points = []; this._on = false;
    this._gravity = s.gravity; this._air = Math.max(0, s.airDrag); this._damping = Math.max(0, s.jointDamping);
    this._substeps = ragClamp(Math.floor(s.substeps), 1, 32);
    const nb = data.bones.length;
    this._partOfBone = new Array(nb).fill(-1);
    this._names = data.bones.map((b) => b.name);
    for (let b = 0; b < nb; b++) {
      const set = s.bodies.find((v) => v.bone === data.bones[b].name);
      if (set) { this._partOfBone[b] = this.parts.length; this.parts.push(new RagdollPart(b, set)); }
    }
    const setup = new Skeleton(data);
    setup.updateWorldTransform(false);
    this._unit = 0;
    for (const p of this.parts) {
      for (let b = data.bones[p.bone].parent; b >= 0 && p.parent < 0; b = data.bones[b].parent) p.parent = this._partOfBone[b];
      const b = setup.bones[p.bone];
      if (p.parent >= 0) {
        const q = setup.bones[this.parts[p.parent].bone];
        p.ref = ragSnapAngle(ragWrap(Math.atan2(b.c, b.a) - Math.atan2(q.c, q.a)));
      }
      if (b.parent >= 0) {
        const q = setup.bones[b.parent];
        if (q.a * q.d - q.b * q.c < 0) p.sign = -1; // in a mirrored limb the angles count the other way
      }
      p.lo = ragSnapAngle(Math.min(p.set.min, p.set.max) * DEG_RAD);
      p.hi = ragSnapAngle(Math.max(p.set.min, p.set.max) * DEG_RAD);
      this._unit += Math.max(p.set.length, p.set.width) * Math.sqrt(Math.abs(b.a * b.d - b.b * b.c));
    }
    this._unit = Math.max(this._unit, 1e-3);
    // Start values are rounded, so languages that calculate with other precisions begin at the very same numbers.
    this._grid = Math.pow(2, 13 - Math.floor(Math.log2(this._unit)));
    this._unit = this._snap(this._unit);
    for (let b = 0; b < nb; b++) if (this._partOfBone[b] < 0 && data.bones[b].parent >= 0) this._partOfBone[b] = this._partOfBone[data.bones[b].parent];
  }

  // Mass, centre and round points of a part, from its settings and the bone's animated matrix.
  _shape(index) {
    const p = this.parts[index], s = p.set, cs = Math.cos(p.ta), sn = Math.sin(p.ta);
    const ma = cs * p.la + sn * p.lc, mb = cs * p.lb + sn * p.ld, mc = cs * p.lc - sn * p.la, md = cs * p.ld - sn * p.lb;
    const s2 = ragSnapArea(Math.abs(ma * md - mb * mc)), scale = Math.sqrt(s2);
    p.cx = this._snap(ma * s.x + mb * s.y); p.cy = this._snap(mc * s.x + md * s.y);
    p.tx = p.bx + cs * p.cx - sn * p.cy; p.ty = p.by + sn * p.cx + cs * p.cy;
    const len = Math.max(1e-3, Math.abs(s.length)), wid = Math.max(1e-3, Math.abs(s.width)), mass = Math.max(1e-3, s.mass);
    const inertia = s.shape === "circle" ? mass * wid * wid * s2 / 8 : mass * (len * len + wid * wid) * s2 / 12;
    p.im = p.loose ? 1 / mass : 0;
    p.ii = p.loose ? 1 / Math.max(inertia, 1e-9) : 0;
    const rc = Math.cos(s.rotation * DEG_RAD), rs = Math.sin(s.rotation * DEG_RAD);
    const add = (along, across, radius) => {
      const lx = rc * along - rs * across, ly = rs * along + rc * across;
      this._points.push({ part: index, x: this._snap(ma * lx + mb * ly), y: this._snap(mc * lx + md * ly), r: this._snap(radius * scale), planes: 0, nx: [0, 0], ny: [0, 0], d: [0, 0], slack: 0, fresh: true, hit: [false, false], cx: [0, 0], cy: [0, 0], vn: [0, 0] });
    };
    if (s.shape === "circle") add(0, 0, wid / 2);
    else if (s.shape === "box") { for (let k = 0; k < 9; k++) if (k !== 4) add((k % 3 - 1) * len / 2, (Math.floor(k / 3) - 1) * wid / 2, 0); }
    else {
      const r = Math.min(wid, len) / 2, half = len / 2 - r;
      const n = half < 1e-3 ? 1 : ragClamp(1 + Math.ceil(half / r - 1e-3), 2, 4);
      for (let k = 0; k < n; k++) add(n === 1 ? 0 : -half + 2 * half * k / (n - 1), 0, r);
    }
  }

  // Where the animation has every part. Physics constraints do not run: they follow the pose that is shown.
  _readPose(sk) {
    const shown = sk.overrides;
    sk.overrides = null;
    sk.updateWorldTransform(false);
    sk.overrides = shown;
    let moved = false;
    for (const p of this.parts) {
      const b = sk.bones[p.bone];
      p.la = b.a / this._scX; p.lb = b.b / this._scX; p.lc = b.c / this._scY; p.ld = b.d / this._scY;
      p.bx = (b.worldX - this._offX) / this._scX; p.by = (b.worldY - this._offY) / this._scY;
      const turn = ragWrap(Math.atan2(p.lc, p.la) - p.ta);
      p.ta += turn;
      if (Math.abs(turn) > 1e-3) moved = true;
      const cs = Math.cos(p.ta), sn = Math.sin(p.ta);
      p.tx = p.bx + cs * p.cx - sn * p.cy; p.ty = p.by + sn * p.cx + cs * p.cy;
    }
    if (moved) this.wake();
  }

  _joints() {
    for (const p of this.parts) {
      if (p.parent < 0) continue;
      const q = this.parts[p.parent], cs = Math.cos(q.ta), sn = Math.sin(q.ta), dx = p.bx - q.tx, dy = p.by - q.ty;
      p.jx = -p.cx; p.jy = -p.cy;
      p.kx = this._snap(cs * dx + sn * dy); p.ky = this._snap(cs * dy - sn * dx);
    }
  }

  _snap(v) { return Math.floor(v * this._grid + 0.381966) / this._grid; }

  _place(sk) {
    this._scX = Math.abs(sk.scaleX) > 1e-6 ? sk.scaleX : 1; this._scY = Math.abs(sk.scaleY) > 1e-6 ? sk.scaleY : 1;
    this._offX = sk.x; this._offY = sk.y;
  }

  // Reads the pose that is shown and makes it the state of every part that is not already simulated.
  _begin(sk) {
    this._place(sk);
    const go = this._on && !this._frozen && this._weight >= 1; // goes on where it is
    const shown = this.parts.map((p) => {
      const b = sk.bones[p.bone];
      return [(b.worldX - this._offX) / this._scX, (b.worldY - this._offY) / this._scY, Math.atan2(b.c / this._scY, b.a / this._scX)];
    });
    if (!this._on) for (const p of this.parts) p.loose = false;
    this._readPose(sk);
    this._points = [];
    for (let i = 0; i < this.parts.length; i++) {
      const p = this.parts[i];
      const near = (angle, parentAngle) => { // whole turns: the joint's angle starts inside its limits when it can
        const middle = p.set.limited ? (p.lo + p.hi) / 2 : 0;
        return parentAngle + p.ref + p.sign * (middle + ragWrap(p.sign * (angle - parentAngle - p.ref) - middle));
      };
      if (!go) p.ta = p.parent < 0 ? ragWrap(p.ta) : near(p.ta, this.parts[p.parent].ta);
      this._shape(i);
      if (go && p.loose) continue;
      p.a = ragSnapAngle(p.parent < 0 ? shown[i][2] : near(shown[i][2], this.parts[p.parent].a));
      const cs = Math.cos(p.a), sn = Math.sin(p.a);
      p.x = this._snap(shown[i][0] + cs * p.cx - sn * p.cy); p.y = this._snap(shown[i][1] + sn * p.cx + cs * p.cy);
      p.ox = p.x; p.oy = p.y; p.oa = p.a;
      p.vx = p.vy = p.va = 0;
      p.slackLo = p.slackHi = 0;
      if (p.parent >= 0 && p.set.limited) {
        const rel = p.sign * (p.a - this.parts[p.parent].a - p.ref);
        p.slackLo = Math.max(0, p.lo - rel); p.slackHi = Math.max(0, rel - p.hi);
      }
    }
    this._joints();
    if (!go) { this._clock = 0; this._whole = false; }
    this._on = true; this._frozen = false;
    this._hold = -1; this._rate = 0; this._weight = 1; this._hitStrength = -1;
    this.wake();
  }

  _loosen(index, vx, vy) {
    const p = this.parts[index];
    if (p.loose) return;
    p.loose = true;
    p.vx += vx; p.vy += vy;
    const wid = Math.max(1e-3, Math.abs(p.set.width)), len = Math.max(1e-3, Math.abs(p.set.length)), mass = Math.max(1e-3, p.set.mass);
    const s2 = ragSnapArea(Math.abs(p.la * p.ld - p.lb * p.lc));
    p.im = 1 / mass;
    p.ii = 1 / Math.max(p.set.shape === "circle" ? mass * wid * wid * s2 / 8 : mass * (len * len + wid * wid) * s2 / 12, 1e-9);
  }

  /** Lets the whole body go limp from the pose the skeleton shows, moving at (vx, vy) units per second. */
  start(sk, vx = 0, vy = 0) {
    if (this.parts.length === 0) return;
    this._begin(sk);
    for (let i = 0; i < this.parts.length; i++) this._loosen(i, f32(vx) / this._scX, f32(vy) / this._scY);
    this._whole = true;
  }

  /** Lets one part and everything below it go limp; the rest stays animated. Call it again for more parts. */
  startPart(sk, bone) {
    const i = this.bodyFor(bone);
    if (i < 0) return false;
    if (this._on && this._whole && !this._frozen && this._weight >= 1) return true;
    this._begin(sk);
    for (let k = i; k < this.parts.length; k++) if (k === i || (this.parts[k].parent >= 0 && this.parts[this.parts[k].parent].loose)) this._loosen(k, 0, 0);
    this._whole = this.parts.every((p) => p.loose);
    return true;
  }

  /** Hit reaction: knocks a part with a speed and lets the body above the hips spring back into the animation. While the whole
   *  body is limp it is only the knock. */
  hit(sk, bone, vx, vy, duration = 0.25, blend = 0.35, stiffness = 0.3) {
    const i = this.bodyFor(bone);
    if (i < 0) return false;
    const parts = this.parts;
    if (this._on && !this._frozen && this._hitStrength < 0 && this._weight >= 1 && parts[i].loose) { this.push(i, vx, vy); return true; }
    this._begin(sk);
    let top = i;
    while (parts[top].parent >= 0 && parts[parts[top].parent].parent >= 0) top = parts[top].parent;
    for (let k = 0; k < parts.length; k++) { const up = parts[k].parent; if (up >= 0 && (k === top || up === top || parts[up].loose)) this._loosen(k, 0, 0); }
    for (let k = 0; k < parts.length; k++) if (k === i || (parts[i].parent < 0 && parts[k].parent === i)) this.push(k, vx, vy);
    this._hold = Math.max(0, duration); this._fade = Math.max(0, blend); this._hitStrength = ragClamp(f32(stiffness), 0, 1);
    this._whole = false;
    return true;
  }

  /** Freezes the fallen pose and blends it into the animation. */
  getUp(duration = 0.4) {
    if (!this._on) return;
    const t = this._clock / RAG_STEP;
    for (const p of this.parts) {
      p.x = p.ox + (p.x - p.ox) * t; p.y = p.oy + (p.y - p.oy) * t; p.a = p.oa + (p.a - p.oa) * t;
      p.ox = p.x; p.oy = p.y; p.oa = p.a; p.vx = p.vy = p.va = 0;
    }
    this._clock = 0;
    this.release();
    this._frozen = true;
    this.stop(duration);
  }

  /** Blends into the animation while the simulation goes on (0: at once). */
  stop(duration = 0) {
    if (!this._on) return;
    this._hold = -1;
    if (duration > 0) this._rate = 1 / duration;
    else { this._on = false; this.release(); }
  }

  /** Changes a part's speed. */
  push(body, vx, vy) {
    const p = this.parts[body];
    if (!p || !p.loose) return;
    p.vx += f32(vx) / this._scX; p.vy += f32(vy) / this._scY;
    this.wake();
  }

  /** The same at a point (world space): the part also spins. */
  pushAt(body, px, py, vx, vy) {
    const p = this.parts[body];
    if (!p || !p.loose) return;
    const x = (px - this._offX) / this._scX, y = (py - this._offY) / this._scY, jx = f32(vx) / this._scX / p.im, jy = f32(vy) / this._scY / p.im;
    p.vx += jx * p.im; p.vy += jy * p.im;
    p.va += ((x - p.x) * jy - (y - p.y) * jx) * p.ii;
    this.wake();
  }

  /** Holds a part at a point (world space), like the mouse does; moveGrab() pulls it along, release() lets go. */
  grab(body, x, y) {
    const p = this.parts[body];
    if (!this._on || !p || !p.loose) return;
    const wx = (x - this._offX) / this._scX, wy = (y - this._offY) / this._scY, cs = Math.cos(p.a), sn = Math.sin(p.a), dx = wx - p.x, dy = wy - p.y;
    this._grab = body;
    this._grabX = this._snap(cs * dx + sn * dy); this._grabY = this._snap(cs * dy - sn * dx);
    this._grabTx = this._snap(wx); this._grabTy = this._snap(wy);
    this.wake();
  }
  moveGrab(x, y) {
    if (this._grab < 0) return;
    this._grabTx = this._snap((x - this._offX) / this._scX); this._grabTy = this._snap((y - this._offY) / this._scY);
    this.wake();
  }
  release() { this._grab = -1; this.wake(); }
  get grabbed() { return this._grab; }

  /** The character moved by (dx, dy) in the world: keeps the parts where they are. */
  translate(dx, dy) {
    const x = dx / this._scX, y = dy / this._scY;
    for (const p of this.parts) { p.x -= x; p.y -= y; p.ox -= x; p.oy -= y; }
    if (dx !== 0 || dy !== 0) this.wake();
  }
  /** Call it when solid things changed while the body lies still. */
  wake() { this._asleep = false; this._rest = this._settle = 0; }

  get active() { return this._on; }
  /** The whole body is loose, not only a part of it. */
  get full() { return this._on && this._whole; }
  /** Only limp: the animation shows nowhere, so it can wait. */
  get limp() {
    if (!this._on || !this._whole || this._frozen || this._rate > 0 || this._hold >= 0 || this._weight < 1 || this.strength > 0) return false;
    return this.strength >= 0 || !this.parts.some((p) => p.set.strength > 0);
  }
  /** Lies still (for half a second). */
  get resting() { return this._on && this._asleep; }
  get weight() { return this._weight; }
  get bodyCount() { return this.parts.length; }
  bodyBone(body) { return this.parts[body].bone; }
  bodyLoose(body) { return this.parts[body].loose; }
  /** The part of a bone (name or index), or of the nearest bone above it that has one; -1 for none. */
  bodyFor(bone) { const i = typeof bone === "string" ? this._names.indexOf(bone) : bone; return i >= 0 && i < this._partOfBone.length ? this._partOfBone[i] : -1; }
  /** {x, y, rotation}: centre and turn (degrees) of a part, world space. */
  bodyTransform(body) {
    const p = this.parts[body], t = this._clock / RAG_STEP, a = p.oa + (p.a - p.oa) * t;
    return { x: (p.ox + (p.x - p.ox) * t) * this._scX + this._offX, y: (p.oy + (p.y - p.oy) * t) * this._scY + this._offY, rotation: Math.atan2(Math.sin(a) * this._scY, Math.cos(a) * this._scX) / DEG_RAD };
  }
  /** The part at a point (world space), or -1. The one listed last wins where they overlap. */
  bodyAt(wx, wy, slop = 0) {
    const x = (wx - this._offX) / this._scX, y = (wy - this._offY) / this._scY;
    let best = -1, bestAway = slop;
    this.parts.forEach((p, i) => {
      const s = p.set, cs = Math.cos(p.a - p.ta), sn = Math.sin(p.a - p.ta), dx = x - p.x, dy = y - p.y;
      const ux = cs * dx + sn * dy, uy = cs * dy - sn * dx, det = p.la * p.ld - p.lb * p.lc;
      if (Math.abs(det) < 1e-12) return;
      const bx = (p.ld * ux - p.lb * uy) / det, by = (p.la * uy - p.lc * ux) / det, rc = Math.cos(s.rotation * DEG_RAD), rs = Math.sin(s.rotation * DEG_RAD);
      const px = Math.abs(rc * bx + rs * by), py = Math.abs(rc * by - rs * bx), len = Math.abs(s.length), wid = Math.abs(s.width);
      let away;
      if (s.shape === "circle") away = ragHypot(px, py) - wid / 2;
      else if (s.shape === "box") away = Math.max(px - len / 2, py - wid / 2);
      else { const r = Math.min(wid, len) / 2; away = ragHypot(Math.max(0, px - (len / 2 - r)), py) - r; }
      away = Math.max(0, away * Math.sqrt(Math.abs(det)));
      if (away <= bestAway) { bestAway = away; best = i; }
    });
    return best;
  }

  // ---- the solver ----

  _addPlane(pt, sep, nx, ny, d) {
    if (pt.planes < 2) { const k = pt.planes++; pt.nx[k] = nx; pt.ny[k] = ny; pt.d[k] = d; return; }
    // Two are enough (floor and wall): the farther one makes room.
    const p = this.parts[pt.part], cs = Math.cos(p.a), sn = Math.sin(p.a), x = p.x + cs * pt.x - sn * pt.y, y = p.y + sn * pt.x + cs * pt.y;
    const s0 = pt.nx[0] * x + pt.ny[0] * y - pt.d[0] - pt.r, s1 = pt.nx[1] * x + pt.ny[1] * y - pt.d[1] - pt.r, far = s0 > s1 ? 0 : 1;
    if (sep >= Math.max(s0, s1)) return;
    pt.nx[far] = nx; pt.ny[far] = ny; pt.d[far] = d;
  }

  // A line in world space near a point, taken into the simulation's space.
  _world(pt, x, y, reach, nx, ny, d) {
    let sx = nx * this._scX, sy = ny * this._scY, sd = d - nx * this._offX - ny * this._offY;
    const l = ragHypot(sx, sy);
    if (l < 1e-12) return;
    sx /= l; sy /= l; sd /= l;
    const sep = sx * x + sy * y - sd - pt.r;
    if (sep < reach) this._addPlane(pt, sep, sx, sy, sd);
  }

  // The surfaces near every point, once per step; the sub-steps work with these lines.
  _findPlanes() {
    const scX = this._scX, scY = this._scY, grow = Math.sqrt(Math.abs(scX * scY)), unit = this._unit;
    for (const pt of this._points) {
      pt.planes = 0;
      const p = this.parts[pt.part];
      if (!p.loose) continue;
      const cs = Math.cos(p.a), sn = Math.sin(p.a), rx = cs * pt.x - sn * pt.y, ry = sn * pt.x + cs * pt.y;
      const x = p.x + rx, y = p.y + ry, wx = x * scX + this._offX, wy = y * scY + this._offY;
      const speed = ragHypot(p.vx - p.va * ry, p.vy + p.va * rx) + Math.abs(this._gravity * f32(this.gravityScale)) * RAG_STEP;
      const reach = speed * RAG_STEP * 1.5 + 0.002 * unit;
      for (const c of this.colliders) {
        if (c.type === "circle") {
          const dx = wx - c.x, dy = wy - c.y, l = ragHypot(dx, dy);
          if (l > 1e-9) this._world(pt, x, y, reach, dx / l, dy / l, (dx * c.x + dy * c.y) / l + c.w);
        } else if (c.type === "box") {
          const turn = f32(c.angle || 0) * DEG_RAD, bc = Math.cos(turn), bs = Math.sin(turn), dx = wx - c.x, dy = wy - c.y;
          const lx = bc * dx + bs * dy, ly = bc * dy - bs * dx, hw = Math.abs(c.w) / 2, hh = Math.abs(c.h) / 2;
          let nx, ny, px, py;
          if (Math.abs(lx) < hw && Math.abs(ly) < hh) {
            if (hw - Math.abs(lx) < hh - Math.abs(ly)) { nx = lx < 0 ? -1 : 1; ny = 0; px = nx * hw; py = ly; }
            else { nx = 0; ny = ly < 0 ? -1 : 1; px = lx; py = ny * hh; }
          } else {
            px = ragClamp(lx, -hw, hw); py = ragClamp(ly, -hh, hh);
            nx = lx - px; ny = ly - py;
            const l = ragHypot(nx, ny);
            if (l < 1e-9) { nx = 0; ny = 1; } else { nx /= l; ny /= l; }
          }
          const gx = bc * nx - bs * ny, gy = bs * nx + bc * ny;
          this._world(pt, x, y, reach, gx, gy, gx * (c.x + bc * px - bs * py) + gy * (c.y + bs * px + bc * py));
        } else {
          const gx = f32(c.nx === undefined ? 0 : c.nx), gy = f32(c.ny === undefined ? 1 : c.ny), l = ragHypot(gx, gy);
          if (l > 1e-9) this._world(pt, x, y, reach, gx / l, gy / l, (gx * (c.x || 0) + gy * (c.y || 0)) / l);
        }
      }
      if (this.collide) { const s = this.collide(pt.part, wx, wy, (pt.r + reach) * grow); if (s) this._world(pt, x, y, reach, s[0], s[1], s[2]); }
      if (pt.fresh) { // what starts inside the ground comes out slowly instead of being shot out
        pt.fresh = false;
        pt.slack = 0;
        for (let k = 0; k < pt.planes; k++) pt.slack = Math.max(pt.slack, pt.d[k] + pt.r - pt.nx[k] * x - pt.ny[k] * y);
      }
      pt.slack = Math.max(0, pt.slack - 0.2 * unit * RAG_STEP);
    }
  }

  _substep(h, drag, spin) {
    const parts = this.parts, unit = this._unit, g = this._gravity * f32(this.gravityScale) * (this._hitStrength >= 0 ? 0 : 1);
    const gx = g * f32(this.gravityX) / this._scX, gy = g * f32(this.gravityY) / this._scY;
    for (const p of parts) { // joints lose their swing
      if (p.parent < 0) continue;
      const q = parts[p.parent], w = p.ii + q.ii;
      if (w <= 0) continue;
      const dv = (p.va - q.va) * p.damp / w;
      p.va -= dv * p.ii; q.va += dv * q.ii;
    }
    const fastest = 12 * unit;
    for (const p of parts) {
      if (p.loose) {
        p.vx += gx * h; p.vy += gy * h;
        p.vx *= drag; p.vy *= drag; p.va *= spin;
        const v = ragHypot(p.vx, p.vy);
        if (v > fastest) { p.vx *= fastest / v; p.vy *= fastest / v; }
        p.va = ragClamp(p.va, -60, 60);
      }
      p.sx = p.x; p.sy = p.y; p.sa = p.a;
      p.x += p.vx * h; p.y += p.vy * h; p.a += p.va * h;
    }
    if (this._grab >= 0) {
      const p = parts[this._grab], cs = Math.cos(p.a), sn = Math.sin(p.a), rx = cs * this._grabX - sn * this._grabY, ry = sn * this._grabX + cs * this._grabY;
      const k = 1 / (1 + 1 / (RAG_GRAB * h * RAG_GRAB * h)), dx = (this._grabTx - p.x - rx) * k, dy = (this._grabTy - p.y - ry) * k;
      const a = p.im + p.ii * ry * ry, b = -p.ii * rx * ry, c = p.im + p.ii * rx * rx, det = a * c - b * b;
      const lx = (c * dx - b * dy) / det, ly = (a * dy - b * dx) / det;
      p.x += p.im * lx; p.y += p.im * ly; p.a += p.ii * (rx * ly - ry * lx);
    }
    // The joints, from the body outward and back again: a pull at one end reaches the other in the same sub-step.
    const count = parts.length;
    for (let k = 0; k < 2 * count; k++) {
      const p = parts[k < count ? k : 2 * count - 1 - k];
      if (p.parent < 0) continue;
      const q = parts[p.parent], w = p.ii + q.ii, m = p.im + q.im;
      if (m <= 0) continue;
      if (p.pull > 0 && k < count) {
        const e = ragWrap((p.a - q.a) - (p.ta - q.ta)) * p.pull / w;
        p.a -= e * p.ii; q.a += e * q.ii;
      }
      if (p.set.limited) {
        const rel = p.sign * (p.a - q.a - p.ref), lo = p.lo - p.slackLo, hi = p.hi + p.slackHi, over = rel < lo ? rel - lo : rel > hi ? rel - hi : 0;
        if (over !== 0) { const e = p.sign * over / w; p.a -= e * p.ii; q.a += e * q.ii; }
      }
      const pc = Math.cos(p.a), ps = Math.sin(p.a), qc = Math.cos(q.a), qs = Math.sin(q.a);
      const rx = pc * p.jx - ps * p.jy, ry = ps * p.jx + pc * p.jy, ux = qc * p.kx - qs * p.ky, uy = qs * p.kx + qc * p.ky;
      const dx = q.x + ux - p.x - rx, dy = q.y + uy - p.y - ry;
      const a = m + p.ii * ry * ry + q.ii * uy * uy, b = -p.ii * rx * ry - q.ii * ux * uy, c = m + p.ii * rx * rx + q.ii * ux * ux;
      const det = a * c - b * b, lx = (c * dx - b * dy) / det, ly = (a * dy - b * dx) / det;
      p.x += p.im * lx; p.y += p.im * ly; p.a += p.ii * (rx * ly - ry * lx);
      q.x -= q.im * lx; q.y -= q.im * ly; q.a -= q.ii * (ux * ly - uy * lx);
    }
    // Surfaces: push out, and hold still what friction can hold.
    for (const pt of this._points) {
      pt.hit[0] = pt.hit[1] = false;
      for (let k = 0; k < pt.planes; k++) {
        const p = parts[pt.part], cs = Math.cos(p.a), sn = Math.sin(p.a), nx = pt.nx[k], ny = pt.ny[k];
        const cx = cs * pt.x - sn * pt.y - nx * pt.r, cy = sn * pt.x + cs * pt.y - ny * pt.r; // the touching point, from the centre
        const depth = nx * (p.x + cx) + ny * (p.y + cy) - pt.d[k] + pt.slack;
        if (depth >= 0) continue;
        pt.hit[k] = true;
        pt.cx[k] = cx; pt.cy[k] = cy;
        pt.vn[k] = nx * (p.vx - p.va * cy) + ny * (p.vy + p.va * cx);
        const rn = cx * ny - cy * nx, push = -depth / (p.im + p.ii * rn * rn);
        p.x += p.im * push * nx; p.y += p.im * push * ny; p.a += p.ii * rn * push;
        const turn = p.sa - p.a, tc = Math.cos(turn), ts = Math.sin(turn); // the same point at the start of the sub-step
        const wasX = p.sx + tc * cx - ts * cy, wasY = p.sy + ts * cx + tc * cy;
        const slide = -ny * (p.x + cx - wasX) + nx * (p.y + cy - wasY), rt = cx * nx + cy * ny;
        const most = Math.max(0, p.set.friction) * push, hold = ragClamp(-slide / (p.im + p.ii * rt * rt), -most, most);
        p.x -= p.im * hold * ny; p.y += p.im * hold * nx; p.a += p.ii * rt * hold;
      }
    }
    for (const p of parts) if (p.loose) { p.vx = (p.x - p.sx) / h; p.vy = (p.y - p.sy) / h; p.va = (p.a - p.sa) / h; }
    // Bounce, and no speed left over from being pushed out.
    for (const pt of this._points)
      for (let k = 0; k < pt.planes; k++) {
        if (!pt.hit[k]) continue;
        const p = parts[pt.part], nx = pt.nx[k], ny = pt.ny[k], cx = pt.cx[k], cy = pt.cy[k];
        const vn = nx * (p.vx - p.va * cy) + ny * (p.vy + p.va * cx), rn = cx * ny - cy * nx;
        const want = pt.vn[k] < -0.1 * unit ? -ragClamp(p.set.bounce, 0, 1) * pt.vn[k] : 0;
        const j = (want - vn) / (p.im + p.ii * rn * rn);
        p.vx += p.im * j * nx; p.vy += p.im * j * ny; p.va += p.ii * rn * j;
      }
  }

  _step() {
    const parts = this.parts;
    for (const p of parts) { p.ox = p.x; p.oy = p.y; p.oa = p.a; }
    if (this._asleep) return;
    this._findPlanes();
    const h = RAG_STEP / this._substeps;
    for (const p of parts) {
      const s = ragClamp(this._hitStrength >= 0 ? this._hitStrength : this.strength >= 0 ? f32(this.strength) : p.set.strength, 0, 1) * RAG_MUSCLE;
      p.pull = s > 0 ? 1 / (1 + 1 / (s * h * s * h)) : 0;
      p.damp = 1 - Math.exp(-(this._damping + 1.4 * s) * h);
      p.slackLo = Math.max(0, p.slackLo - RAG_LIMIT_RETURN * RAG_STEP);
      p.slackHi = Math.max(0, p.slackHi - RAG_LIMIT_RETURN * RAG_STEP);
    }
    // A body that touches something and hardly moves comes to rest soon, instead of an arm that swings on for half a minute.
    const thick = this._air + ragClamp((this._settle - 0.3) * 4, 0, 6), drag = Math.exp(-thick * h), spin = Math.exp(-(thick + 0.5) * h);
    for (let i = 0; i < this._substeps; i++) this._substep(h, drag, spin);
    // Rounded far below what can be seen: languages whose sin and cos differ in the last digit stay together for good.
    for (const p of parts) {
      if (!p.loose) continue;
      p.x = ragFine(p.x, 65536); p.y = ragFine(p.y, 65536); p.a = ragFine(p.a, 67108864);
      p.vx = ragFine(p.vx, 4096); p.vy = ragFine(p.vy, 4096); p.va = ragFine(p.va, 65536);
    }
    let calm = this._whole && this._grab < 0, slow = calm && this._points.some((pt) => pt.planes > 0);
    for (const p of parts) slow = slow && ragHypot(p.vx, p.vy) < 0.15 * this._unit;
    this._settle = slow ? this._settle + RAG_STEP : 0;
    for (const p of parts) calm = calm && ragHypot(p.vx, p.vy) < 0.02 * this._unit && Math.abs(p.va) < 0.3;
    this._rest = calm ? this._rest + RAG_STEP : 0;
    if (this._rest >= RAG_REST) {
      this._asleep = true;
      for (const p of parts) p.vx = p.vy = p.va = 0;
    }
  }

  // Hands the parts to the skeleton: a loose part gets its angle, and its place when nothing carries it.
  _write(sk) {
    if (!sk.overrides || sk.overrides.length !== sk.bones.length) sk.overrides = new Array(sk.bones.length).fill(null);
    const t = this._clock / RAG_STEP, w = this._weight, scX = this._scX, scY = this._scY;
    for (const p of this.parts) {
      if (!p.loose) { p.fa = p.ta; sk.overrides[p.bone] = null; continue; }
      const a = p.oa + (p.a - p.oa) * t;
      if (p.parent < 0) p.fa = p.ta + ragWrap(a - p.ta) * (w < 1 ? w : 1);
      else {
        const q = this.parts[p.parent], qa = q.loose ? q.oa + (q.a - q.oa) * t : q.ta, animated = p.ta - q.ta;
        p.fa = q.fa + animated + ragWrap(a - qa - animated) * w;
      }
      const o = sk.overrides[p.bone] || (sk.overrides[p.bone] = { placed: false, a: 1, b: 0, c: 0, d: 1, x: 0, y: 0 });
      const turn = p.fa - p.ta, cs = Math.cos(turn), sn = Math.sin(turn);
      o.a = (cs * p.la - sn * p.lc) * scX; o.b = (cs * p.lb - sn * p.ld) * scX;
      o.c = (sn * p.la + cs * p.lc) * scY; o.d = (sn * p.lb + cs * p.ld) * scY;
      o.placed = p.parent < 0;
      if (o.placed) {
        const ac = Math.cos(a), as = Math.sin(a);
        const x = p.ox + (p.x - p.ox) * t - ac * p.cx + as * p.cy, y = p.oy + (p.y - p.oy) * t - as * p.cx - ac * p.cy;
        o.x = (p.bx + (x - p.bx) * w) * scX + this._offX; o.y = (p.by + (y - p.by) * w) * scY + this._offY;
      }
    }
  }

  /** After the animation was applied and before skeleton.updateWorldTransform(). */
  update(sk, delta) {
    if (!this._on) { sk.overrides = null; return; }
    this._place(sk);
    if (this.strength !== this._lastStrength || this.gravityScale !== this._lastGravity) { this._lastStrength = this.strength; this._lastGravity = this.gravityScale; this.wake(); }
    // A body that is only limp needs no animated pose: half the work.
    if (!this.limp) this._readPose(sk);
    if (!this._frozen) {
      this._clock += Math.max(0, f32(delta));
      let n = Math.floor(this._clock / RAG_STEP + 1e-3);
      if (n > RAG_MAX_STEPS) { n = RAG_MAX_STEPS; this._clock = n * RAG_STEP; }
      this._clock = Math.max(0, this._clock - n * RAG_STEP);
      if (n > 0) for (const p of this.parts) {
        if (p.loose) continue;
        p.vx = (p.tx - p.x) / (n * RAG_STEP); p.vy = (p.ty - p.y) / (n * RAG_STEP); p.va = (p.ta - p.a) / (n * RAG_STEP);
      }
      for (let i = 0; i < n; i++) this._step();
    }
    if (this._hold >= 0) {
      this._hold -= delta;
      if (this._hold < 0) { this._hold = -1; this._rate = this._fade > 0 ? 1 / this._fade : 1e9; }
    } else if (this._rate > 0) {
      this._weight -= this._rate * delta;
      if (this._weight <= 0) { this._on = false; sk.overrides = null; this.release(); return; }
    }
    this._write(sk);
  }
}

// ---------------------------------------------------------------- atlas

export class AtlasRegion {
  constructor() { this.name = ""; this.page = 0; this.x = 0; this.y = 0; this.w = 0; this.h = 0; this.rotated = false; this.origW = 0; this.origH = 0; this.offX = 0; this.offY = 0; this.index = -1; }
  /** Maps a point of the ORIGINAL image (u,v in 0..1, v pointing down) to page UVs (v pointing down). */
  pageUv(p, u, v) {
    const ix = u * this.origW - this.offX, iy = v * this.origH - (this.origH - this.offY - this.h);
    let px, py;
    if (this.rotated) { px = this.x + (this.h - iy); py = this.y + ix; }
    else { px = this.x + ix; py = this.y + iy; }
    return [px / p.w, py / p.h];
  }
}

/** Reader for the libGDX / Spine style .atlas text files that Osteon2D's texture packer writes. */
export class Atlas {
  constructor() { this.pages = []; this.regions = []; this._byName = new Map(); }
  find(name) { return this._byName.get(name) || null; }

  static parse(text) {
    const atlas = new Atlas();
    let needPage = true, cur = null;
    const nums = (v) => v.split(",").map((s) => parseInt(s.trim(), 10) || 0);
    for (const raw of text.split("\n")) {
      const l = raw.trim();
      if (l === "") { needPage = true; cur = null; continue; }
      const c = l.indexOf(":");
      if (c >= 0) {
        const k = l.substring(0, c).trim(), v = l.substring(c + 1).trim();
        if (cur) {
          const n = nums(v);
          if (k === "bounds" && n.length >= 4) { cur.x = n[0]; cur.y = n[1]; cur.w = n[2]; cur.h = n[3]; }
          else if (k === "xy" && n.length >= 2) { cur.x = n[0]; cur.y = n[1]; }
          else if (k === "size" && n.length >= 2) { cur.w = n[0]; cur.h = n[1]; }
          else if (k === "offsets" && n.length >= 4) { cur.offX = n[0]; cur.offY = n[1]; cur.origW = n[2]; cur.origH = n[3]; }
          else if (k === "orig" && n.length >= 2) { cur.origW = n[0]; cur.origH = n[1]; }
          else if (k === "offset" && n.length >= 2) { cur.offX = n[0]; cur.offY = n[1]; }
          else if (k === "rotate") cur.rotated = v === "true" || v === "90";
          else if (k === "index") cur.index = n.length > 0 ? n[0] : -1;
        } else if (atlas.pages.length > 0) {
          const page = atlas.pages[atlas.pages.length - 1], n2 = nums(v);
          if (k === "size" && n2.length >= 2) { page.w = n2[0]; page.h = n2[1]; }
          else if (k === "filter") page.filter = v;
        }
        continue;
      }
      if (needPage) { atlas.pages.push({ file: l, w: 0, h: 0, filter: "Linear,Linear", texture: null }); needPage = false; cur = null; }
      else if (atlas.pages.length > 0) { cur = new AtlasRegion(); cur.name = l; cur.page = atlas.pages.length - 1; atlas.regions.push(cur); }
    }
    for (const r of atlas.regions) {
      if (r.origW <= 0) r.origW = r.w;
      if (r.origH <= 0) r.origH = r.h;
      const key = r.index >= 0 ? `${r.name}_${r.index}` : r.name;
      atlas._byName.set(key, r);
      if (!atlas._byName.has(r.name)) atlas._byName.set(r.name, r);
    }
    return atlas;
  }
}

// ---------------------------------------------------------------- mesh builder

/** Triangles of one atlas page and blend mode, in skeleton space with y UP. colors are r,g,b,a per vertex (not premultiplied). */
export class Batch {
  constructor(page, blend) { this.page = page; this.blend = blend; this.positions = []; this.uvs = []; this.colors = []; this.indices = []; }
  get vertexCount() { return this.positions.length / 2; }
}

function frameName(a, frame) {
  const path = a.path !== "" ? a.path : a.name;
  if (a.seqCount <= 0) return path;
  let digits = String(a.seqStart + frame);
  while (digits.length < a.seqDigits) digits = "0" + digits;
  return path + digits;
}

function polygonArea(p) {
  let a = 0;
  const n = p.length / 2;
  for (let i = 0; i < n; i++) { const j = (i + 1) % n; a += p[i * 2] * p[j * 2 + 1] - p[j * 2] * p[i * 2 + 1]; }
  return a / 2;
}
function pointInTri(px, py, ax, ay, bx, by, cx, cy) {
  const d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
  const d2 = (px - cx) * (by - cy) - (bx - cx) * (py - cy);
  const d3 = (px - ax) * (cy - ay) - (cx - ax) * (py - ay);
  const neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
  return !(neg && pos);
}
/** Ear clipping into counter-clockwise triangles; every triangle is convex. */
function convexes(poly) {
  const result = [], n = poly.length / 2;
  if (n < 3) return result;
  let idx = [];
  for (let i = 0; i < n; i++) idx.push(i);
  if (polygonArea(poly) < 0) idx.reverse();
  let guard = 0;
  while (idx.length > 3 && guard < 10000) {
    guard++;
    let clipped = false;
    for (let i = 0; i < idx.length; i++) {
      const i0 = idx[(i + idx.length - 1) % idx.length], i1 = idx[i], i2 = idx[(i + 1) % idx.length];
      const ax = poly[i0 * 2], ay = poly[i0 * 2 + 1], bx = poly[i1 * 2], by = poly[i1 * 2 + 1], cx = poly[i2 * 2], cy = poly[i2 * 2 + 1];
      if ((bx - ax) * (cy - ay) - (by - ay) * (cx - ax) <= 0) continue; // reflex
      let inside = false;
      for (const j of idx) {
        if (j === i0 || j === i1 || j === i2) continue;
        if (pointInTri(poly[j * 2], poly[j * 2 + 1], ax, ay, bx, by, cx, cy)) { inside = true; break; }
      }
      if (inside) continue;
      result.push([ax, ay, bx, by, cx, cy]);
      idx.splice(i, 1);
      clipped = true;
      break;
    }
    if (!clipped) break;
  }
  if (idx.length === 3) { const [i0, i1, i2] = idx; result.push([poly[i0 * 2], poly[i0 * 2 + 1], poly[i1 * 2], poly[i1 * 2 + 1], poly[i2 * 2], poly[i2 * 2 + 1]]); }
  return result;
}
const side = (ax, ay, bx, by, px, py) => (bx - ax) * (py - ay) - (by - ay) * (px - ax);
const lerpV = (a, b, t) => [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t, a[3] + (b[3] - a[3]) * t];

/** Turns a posed skeleton into batches of triangles (one per run of the same atlas page and blend mode), with clipping. */
export class MeshBuilder {
  /** splitAttachments: one batch per attachment (for engines that draw each attachment as its own mesh, like PixiJS). */
  constructor(atlas) { this.atlas = atlas; this.useClipping = true; this.splitAttachments = false; this.batches = []; this._clipConvex = []; this._clipEnd = ""; this._clipping = false; this._cur = null; }

  build(sk) {
    this.batches = []; this._cur = null; this._clipping = false;
    for (const si of sk.drawOrder) {
      const slot = sk.slots[si], att = sk.attachmentFor(slot);
      if (!sk.bones[slot.bone].active) { if (this._clipping && slot.index === this._endIndex(sk)) this._clipping = false; continue; }
      if (att && att.type === AttachmentType.CLIPPING && this.useClipping) { this._startClip(sk, slot, att); continue; }
      if (att && (att.type === AttachmentType.REGION || att.type === AttachmentType.MESH || att.type === AttachmentType.LINKED_MESH)) this._addAttachment(sk, slot, att);
      if (this._clipping && slot.index === this._endIndex(sk)) this._clipping = false;
    }
    return this.batches;
  }

  _endIndex(sk) { return this._clipEnd === "" ? -1 : sk.data.findSlot(this._clipEnd); }

  _startClip(sk, slot, att) {
    this._clipConvex = convexes(MeshBuilder._worldPolygon(sk, slot, att));
    this._clipEnd = att.endSlot;
    this._clipping = this._clipConvex.length > 0;
  }

  static _worldPolygon(sk, slot, att) {
    const bone = sk.bones[slot.bone], n = att.worldVerticesLength, out = new Array(n).fill(0);
    if (!att.isWeighted()) {
      for (let i = 0; i + 1 < n; i += 2) {
        const vx = att.vertices[i], vy = att.vertices[i + 1];
        out[i] = vx * bone.a + vy * bone.b + bone.worldX; out[i + 1] = vx * bone.c + vy * bone.d + bone.worldY;
      }
      return out;
    }
    let b = 0, vi = 0;
    for (let w = 0; w < n; w += 2) {
      let wx = 0, wy = 0;
      const cnt = att.bones[b++];
      for (let k = 0; k < cnt; k++) {
        const bn = sk.bones[att.bones[b++]];
        const vx = att.vertices[vi], vy = att.vertices[vi + 1], weight = att.vertices[vi + 2];
        wx += (vx * bn.a + vy * bn.b + bn.worldX) * weight; wy += (vx * bn.c + vy * bn.d + bn.worldY) * weight;
        vi += 3;
      }
      out[w] = wx; out[w + 1] = wy;
    }
    return out;
  }

  _addAttachment(sk, slot, att) {
    const sd = sk.data.slots[slot.index];
    const frame = slot.sequenceIndex >= 0 ? slot.sequenceIndex : att.seqSetup;
    const region = this.atlas.find(frameName(att, frame));
    if (!region) return;
    const page = this.atlas.pages[region.page];
    let vcount, srcUv, tris;
    if (att.type === AttachmentType.REGION) { vcount = 4; tris = [0, 1, 2, 2, 3, 0]; srcUv = [0, 1, 0, 0, 1, 0, 1, 1]; }
    else {
      const geom = sk.geometry(slot, att);
      if (!geom || geom.uvs.length === 0) return;
      vcount = geom.worldVerticesLength / 2; srcUv = geom.uvs; tris = geom.triangles;
    }
    const world = sk.worldVertices(slot, att);
    if (world.length < vcount * 2) return;
    const col = [sk.color.r * slot.color.r * att.color.r, sk.color.g * slot.color.g * att.color.g, sk.color.b * slot.color.b * att.color.b, sk.color.a * slot.color.a * att.color.a];
    const uv = [];
    for (let i = 0; i < vcount; i++) uv.push(region.pageUv(page, srcUv[i * 2], srcUv[i * 2 + 1])); // page v points down
    if (this.splitAttachments) this._cur = null;
    const batch = this._batchFor(region.page, sd.blend);
    batch.color = col;
    if (this._clipping) { for (let t = 0; t + 2 < tris.length; t += 3) this._clipTriangle(batch, world, uv, tris[t], tris[t + 1], tris[t + 2], col); }
    else {
      const base = batch.vertexCount;
      for (let i = 0; i < vcount; i++) { batch.positions.push(world[i * 2], world[i * 2 + 1]); batch.uvs.push(uv[i][0], uv[i][1]); batch.colors.push(col[0], col[1], col[2], col[3]); }
      for (const t of tris) batch.indices.push(base + t);
    }
  }

  _batchFor(page, blend) {
    if (this._cur && this._cur.page === page && this._cur.blend === blend) return this._cur;
    this._cur = new Batch(page, blend);
    this.batches.push(this._cur);
    return this._cur;
  }

  // Sutherland-Hodgman against the convex pieces of the clip polygon.
  _clipTriangle(batch, w, uv, i0, i1, i2, col) {
    for (const convex of this._clipConvex) {
      let poly = [[w[i0 * 2], w[i0 * 2 + 1], uv[i0][0], uv[i0][1]], [w[i1 * 2], w[i1 * 2 + 1], uv[i1][0], uv[i1][1]], [w[i2 * 2], w[i2 * 2 + 1], uv[i2][0], uv[i2][1]]];
      for (let e = 0; e < 3; e++) {
        if (poly.length === 0) break;
        const ex = convex[e * 2], ey = convex[e * 2 + 1], fx = convex[((e + 1) % 3) * 2], fy = convex[((e + 1) % 3) * 2 + 1];
        const next = [];
        for (let i = 0; i < poly.length; i++) {
          const cur = poly[i], prev = poly[(i + poly.length - 1) % poly.length];
          const sc = side(ex, ey, fx, fy, cur[0], cur[1]), sp = side(ex, ey, fx, fy, prev[0], prev[1]);
          if (sc >= 0) { if (sp < 0) next.push(lerpV(prev, cur, sp / (sp - sc))); next.push(cur); }
          else if (sp >= 0) next.push(lerpV(prev, cur, sp / (sp - sc)));
        }
        poly = next;
      }
      if (poly.length < 3) continue;
      const base = batch.vertexCount;
      for (const p of poly) { batch.positions.push(p[0], p[1]); batch.uvs.push(p[2], p[3]); batch.colors.push(col[0], col[1], col[2], col[3]); }
      for (let k = 1; k < poly.length - 1; k++) batch.indices.push(base, base + k, base + k + 1);
    }
  }
}
