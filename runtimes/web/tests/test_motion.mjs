// Plays the scenarios of motion_rig/scripts.json (crossfades, layers, masks, blends, state machines, physics, ragdolls) and checks every
// sampled pose, event and state against the C++ engine.
//   node runtimes/web/tests/test_motion.mjs <skeleton.json> <golden.json>
import { readFileSync } from "node:fs";
import { SkeletonData, Skeleton, AnimationState, StateMachine, StateMachineRunner, Ragdoll, RagdollData } from "../osteon.js";

const [skelPath, goldenPath] = process.argv.slice(2);
const data = SkeletonData.fromJson(readFileSync(skelPath, "utf8"));
for (const w of data.warnings) console.log("warning: " + w);
const golden = JSON.parse(readFileSync(goldenPath, "utf8"));
let checks = 0, failures = 0, tolerance = 5e-3;
const fail = (text) => { failures++; if (failures < 25) console.log("  MISMATCH " + text); };
const near = (what, expect, got) => { checks++; if (!(Math.abs(expect - got) <= tolerance + 2e-4 * Math.abs(expect))) fail(`${what}: expected ${expect} got ${got}`); };
const same = (what, expect, got) => { checks++; if (String(expect) !== String(got)) fail(`${what}: expected ${expect} got ${got}`); };

for (const g of golden.samples) {
  const j = g.script, before = failures;
  const sk = new Skeleton(data), st = new AnimationState(data);
  if (j.mix !== undefined) st.defaultMix = j.mix;
  const runner = j.machine ? new StateMachineRunner(StateMachine.fromJson(j.machine)) : null;
  const rag = j.ragdoll ? new Ragdoll(data, RagdollData.fromJson(j.ragdoll)) : null;
  if (rag) rag.colliders = j.colliders || [];
  tolerance = j.tolerance || 5e-3;
  const entered = [];
  if (runner) runner.onEnter = (n) => entered.push(n);
  let fired = [], frame = 0;
  st.onEvent = (track, e) => fired.push(track + ":" + e.name);
  for (const [op, a, b, c, d, e5] of j.steps) {
    switch (op) {
      case "play": st.setAnimation(a, b === null ? -1 : data.findAnimation(b), c); break;
      case "queue": st.addAnimationByName(a, b, c, d); break;
      case "empty": st.setEmpty(a, b); break;
      case "speed": st.tracks[a].timeScale = b; break;
      case "alpha": st.tracks[a].alpha = b; break;
      case "additive": st.setTrackAdditive(a, b); break;
      case "mask": st.setTrackMask(a, b); break;
      case "blend": st.setBlend(a, b.map(([animation, at]) => ({ animation, at })), c, d); break;
      case "blendValue": st.setBlendValue(st.tracks[a], b); break;
      case "bool": runner.setBool(a, b); break;
      case "float": runner.setFloat(a, b); break;
      case "trigger": runner.setTrigger(a); break;
      case "update":
        for (let i = 0; i < b; i++) {
          if (runner) runner.update(a, st); else st.update(a);
          sk.update(a); sk.setToSetupPose(); st.apply(sk); if (rag) rag.update(sk, a); sk.updateWorldTransform();
        }
        break;
      case "place": sk.x = a; sk.y = b; sk.scaleX = c; sk.scaleY = d; break;
      case "ragStart": rag.start(sk, a, b); break;
      case "ragPart": rag.startPart(sk, a); break;
      case "ragHit": rag.hit(sk, a, b, c); break;
      case "ragGetUp": rag.getUp(a); break;
      case "ragStop": rag.stop(a); break;
      case "ragPush": rag.push(rag.bodyFor(a), b, c); break;
      case "ragPushAt": rag.pushAt(rag.bodyFor(a), b, c, d, e5); break;
      case "ragGrab": rag.grab(rag.bodyFor(a), b, c); break;
      case "ragMoveGrab": rag.moveGrab(a, b); break;
      case "ragRelease": rag.release(); break;
      case "ragStrength": rag.strength = a; break;
      case "ragGravity": rag.gravityScale = a; rag.gravityX = b; rag.gravityY = c; break;
      case "ragTranslate": rag.translate(a, b); break;
      case "sample": {
        const f = g.frames[frame], at = `${g.name} frame ${frame++}`;
        same(at + " state", f.state, runner ? runner.currentState : "");
        if (runner) same(at + " last state entered", f.state, entered[entered.length - 1]);
        same(at + " events", f.events, fired);
        fired = [];
        if (rag) same(at + " ragdoll", f.ragdoll, [+rag.active, +rag.full, +rag.resting, rag.bodyAt(sk.x + 20, sk.y + 60, 40)]);
        f.pose.bones.forEach((m, i) => { const n = sk.bones[i], got = [n.a, n.b, n.c, n.d, n.worldX, n.worldY]; m.forEach((v, k) => near(`${at} bone ${data.bones[i].name}[${k}]`, v, got[k])); });
        same(at + " draw order", f.pose.drawOrder, sk.drawOrder);
        for (const s of f.pose.slots) {
          const slot = sk.slots[s.i], col = slot.color, att = sk.attachmentFor(slot);
          [col.r, col.g, col.b, col.a].forEach((v, k) => near(`${at} slot ${s.i} colour ${k}`, s.color[k], v));
          same(`${at} slot ${s.i} attachment`, s.att || "", att ? att.name : "");
          if (s.verts) { const v = sk.worldVertices(slot, att); s.verts.forEach((x, k) => near(`${at} slot ${s.i} vertex ${k}`, x, v[k])); }
        }
        break;
      }
      default: throw new Error("unknown step " + op);
    }
  }
  if (failures > before) console.log("FAIL " + g.name);
}
console.log(`${golden.samples.length} scenarios, ${checks} checks, ${failures} mismatches`);
process.exit(failures === 0 ? 0 : 1);
