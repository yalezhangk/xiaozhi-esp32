import { snapshot } from './snapshot.mjs';

const version = 'rma-demo-20261223-v12-cable3';
const root = `./versions/${version}/`;
const app = document.querySelector('#app');
const escapeHtml = value => String(value ?? '').replace(/[&<>"']/g, char => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[char]));
const read = async path => { const response = await fetch(root + path); if (!response.ok) throw new Error(path); return response.json(); };
const readLines = async path => { const response = await fetch(root + path); if (!response.ok) throw new Error(path); return (await response.text()).trim().split(/\r?\n/).filter(Boolean).map(JSON.parse); };
const format = value => (value / 10).toFixed(1);
const params = new URLSearchParams(location.search);
const scene = params.get('s') ?? 'thermal';
const tick = Number(params.get('k') ?? '0');
if (!['normal', 'thermal'].includes(scene) || !Number.isInteger(tick) || tick < 0 || tick > 2879 || (params.has('v') && params.get('v') !== version)) {
  throw new Error('无效场景、快照或数据版本');
}
let english = params.get('lang') === 'en';
const [baseline, settings, inventory, events, trend] = await Promise.all([
  read(`scenarios/${scene}/baseline.json`), read('config/settings.json'), read('config/inventory.json'),
  readLines(`scenarios/${scene}/events/alarm.jsonl`),
  read(`scenarios/${scene}/aggregates/thermal-monthly.json`),
]);
if (baseline.dataset_version !== version || inventory.points.length !== 3) throw new Error('RMA 数据版本不匹配');
const current = snapshot(baseline, settings, tick, english ? 'en' : 'zh-CN');
const active = events.filter(event => current.active_alarm_ids.includes(event.id) && event.data.status === 'active');
function chart() {
  const values = trend.map(row => row.metrics['T03.temperature_c']).filter(item => item?.count).map(item => item.sum / item.count / 10);
  if (!values.length) return '';
  const low = Math.min(...values), high = Math.max(...values);
  const points = values.map((value, index) => `${index * 300 / Math.max(1, values.length - 1)},${135 - (value - low) * 100 / Math.max(1, high - low)}`).join(' ');
  return `<svg viewBox="0 0 300 150" role="img" aria-label="C 相电缆头历史温度趋势"><line x1="0" y1="135" x2="300" y2="135"/><polyline points="${points}"/></svg>`;
}
function render() {
  const t = english ? {title:'Cable termination temperatures',health:'Health index',normal:'NORMAL',alarm:'ALARM',temperature:'Temperature',rise:'Rise',limit:'Limit',events:'Active alarms',history:'Phase C history',advice:'Have qualified personnel inspect the C phase cable termination and loading under approved procedures.',none:'No active alarms',scene:'Demo data'} : {title:'电缆头三相测温',health:'整柜健康指数',normal:'正常',alarm:'告警',temperature:'温度',rise:'温升',limit:'阈值',events:'活动告警',history:'C 相历史温度',advice:'建议由有资质人员按批准流程核查 C 相电缆头连接和负荷。',none:'当前无活动告警',scene:'演示数据'};
  const cards = inventory.points.map(item => {
    const id = item.id, data = current.data.thermal;
    const temperature = data[`${id}.temperature_c`], rise = data[`${id}.rise_k`];
    const threshold = data[`${id}.threshold_c`], ambient = data[`${id}.ambient_c`];
    const alarm = temperature > threshold || rise > threshold - ambient;
    return `<article class="card ${alarm ? 'alarm' : ''}"><div class="phase">${escapeHtml(english ? item.en : item['zh-CN'])}</div><div class="temperature">${format(temperature)} °C</div><div class="stats">${t.rise} ${format(rise)} K<br>${t.limit} ${format(threshold)} °C</div><span class="badge">${alarm ? t.alarm : t.normal}</span></article>`;
  }).join('');
  const alarmRows = active.map(event => `<li><strong>${escapeHtml(event.data.field === 'T03.rise_k' ? t.rise : t.temperature)} · ${escapeHtml(event.data.point_id)}</strong> ${format(event.data.value)} / ${format(event.data.threshold)} ${event.data.field === 'T03.rise_k' ? 'K' : '°C'}</li>`).join('');
  app.innerHTML = `<header><div class="brand">Schneider Electric · RM AirSet</div><button id="language">${english ? '中文' : 'EN'}</button></header><h1>${t.title}</h1><p class="muted">${escapeHtml(current.device_id)} · 12 kV · ${t.scene} · ${new Date(current.as_of * 1000).toLocaleString(english ? 'en-GB' : 'zh-CN', {timeZone:'Asia/Shanghai'})}</p><section class="summary"><div><h2>${t.health}</h2><div class="muted">${active.length} ${t.events} · ${english ? 'Maximum' : '最高温度'} ${format(Math.max(...inventory.points.map(item => current.data.thermal[`${item.id}.temperature_c`])))} °C</div></div><div class="score">${current.health.index}</div></section><section class="grid">${cards}</section><section class="panel"><h2>${t.events}</h2><ul class="events">${alarmRows || `<li>${t.none}</li>`}</ul>${active.length ? `<p class="alarm-text">${t.advice}</p>` : ''}</section><section class="panel"><h2>${t.history}</h2>${chart()}</section>`;
  document.querySelector('#language').onclick = () => { english = !english; render(); };
  document.documentElement.lang = english ? 'en' : 'zh-CN';
}
render();
