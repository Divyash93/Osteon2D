// Checks the web runtime core against poses dumped from the C++ engine (osteon_golden).
//   node runtimes/web/tests/test_core.mjs <skeleton.json> <golden.json>
import { readFileSync } from "node:fs";
import { SkeletonData, Skeleton, AnimationState, applyAnimation, MixBlend } from "../osteon.js";

const [skelPath, goldenPath] = process.argv.slice(2);
let checks = 0, failures = 0;

function near(what, expect, got) {
  checks++;
  const tol = 2e-3 + 1e-4 * Math.abs(expect);
  if (!(Math.abs(expect - got) <= tol)) {
    failures++;
    if (failures < 25) console.log(`  MISMATCH ${what}: expected ${expect} got ${got}`);
  }
}

const data = SkeletonData.fromJson(readFileSync(skelPath, "utf8"));
for (const w of data.warnings) console.log("warning: " + w);
const golden = JSON.parse(readFileSync(goldenPath, "utf8"));

for (const sj of golden.samples) {
  const label = sj.name, p = label.split(":");
  const sk = new Skeleton(data);
  if (p[0] === "apply") {
    if (p.length > 3) sk.skin = Math.max(0, data.findSkin(p[3]));
    sk.updateCache();
    sk.setToSetupPose();
    applyAnimation(data.animations[data.findAnimation(p[1])], sk, -1, parseFloat(p[2]), false, [], 1, MixBlend.SETUP);
    sk.updateWorldTransform();
  } else {
    if (p.length > 5) sk.skin = Math.max(0, data.findSkin(p[5]));
    sk.updateCache();
    const st = new AnimationState(data);
    st.setAnimation(0, data.findAnimation(p[1]), true);
    st.update(parseFloat(p[3]));
    sk.setToSetupPose();
    st.apply(sk);
    st.setAnimation(0, data.findAnimation(p[2]), true);
    st.update(parseFloat(p[4]));
    sk.setToSetupPose();
    st.apply(sk);
    sk.updateWorldTransform();
  }
  const before = failures;
  sj.bones.forEach((m, i) => {
    const b = sk.bones[i], got = [b.a, b.b, b.c, b.d, b.worldX, b.worldY];
    for (let k = 0; k < 6; k++) near(`${label} bone ${data.bones[i].name}[${k}]`, m[k], got[k]);
  });
  sj.drawOrder.forEach((o, i) => {
    checks++;
    if (o !== sk.drawOrder[i]) { failures++; console.log(`  MISMATCH drawOrder ${label} at ${i}`); }
  });
  for (const slj of sj.slots) {
    const slot = sk.slots[slj.i], c = slot.color, gc = [c.r, c.g, c.b, c.a];
    for (let k = 0; k < 4; k++) near(`${label} slot ${slot.index} color${k}`, slj.color[k], gc[k]);
    if (slj.verts) {
      const att = sk.attachmentFor(slot);
      const got = att ? sk.worldVertices(slot, att) : [];
      checks++;
      if (got.length !== slj.verts.length) { failures++; console.log(`  MISMATCH no vertices ${label} slot ${slot.index}`); continue; }
      slj.verts.forEach((v, k) => near(`${label} slot ${slot.index} vert${k}`, v, got[k]));
    }
  }
  console.log((failures === before ? "ok   " : "FAIL ") + label);
}
console.log(`${checks} checks, ${failures} mismatches`);
process.exit(failures === 0 ? 0 : 1);
