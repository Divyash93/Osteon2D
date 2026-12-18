// Checks the hitbox helpers of the web runtime: skeleton.getBoxes(prefix), boxKind(name) and overlaps(a, b).
//   node runtimes/web/tests/test_boxes.mjs
import { readFileSync } from "node:fs";
import { SkeletonData, Skeleton, applyAnimation, MixBlend, boxKind, overlaps } from "../osteon.js";

let checks = 0, failures = 0;
function check(what, ok) { checks++; if (!ok) { failures++; console.log("  FAIL " + what); } }
function near(what, want, got) { check(`${what}: expected ${want} got ${got}`, Math.abs(want - got) < 1e-3); }

// The rig (runtimes/tests/boxes/rig.json, shared with the other runtimes' box tests): root at (100, 0); arm rotated 90
// degrees (pointing up). fist: hit_fist on the arm, shown on frames 2..3 of "punch"; hurt_body: a box named "body" on a slot
// with the hurt_ prefix; plain: a box without a prefix.
const rect = (x0, y0, x1, y1) => [x0, y0, x0, y1, x1, y1, x1, y0];
const rigPath = new URL("../../tests/boxes/rig.json", import.meta.url);
const data = SkeletonData.fromJson(readFileSync(rigPath, "utf8"));
for (const w of data.warnings) console.log("warning: " + w);
const sk = new Skeleton(data);
sk.updateCache();
sk.setToSetupPose();
sk.updateWorldTransform();

check("three boxes in the setup pose", sk.getBoxes().length === 3);
const hits = sk.getBoxes("hit_");
check("one hitbox", hits.length === 1);
if (hits.length === 1) {
  const h = hits[0];
  check("hitbox fields", h.name === "hit_fist" && h.slot === 0 && h.kind === "hit" && h.polygon.length === 8);
  // Bone-local (40, -5) is world (105, 40); (60, 5) is (95, 60).
  near("corner 0 x", 105, h.polygon[0]); near("corner 0 y", 40, h.polygon[1]);
  near("corner 2 x", 95, h.polygon[4]); near("corner 2 y", 60, h.polygon[5]);
}
const hurts = sk.getBoxes("HURT_");
check("hurtbox by its slot's prefix", hurts.length === 1 && hurts[0].kind === "hurt" && hurts[0].name === "body");
check("plain box has no kind", sk.getBoxes().some((b) => b.name === "plain" && b.kind === ""));
check("the hitbox overlaps the hurtbox", overlaps(hits[0].polygon, hurts[0].polygon));

// The punch keys the fist on for frames 2 and 3.
const fistAt = (frame) => {
  sk.setToSetupPose();
  applyAnimation(data.animations[data.findAnimation("punch")], sk, -1, frame / 30, false, [], 1, MixBlend.SETUP);
  sk.updateWorldTransform();
  return sk.getBoxes("hit_").length;
};
check("punch frames", fistAt(1) === 0 && fistAt(2) === 1 && fistAt(3) === 1 && fistAt(4) === 0);

// boxKind and overlaps on their own.
check("boxKind", boxKind("hit_a") === "hit" && boxKind("Hurt_b") === "hurt" && boxKind("PUSH_c") === "push" && boxKind("hitbox") === "");
const a = rect(0, 0, 10, 10);
check("overlap", overlaps(a, rect(5, 5, 15, 15)));
check("apart", !overlaps(a, rect(11, 0, 20, 10)));
check("touching", overlaps(a, rect(10, 0, 20, 10)));
check("apart along a diagonal", !overlaps([0, 12, 12, 0, 12, 12], [0, 0, 5.9, 0, 0, 5.9]));
check("degenerate", !overlaps(a, []) && !overlaps([1, 2], a));

console.log(`${checks} checks, ${failures} failures`);
process.exit(failures ? 1 : 0);
