import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import { parseRoute, routeHref, measured, activeAlarms, mediaPath, VERSION } from '../data.mjs';
import { snapshot } from '../tools/pix_demo/snapshot.mjs';

const root = new URL(`../web/versions/${VERSION}/`, import.meta.url);
const read = async path => JSON.parse(await readFile(fileURLToPath(new URL(path, root)), 'utf8'));

test('固定入口与参数严格校验', () => {
  assert.deepEqual(parseRoute(''), { v: VERSION, s: 'thermal', k: 0, lang: 'zh-CN', p: 'T08', page: 'home' });
  for (const query of ['?v=old', '?s=other', '?k=-1', '?k=2.5', '?k=2880', '?lang=fr', '?p=T13', '?page=bad', '?s=normal&s=thermal', '?x=1']) {
    assert.throws(() => parseRoute(query), query);
  }
  assert.equal(parseRoute(new URL(routeHref(parseRoute(''), { page: 'monitoring', k: 2 }), 'http://localhost/').search).k, 2);
});

test('v9 两场景基线、告警和缩放值一致', async () => {
  const [settings, schema, inventory] = await Promise.all([read('config/settings.json'), read('config/schema.json'), read('config/inventory.json')]);
  assert.equal(inventory.points.find(point => point.id === 'T08').phase, 'B');
  for (const scene of ['thermal', 'normal']) {
    const baseline = await read(`scenarios/${scene}/baseline.json`);
    const rawAlarms = (await readFile(fileURLToPath(new URL(`scenarios/${scene}/events/alarm.jsonl`, root)), 'utf8')).trim();
    const alarms = rawAlarms ? rawAlarms.split(/\r?\n/).map(JSON.parse) : [];
    const data = { schema, current: snapshot(baseline, settings, 0, 'zh-CN'), alarms, root: './web/versions/pix-demo-20261211-v9/' };
    assert.equal(data.current.health.index, 98);
    assert.equal(measured(data, 'thermal', 'T08.temperature_c'), scene === 'thermal' ? 61 : 36);
    assert.equal(activeAlarms(data).length, scene === 'thermal' ? 1 : 0);
    if (scene === 'thermal') {
      assert.equal(measured(data, 'thermal', 'T08.rise_k'), 37.1);
      assert.equal(measured(data, 'thermal', 'T08.threshold_c'), 48.3);
      assert.equal(activeAlarms(data)[0].id, 'thermal-alarm-0002');
    }
    const en = snapshot(baseline, settings, 2, 'en');
    const zh = snapshot(baseline, settings, 2, 'zh-CN');
    assert.equal(en.data.thermal['T08.temperature_c'], zh.data.thermal['T08.temperature_c']);
    assert.equal(en.health.index, zh.health.index);
  }
});

test('历史统计和媒体文件存在，媒体路径受限', async () => {
  const daily = await read('scenarios/thermal/aggregates/thermal-daily.json');
  assert.equal(daily.length, 183);
  assert.ok(daily.at(-1).metrics['T08.temperature_c'].count > 0);
  const media = await read('scenarios/thermal/media_index.json');
  for (const item of media) {
    const path = mediaPath({ root: './web/versions/pix-demo-20261211-v9/' }, item);
    assert.ok(path.includes(`/media/${item.id}.json`));
    assert.ok(await read(item.web_path));
  }
  assert.throws(() => mediaPath({ root: '' }, { web_path: '../secret' }));
});
