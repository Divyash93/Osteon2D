// Checks the web runtime's RootMotion helper.   node runtimes/web/tests/test_root_motion.mjs
import { SkeletonData, Skeleton, AnimationState, RootMotion } from "../osteon.js";

let checks = 0, failures = 0;
function near(what, expect, got, tol = 1e-3) {
  checks++;
  if (!(Math.abs(expect - got) <= tol)) { failures++; console.log(`  MISMATCH ${what}: expected ${expect} got ${got}`); }
}

// root > hips; the walk moves hips forward 120 per second (with a surge) and bobs it down twice.
const json = {
  skeleton: { spine: "4.2.00" },
  bones: [{ name: "root" }, { name: "ik_foot", parent: "root" }, { name: "hips", parent: "root", y: 50 }],
  slots: [], skins: [{ name: "default", attachments: {} }],
  animations: {
    walk: { bones: { hips: { translate: [
      { x: 0, y: 0 }, { time: 0.25, x: 40, y: -8 }, { time: 0.5, x: 60, y: 0 }, { time: 0.75, x: 100, y: -8 }, { time: 1, x: 120, y: 0 },
    ] } } },
  },
};
const data = SkeletonData.fromJson(JSON.stringify(json));
const hips = data.findBone("hips");
near("default bone", hips, RootMotion.defaultBone(data, data.animations[0]), 0);

for (const mode of ["linear", "all"]) {
  const sk = new Skeleton(data);
  const st = new AnimationState(data);
  st.setAnimationByName(0, "walk", true);
  const rm = new RootMotion(st, sk, null, { x: true, y: true, mode });
  near(`${mode} distance`, 120, rm.distance("walk").x);
  near(`${mode} speed`, 120, rm.speed("walk"));
  let moved = 0, movedY = 0, minX = 1e9, maxX = -1e9;
  const dt = 1 / 30;
  for (let i = 0; i < 105; i++) { // 3.5 seconds
    st.update(dt);
    sk.setToSetupPose();
    st.apply(sk);
    const d = rm.update();
    sk.updateWorldTransform();
    moved += d.x; movedY += d.y;
    minX = Math.min(minX, sk.bones[hips].x); maxX = Math.max(maxX, sk.bones[hips].x);
  }
  near(`${mode} travel after 3.5 loops`, mode === "linear" ? 420 : 3 * 120 + 60, moved, 0.05);
  near(`${mode} vertical travel`, 0, movedY, 0.05); // the bob comes back to where it started each half step
  const taken = rm.take();
  near(`${mode} take`, moved, taken.x, 1e-6);
  near(`${mode} take resets`, 0, rm.take().x, 0);
  // The bone stays in place: linear keeps only the surge (a few units), all keeps it still.
  if (mode === "linear") { checks++; if (!(maxX - minX < 30)) { failures++; console.log(`  linear: hips wanders ${minX}..${maxX}`); } }
  else { near("all: hips x min", 0, minX, 1e-3); near("all: hips x max", 0, maxX, 1e-3); }
}

// Flipped skeleton: the movement flips with it.
{
  const sk = new Skeleton(data);
  sk.scaleX = -1;
  const st = new AnimationState(data);
  st.setAnimationByName(0, "walk", true);
  const rm = new RootMotion(st, sk, "hips");
  sk.updateWorldTransform();
  st.update(0.5); sk.setToSetupPose(); st.apply(sk);
  near("flipped", -60, rm.update().x, 1e-3);
}

let threw = false;
try { new RootMotion(new AnimationState(data), new Skeleton(data), "nope"); } catch { threw = true; }
checks++; if (!threw) { failures++; console.log("  an unknown bone should throw"); }

console.log(`${checks} checks, ${failures} failures`);
process.exit(failures ? 1 : 0);
