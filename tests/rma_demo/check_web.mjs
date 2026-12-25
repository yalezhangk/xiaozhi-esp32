import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
import path from 'node:path';

const root = path.resolve('dist/rma_demo_web');
const app = { innerHTML: '', insertAdjacentHTML(_position, html) { this.innerHTML += html; } };
const button = { onclick: null };
globalThis.document = {
  querySelector: selector => selector === '#app' ? app : button,
  documentElement: { lang: 'zh-CN' },
};
globalThis.location = { search: '?s=thermal&k=42&lang=zh-CN' };
globalThis.fetch = async url => {
  const data = await fs.readFile(path.join(root, url.replace(/^\.\//, '')), 'utf8');
  return { ok: true, json: async () => JSON.parse(data), text: async () => data };
};

await import('../../dist/rma_demo_web/app.mjs');
assert.equal((app.innerHTML.match(/class="card /g) ?? []).length, 3);
assert.match(app.innerHTML, /C 相电缆头/);
assert.match(app.innerHTML, /温升/);
assert.match(app.innerHTML, /class="score">97</);
assert.doesNotMatch(app.innerHTML, /PIX|T08/);
assert.match(app.innerHTML, /1\/0/);
assert.match(app.innerHTML, /平均局放.*预警/);
assert.doesNotMatch(app.innerHTML, /card alarm/);
button.onclick();
assert.equal(document.documentElement.lang, 'en');
assert.match(app.innerHTML, /Phase C cable termination/);
assert.match(app.innerHTML, /Active warnings \/ alarms/);
console.log('PASS: RMA mobile page uses three cable phases, one warning and no alarms, and both languages');
