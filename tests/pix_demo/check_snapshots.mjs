import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import {snapshot} from "../../tools/pix_demo/snapshot.mjs";

const [root] = process.argv.slice(2);
const read = name => JSON.parse(fs.readFileSync(path.join(root, name), "utf8"));
const config = read("config/settings.json");
const vectors = read("golden_vectors.json");
for (const expected of vectors) {
  const baseline = read(`scenarios/${expected.scene_id}/baseline.json`);
  const actual = snapshot(baseline, config, expected.snapshot_id, expected.language);
  assert.deepEqual(actual, expected);
}
// Boundary and missing-value checks run independently of generated normal fixtures.
const baseline = read("scenarios/normal/baseline.json");
baseline.data.thermal["T08.temperature_c"] = -2147483648;
assert.equal(snapshot(baseline, config, 42, "en").data.thermal["T08.temperature_c"], -2147483648);
assert.throws(() => snapshot({}, config, -1, "en"), RangeError);
assert.throws(() => snapshot({}, config, 0, "fr"), RangeError);
console.log(`PASS: ${vectors.length} Python/JS full snapshots; missing/boundary checks`);
