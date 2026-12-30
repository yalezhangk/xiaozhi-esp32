import { snapshot } from './snapshot.mjs';

const version = 'rma-demo-20261230-v17-monitoring-categories';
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
const [baseline, settings, inventory, events, trend, info] = await Promise.all([
  read(`scenarios/${scene}/baseline.json`), read('config/settings.json'), read('config/inventory.json'),
  readLines(`scenarios/${scene}/events/alarm.jsonl`),
  read(`scenarios/${scene}/aggregates/thermal-monthly.json`),
  read('config/device_info.json'),
]);
if (baseline.dataset_version !== version || inventory.points.length !== 3) throw new Error('RM AirSet 数据版本不匹配');
const current = snapshot(baseline, settings, tick, english ? 'en' : 'zh-CN');
const active = events.filter(event => current.active_alarm_ids.includes(event.id) && event.data.status === 'active');
function chart() {
  const values = trend.map(row => row.metrics['T03.temperature_c']).filter(item => item?.count).map(item => item.sum / item.count / 10);
  if (!values.length) return '';
  const low = Math.min(...values), high = Math.max(...values);
  const points = values.map((value, index) => `${index * 300 / Math.max(1, values.length - 1)},${135 - (value - low) * 100 / Math.max(1, high - low)}`).join(' ');
  return `<svg viewBox="0 0 300 150" role="img" aria-label="C 相电缆头历史温度趋势"><line x1="0" y1="135" x2="300" y2="135"/><polyline points="${points}"/></svg>`;
}
function nameplate() {
  const rows = [
    ['cabinet_type', '型号', 'Model', ''],
    ['description_en', '英文描述', 'Description', ''],
    ['manufactured_on', '制造年月', 'Manufactured', ''],
    ['rated_voltage_kv', '额定电压 Ur', 'Rated voltage Ur', ' kV'],
    ['rated_current_a', '额定电流 Ir', 'Rated current Ir', ' A'],
    ['rated_frequency_hz', '额定频率', 'Rated frequency', ' Hz'],
    ['power_frequency_withstand_kv', '额定工频耐受电压（50Hz/1min）', 'Power-frequency withstand voltage (50Hz/1min)', ' kV'],
    ['lightning_impulse_withstand_kv', '额定雷电冲击峰值耐受电压（1.2/50μs）', 'Lightning impulse withstand voltage (1.2/50μs)', ' kV'],
    ['short_circuit_breaking_current_ka', '短时短路开断电流', 'Short-circuit breaking current', ' kA'],
    ['peak_making_current_ka', '主开关和接地开关峰值关合电流', 'Main and earthing switch peak making current', ' kA'],
    ['short_time_withstand_ka', '额定短时耐受电流', 'Rated short-time withstand current', ' kA'],
    ['short_time_duration_s', '短时耐受时间', 'Short-time duration', ' s'],
    ['peak_withstand_current_ka', '额定峰值耐受电流', 'Rated peak withstand current', ' kA'],
    ['annual_gas_leakage_rate_pct', '气体年泄漏率', 'Annual gas leakage rate', '%'],
    ['internal_arc_class', '内部电弧等级', 'Internal arc classification', ''],
    ['internal_arc_current_ka', '内部电弧耐受电流', 'Internal arc withstand current', ' kA'],
    ['internal_arc_duration_s', '内部电弧耐受时间', 'Internal arc duration', ' s'],
    ['mechanical_endurance_operations', '机械寿命', 'Mechanical endurance', english ? ' operations' : ' 次'],
    ['cable_charging_breaking_current_a', '额定电缆充电开断电流', 'Rated cable charging breaking current', ' A'],
    ['short_circuit_breaking_operations', '额定短路开断次数', 'Rated short-circuit breaking operations', english ? ' operations' : ' 次'],
    ['manufacturer', '制造商', 'Manufacturer', ''],
    ['commissioned_on', '投运日期', 'Commissioned on', ''],
    ['ip', '防护等级', 'IP rating', ''],
  ];
  return `<section class="panel"><h2>${english ? 'Electronic nameplate' : '电子铭牌'}</h2><dl>${rows.map(([key, zh, en, unit]) => {
    const value = info.fields[key]?.value;
    return `<dt>${escapeHtml(english ? en : zh)}</dt><dd>${escapeHtml(value == null ? '—' : String(value) + unit)}</dd>`;
  }).join('')}</dl></section>`;
}
function render() {
  const t = english ? {title:'RM AirSet monitoring',health:'Health index',normal:'NORMAL',alarm:'ALARM',temperature:'Temperature',rise:'Rise',limit:'Limit',events:'Active warnings / alarms',history:'Phase C history',advice:'Continue monitoring the phase C partial discharge trend and arrange further testing.',none:'No active alarms',scene:'Demo data'} : {title:'RM AirSet 状态监测',health:'整柜健康指数',normal:'正常',alarm:'告警',temperature:'温度',rise:'温升',limit:'阈值',events:'活动预警/告警',history:'C 相历史温度',advice:'建议持续关注 C 相局放变化趋势，并安排进一步检测。',none:'当前无活动告警',scene:'演示数据'};
  const cards = inventory.points.map(item => {
    const id = item.id, data = current.data.thermal;
    const temperature = data[`${id}.temperature_c`], rise = data[`${id}.rise_k`];
    const threshold = data[`${id}.threshold_c`], ambient = data[`${id}.ambient_c`];
    const alarm = temperature > threshold || rise > threshold - ambient;
    return `<article class="card ${alarm ? 'alarm' : ''}"><div class="phase">${escapeHtml(english ? item.en : item['zh-CN'])}</div><div class="temperature">${format(temperature)} °C</div><div class="stats">${t.rise} ${format(rise)} K<br>${t.limit} ${format(threshold)} °C</div><span class="badge">${alarm ? t.alarm : t.normal}</span></article>`;
  }).join('');
  const warningCount = active.filter(event => event.data.severity === 'warning').length;
  const alarmCount = active.length - warningCount;
  const alarmRows = active.map(event => {
    const evidence = event.data;
    const meanPd = evidence.field.endsWith('.mean_24h_pc');
    const label = meanPd ? (english ? 'Mean PD' : '平均局放') : evidence.field === 'T03.rise_k' ? t.rise : t.temperature;
    const level = evidence.severity === 'warning' ? (english ? 'Warning' : '预警') : t.alarm;
    const value = current.data[evidence.module]?.[evidence.field] ?? evidence.value;
    return `<li><strong>${escapeHtml(label)} · ${escapeHtml(evidence.point_id)} · ${level}</strong> ${format(value)} / ${format(evidence.threshold)} ${meanPd ? 'pC' : evidence.field === 'T03.rise_k' ? 'K' : '°C'}</li>`;
  }).join('');
  app.innerHTML = `<header><div class="brand">Schneider Electric · RM AirSet</div><button id="language">${english ? '中文' : 'EN'}</button></header><h1>${t.title}</h1><p class="muted">${escapeHtml(current.device_id)} · 12 kV · ${t.scene} · ${new Date(current.as_of * 1000).toLocaleString(english ? 'en-GB' : 'zh-CN', {timeZone:'Asia/Shanghai'})}</p><section class="summary"><div><h2>${t.health}</h2><div class="muted">${warningCount}/${alarmCount} ${t.events} · ${english ? 'Maximum' : '最高温度'} ${format(Math.max(...inventory.points.map(item => current.data.thermal[`${item.id}.temperature_c`])))} °C</div></div><div class="score">${current.health.index}</div></section><section class="grid">${cards}</section><section class="panel"><h2>${t.events}</h2><ul class="events">${alarmRows || `<li>${t.none}</li>`}</ul>${active.length ? `<p class="alarm-text">${t.advice}</p>` : ''}</section><section class="panel"><h2>${t.history}</h2>${chart()}</section>`;
  app.insertAdjacentHTML('beforeend', nameplate());
  document.querySelector('#language').onclick = () => { english = !english; render(); };
  document.documentElement.lang = english ? 'en' : 'zh-CN';
}
render();
