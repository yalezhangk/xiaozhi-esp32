import { snapshot } from './tools/pix_demo/snapshot.mjs';

export const VERSION = 'pix-demo-20261211-v9';
export const PAGES = ['home', 'nameplate', 'monitoring', 'history', 'alarms', 'reports', 'maintenance', 'documents'];
const ROOT = `./web/versions/${VERSION}/`;

export function parseRoute(search) {
  const params = new URLSearchParams(search);
  const allowed = new Set(['v', 's', 'k', 'lang', 'p', 'page', 'period']);
  for (const key of params.keys()) {
    if (!allowed.has(key) || params.getAll(key).length !== 1) throw new Error(`无效参数：${key}`);
  }
  const route = {
    v: params.get('v') ?? VERSION,
    s: params.get('s') ?? 'thermal',
    k: params.get('k') ?? '0',
    lang: params.get('lang') ?? 'zh-CN',
    p: params.get('p') ?? 'T08',
    page: params.get('page') ?? 'home',
  };
  if (route.v !== VERSION) throw new Error('不支持的数据版本');
  if (!['normal', 'thermal'].includes(route.s)) throw new Error('无效场景');
  if (!/^(0|[1-9]\d*)$/.test(route.k) || Number(route.k) > 2879) throw new Error('快照编号须为 0–2879 的整数');
  if (!['zh-CN', 'en'].includes(route.lang)) throw new Error('无效语言');
  if (!/^T(0[1-9]|1[0-2])$/.test(route.p)) throw new Error('无效测温点');
  if (!PAGES.includes(route.page)) throw new Error('无效页面');
  route.k = Number(route.k);
  return route;
}

export function routeHref(route, changes = {}) {
  const next = { ...route, ...changes };
  const params = new URLSearchParams({ v: next.v, s: next.s, k: String(next.k), lang: next.lang, p: next.p, page: next.page });
  return `./?${params}`;
}

async function readJson(path) {
  const response = await fetch(ROOT + path);
  if (!response.ok) throw new Error(`读取数据失败：${path} (${response.status})`);
  return response.json();
}

async function readJsonl(path) {
  const response = await fetch(ROOT + path);
  if (!response.ok) throw new Error(`读取数据失败：${path} (${response.status})`);
  const body = await response.text();
  return body.trim() ? body.trim().split(/\r?\n/).map(line => JSON.parse(line)) : [];
}

export async function loadData(route) {
  const scene = `scenarios/${route.s}/`;
  const [settings, schema, info, baseline, alarms, reports, media, maintenance, inventory] = await Promise.all([
    readJson('config/settings.json'), readJson('config/schema.json'), readJson('config/device_info.json'),
    readJson(`${scene}baseline.json`), readJsonl(`${scene}events/alarm.jsonl`),
    readJson(`${scene}reports/report_summary.json`), readJson(`${scene}media_index.json`),
    readJsonl(`${scene}events/maintenance.jsonl`), readJson('config/inventory.json'),
  ]);
  if (settings.dataset_version !== VERSION || baseline.dataset_version !== VERSION || baseline.scene_id !== route.s) {
    throw new Error('数据包版本或场景不一致');
  }
  const current = snapshot(baseline, settings, route.k, route.lang);
  if (alarms.some(item => item.scene_id !== route.s) || reports.some(item => item.scene_id !== route.s)) {
    throw new Error('事件或报告场景不一致');
  }
  return { settings, schema, info, baseline, current, alarms, reports, media, maintenance, inventory, root: ROOT, scene };
}

export async function loadAggregate(route, period) {
  if (!['daily', 'weekly', 'monthly'].includes(period)) throw new Error('无效统计周期');
  return readJson(`scenarios/${route.s}/aggregates/thermal-${period}.json`);
}

export function measured(data, module, field, snapshotData = data.current) {
  const raw = snapshotData.data[module]?.[field];
  if (raw == null || raw === data.schema.missing) return null;
  const def = data.schema.modules[module]?.find(item => item.name === field);
  if (!def) throw new Error(`缺少字段定义：${module}.${field}`);
  return raw / def.scale;
}

export function activeAlarms(data) {
  const ids = new Set(data.current.active_alarm_ids);
  return data.alarms.filter(item => ids.has(item.id) && item.data.status === 'active');
}

export function mediaPath(data, item) {
  if (!/^media\/[a-zA-Z0-9._-]+\.json$/.test(item.web_path)) throw new Error('无效媒体路径');
  return data.root + item.web_path;
}
