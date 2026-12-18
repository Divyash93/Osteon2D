// Osteon2D web runtime: loads Osteon2D / Spine 4.x JSON skeletons, poses and animates them, and builds triangle
// batches for any renderer (osteon-webgl.js draws them with WebGL).
// Written for Osteon2D from the public JSON format description; it contains no Esoteric Software code.
// It follows the Godot runtime (runtimes/godot) line by line and is checked against the C++ editor engine
// (runtimes/tests/check_runtimes.ps1). Licensed under the Osteon 2D Community License 1.0 (LICENSE).
// No dependencies; works in browsers (ES module) and in Node 18+.

export const VERSION = "0.4.0";

const DEG_RAD = Math.PI / 180;
const RAD_DEG = 180 / Math.PI;

export const Inherit = { NORMAL: 0, ONLY_TRANSLATION: 1, NO_ROTATION_OR_REFLECTION: 2, NO_SCALE: 3, NO_SCALE_OR_REFLECTION: 4 };
export const BlendMode = { NORMAL: 0, ADDITIVE: 1, MULTIPLY: 2, SCREEN: 3 };
export const AttachmentType = { REGION: 0, MESH: 1, LINKED_MESH: 2, BOUNDING_BOX: 3, PATH: 4, POINT: 5, CLIPPING: 6 };
export const CurveType = { LINEAR: 0, STEPPED: 1, BEZIER: 2 };
export const TimelineType = {
  ROTATE: 0, TRANSLATE: 1, TRANSLATE_X: 2, TRANSLATE_Y: 3, SCALE: 4, SCALE_X: 5, SCALE_Y: 6, SHEAR: 7, SHEAR_X: 8, SHEAR_Y: 9, INHERIT: 10,
  ATTACHMENT: 11, RGBA: 12, RGB: 13, ALPHA: 14, RGBA2: 15, RGB2: 16, DEFORM: 17, SEQUENCE: 18, DRAW_ORDER: 19, EVENT: 20, IK: 21, TRANSFORM: 22,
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
    this.ik = []; this.transforms = []; this.warnings = []; this.fps = 30; this.error = "";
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
    this.fps = num(sk, "fps", 30);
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
    for (const k of ["path", "physics", "slider"])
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

const CACHE_BONE = 0, CACHE_IK = 1, CACHE_TRANSFORM = 2;

export function wrapDeg(d) {
  d = d % 360;
  if (d > 180) d -= 360;
  else if (d <= -180) d += 360;
  return d;
}
function wrapRad(r) { if (r > Math.PI) return r - 2 * Math.PI; if (r < -Math.PI) return r + 2 * Math.PI; return r; }
const atan2Deg = (y, x) => Math.atan2(y, x) * RAD_DEG;

/** A posed instance of SkeletonData: world transforms, IK and transform constraints, slot state. */
export class Skeleton {
  constructor(data) {
    this.data = data;
    this.bones = data.bones.map((bd, i) => new Bone(i, bd.parent));
    for (const b of this.bones) if (b.parent >= 0) this.bones[b.parent].children.push(b.index);
    this.slots = data.slots.map((sd, i) => new Slot(i, sd.bone));
    this.drawOrder = this.slots.map((s, i) => i);
    this.ik = data.ik.map(() => new IkState());
    this.transforms = data.transforms.map(() => new TransformState());
    this.skin = 0; this.x = 0; this.y = 0; this.scaleX = 1; this.scaleY = 1; this.color = new Color();
    this._cache = [];
    this.updateCache();
    this.setToSetupPose();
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
  }

  setSlotsToSetupPose() {
    this.slots.forEach((s, i) => {
      const sd = this.data.slots[i];
      this.drawOrder[i] = i;
      s.color = sd.color.copy(); s.hasDark = sd.hasDark; s.dark = sd.dark.copy();
      if (s.attachment !== sd.attachment) { s.deform = []; s.deformFor = ""; }
      s.attachment = sd.attachment;
      s.sequenceIndex = -1;
    });
  }

  // ---- world transforms ----
  updateWorldTransform() {
    this._rootA = this.scaleX; this._rootD = this.scaleY;
    for (const b of this.bones) { b.ax = b.x; b.ay = b.y; b.arotation = b.rotation; b.ascaleX = b.scaleX; b.ascaleY = b.scaleY; b.ashearX = b.shearX; b.ashearY = b.shearY; }
    for (const [type, i] of this._cache) {
      if (type === CACHE_BONE) { const b = this.bones[i]; this.updateBone(b, b.x, b.y, b.rotation, b.scaleX, b.scaleY, b.shearX, b.shearY); }
      else if (type === CACHE_IK) this._applyIk(i);
      else this._applyTransform(i);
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

/** Applies an animation to the skeleton's local pose. Events the playhead passed are appended to `events` (may be null). */
export function applyAnimation(anim, sk, lastTime, time, loop, events, alpha, blend) {
  const duration = anim.duration, T = TimelineType;
  if (loop && duration > 0) { time = time % duration; if (lastTime > 0) lastTime = lastTime % duration; }
  for (const tl of anim.timelines) {
    if (tl.keys.length === 0) continue;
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
      default: applyConstraint(tl, sk, time, alpha, blend);
    }
  }
}

// ---------------------------------------------------------------- animation state

export class TrackEntry {
  constructor() {
    this.animation = -1; this.loop = true; this.trackTime = 0; this.lastTime = -1; this.timeScale = 1; this.alpha = 1;
    this.mixTime = 0; this.mixDuration = 0; this.delay = 0; this.animationStart = 0; this.animationEnd = 0; this.from = null; this.next = null;
  }
}

/** Track based playback with crossfades. Set onEvent = (track, FiredEvent) => {} to hear animation events. */
export class AnimationState {
  constructor(data) { this.data = data; this.timeScale = 1; this.defaultMix = 0.2; this.mixes = new Map(); this.tracks = []; this.onEvent = null; }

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
    const cur = this.tracks[track];
    if (cur && cur.animation >= 0) { e.from = cur; cur.next = null; e.mixDuration = this.mixDuration(cur.animation, animation); }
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

  clearTrack(track) { if (track < this.tracks.length) this.tracks[track] = null; }
  clearTracks() { this.tracks.length = 0; }

  update(delta) {
    delta *= this.timeScale;
    for (let i = 0; i < this.tracks.length; i++) {
      const t = this.tracks[i];
      if (!t) continue;
      const d = delta * t.timeScale;
      t.lastTime = t.trackTime;
      t.trackTime += d;
      if (t.from) {
        t.mixTime += d;
        if (t.mixTime >= t.mixDuration) t.from = null;
        else { t.from.lastTime = t.from.trackTime; t.from.trackTime += d; }
      }
      if (t.next) {
        const dur = t.animationEnd - t.animationStart;
        if (t.trackTime >= t.next.delay || (!t.loop && t.trackTime >= dur && t.next.delay <= t.trackTime)) {
          const n = t.next;
          n.from = t; n.mixDuration = this.mixDuration(t.animation, n.animation);
          t.next = null;
          this.tracks[i] = n;
        }
      }
    }
  }

  apply(sk) {
    const events = [];
    for (let ti = 0; ti < this.tracks.length; ti++) {
      const t = this.tracks[ti];
      if (!t || t.animation < 0 || t.animation >= this.data.animations.length) continue;
      let blend = ti === 0 ? MixBlend.FIRST : MixBlend.REPLACE;
      let alpha = t.alpha;
      if (t.from && t.from.animation >= 0 && t.from.animation < this.data.animations.length) {
        applyAnimation(this.data.animations[t.from.animation], sk, t.from.lastTime, t.from.trackTime, t.from.loop, [], 1, blend);
        blend = MixBlend.REPLACE;
        alpha *= t.mixDuration > 0 ? Math.min(1, t.mixTime / t.mixDuration) : 1;
      }
      const a = this.data.animations[t.animation], dur = a.duration;
      const time = t.loop ? t.trackTime : Math.min(t.trackTime, dur);
      const last = t.lastTime < 0 ? -1 : (t.loop ? t.lastTime : Math.min(t.lastTime, dur));
      const before = events.length;
      applyAnimation(a, sk, last, time, t.loop, events, alpha, blend);
      if (this.onEvent) for (let i = before; i < events.length; i++) this.onEvent(ti, events[i]);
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
    this._entry = null; this._pos = [0, 0];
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

  // Where the bone has got to on the track (loops played included), and the travel inside the current loop to cancel.
  _sample(e) {
    const a = this.data.animations[e.animation], bone = this.boneFor(e.animation), D = a.duration;
    if (bone < 0) return null;
    const dist = RootMotion.travel(a, bone, D);
    let t = e.trackTime, loops = 0;
    if (e.loop && D > 0) { loops = Math.floor(t / D); t -= loops * D; } else t = Math.min(t, D);
    const inLoop = this.mode === "linear" ? (D > 0 ? [dist[0] * t / D, dist[1] * t / D] : [0, 0]) : RootMotion.travel(a, bone, t);
    return { bone, pos: [loops * dist[0] + inLoop[0], loops * dist[1] + inLoop[1]], inLoop };
  }

  /** Call after state.apply(skeleton), before skeleton.updateWorldTransform(). Keeps the bone in place on the chosen
   *  axes and returns how far it moved since the last call, in skeleton units: { x, y }. */
  update() {
    this.delta = { x: 0, y: 0 }; this.worldDelta = { x: 0, y: 0 };
    const e = this.state.tracks[this.track];
    if (!e || e.animation < 0 || e.animation >= this.data.animations.length) { this._entry = null; return this.worldDelta; }
    const s = this._sample(e);
    if (!s) { this._entry = null; return this.worldDelta; }
    if (e !== this._entry) { this._entry = e; this._pos = [0, 0]; } // a new animation starts from its own beginning
    let dx = s.pos[0] - this._pos[0], dy = s.pos[1] - this._pos[1];
    this._pos = s.pos;
    if (!this.x) dx = 0;
    if (!this.y) dy = 0;
    const b = this.skeleton.bones[s.bone];
    if (this.x) b.x -= s.inLoop[0];
    if (this.y) b.y -= s.inLoop[1];
    const p = b.parent >= 0 ? this.skeleton.bones[b.parent] : null;
    const pa = p ? p.a : this.skeleton.scaleX, pb = p ? p.b : 0, pc = p ? p.c : 0, pd = p ? p.d : this.skeleton.scaleY;
    this.delta = { x: dx, y: dy };
    this.worldDelta = { x: pa * dx + pb * dy, y: pc * dx + pd * dy };
    this.pending.x += this.worldDelta.x; this.pending.y += this.worldDelta.y;
    return this.worldDelta;
  }

  /** The movement summed since the last take() (skeleton units), and starts the sum again. */
  take() { const p = this.pending; this.pending = { x: 0, y: 0 }; return p; }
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
