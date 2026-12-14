import { parseRoute, routeHref, loadData, loadAggregate, measured, activeAlarms, mediaPath } from './data.mjs';
import { icons } from './home-assets.mjs';

const app = document.querySelector('#app');
const langButton = document.querySelector('#language');
const text = {
  'zh-CN': { home: '设备概览', nameplate: '电子铭牌', monitoring: '运行监测', history: '历史趋势', alarms: '告警与诊断', reports: '运维报告', maintenance: '维护记录', documents: '产品资料', snapshot: '数据时刻', health: '整柜健康指数', localAlarm: '局部温升告警', noAlarm: '当前无活动告警', temperature: '温度', rise: '温升', threshold: '动态阈值', expected: '预期温度', pd: '局部放电', life: '剩余电寿命', point: '测温点', back: '返回概览', available: '暂未提供', allPoints: '全部测温点', day: '日', week: '周', month: '月', normal: '常规场景', thermal: '温升场景', sample: '历史统计', avg: '平均', max: '最高', min: '最低' },
  en: { home: 'Overview', nameplate: 'Nameplate', monitoring: 'Monitoring', history: 'History', alarms: 'Alarms & diagnosis', reports: 'Reports', maintenance: 'Maintenance', documents: 'Documents', snapshot: 'Data time', health: 'Overall health index', localAlarm: 'Local temperature alarm', noAlarm: 'No active alarms', temperature: 'Temperature', rise: 'Temperature rise', threshold: 'Dynamic threshold', expected: 'Expected temperature', pd: 'Partial discharge', life: 'Electrical life remaining', point: 'Sensor', back: 'Back to overview', available: 'Not provided', allPoints: 'All temperature points', day: 'Day', week: 'Week', month: 'Month', normal: 'Normal scene', thermal: 'Thermal scene', sample: 'Historical aggregate', avg: 'Average', max: 'Maximum', min: 'Minimum' },
};
const esc = value => String(value ?? '').replace(/[&<>"']/g, char => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[char]);
const fmt = (value, digits = 1) => value == null ? '—' : Number(value).toFixed(digits);
const time = (seconds, lang = 'zh-CN') => new Intl.DateTimeFormat(lang === 'en' ? 'en-GB' : 'zh-CN', { timeZone: 'Asia/Shanghai', year: 'numeric', month: '2-digit', day: '2-digit', hour: '2-digit', minute: '2-digit', hour12: false }).format(new Date(seconds * 1000));
const date = (seconds, lang = 'zh-CN') => new Intl.DateTimeFormat(lang === 'en' ? 'en-GB' : 'zh-CN', { timeZone: 'Asia/Shanghai', month: '2-digit', day: '2-digit' }).format(new Date(seconds * 1000));
const heading = (route, title, note = '') => `<div class="page-heading"><a class="back" href="${esc(routeHref(route, { page: 'home' }))}">← ${esc(text[route.lang].back)}</a><h1>${esc(title)}</h1>${note ? `<p>${esc(note)}</p>` : ''}</div>`;
const metric = (label, value, unit = '') => `<div class="metric"><span>${esc(label)}</span><strong>${esc(value)}<small>${esc(unit)}</small></strong></div>`;
const pointName = (data, route, id) => {
  const point = data.inventory.points.find(item => item.id === id);
  return point ? `${point.phase} ${route.lang === 'en' ? point.en : point['zh-CN']}` : id;
};
const measure = (data, module, field, digits = 1) => fmt(measured(data, module, field), digits);

function shell(route, data, content) {
  const t = text[route.lang];
  const isHome = route.page === 'home';
  document.body.classList.toggle('passport-home', isHome);
  document.querySelector('#home-styles').media = isHome ? 'all' : 'not all';
  app.classList.toggle('page', isHome);
  document.documentElement.lang = route.lang;
  document.title = `${t[route.page]} · PIX`;
  document.querySelector('#version').textContent = `v9 · ${data.current.device_id}`;
  langButton.textContent = route.lang === 'zh-CN' ? 'EN' : '中文';
  langButton.onclick = () => { location.href = routeHref(route, { lang: route.lang === 'zh-CN' ? 'en' : 'zh-CN' }); };
  app.innerHTML = `${isHome ? '' : `<div class="meta"><span class="tag">${esc(data.current.device_id)}</span><span>${esc(t.snapshot)} · ${esc(time(data.current.as_of, route.lang))}</span></div>`}${content}`;
  if (isHome) {
    const dialog = app.querySelector('#home-menu-dialog');
    app.querySelector('.menu').addEventListener('click', () => dialog.showModal());
    app.querySelector('.close').addEventListener('click', () => dialog.close());
    app.querySelector('#home-language').addEventListener('click', () => {
      location.href = routeHref(route, { lang: route.lang === 'zh-CN' ? 'en' : 'zh-CN' });
    });
  }
}

function home(route, data) {
  const t = text[route.lang];
  const alarms = activeAlarms(data);
  const temp = measure(data, 'thermal', 'T08.temperature_c');
  const rise = measure(data, 'thermal', 'T08.rise_k');
  const threshold = measure(data, 'thermal', 'T08.threshold_c');
  const spec = `${data.info.fields.rated_voltage_kv.value} kV / ${data.info.fields.rated_current_a.value} A`;
  const en = route.lang === 'en';
  const icon = id => `<svg class="ico"><use href="#i-${id}"/></svg>`;
  const homeNav = [
    ['nameplate', 'nameplate', 'Nameplate'], ['monitoring', 'temp', 'Monitoring'],
    ['history', 'chart', 'History'], ['reports', 'report', 'Reports'],
    ['maintenance', 'wrench', 'Maintenance'], ['documents', 'book', 'Documents'],
  ];
  const nav = ([page, symbol, english]) => `<a class="nav-item" href="${esc(routeHref(route, { page }))}">${icon(symbol)}<span class="nav-text"><strong>${esc(t[page])}</strong><span>${esc(en ? text['zh-CN'][page] : english)}</span></span>${icon('chevron')}</a>`;
  const warning = alarms.length ? (en ? 'T08 temperature rise alarm' : 'T08 温升告警') : t.noAlarm;
  const detail = en
    ? `B phase lower breaker arm · rise ${rise} K · limit ${threshold} °C`
    : `B 相断路器下触臂 · 温升 ${rise} K · 阈值 ${threshold} °C`;
  return `${icons}
    <header class="brandbar"><div class="brand">Schneider Electric<sup>®</sup></div><button class="menu" type="button" aria-label="${en ? 'Open menu' : '打开菜单'}">${icon('menu')}</button></header>
    <section class="heading"><h1>PIX Digital Passport</h1><p class="subtitle">${en ? 'Digital equipment record' : '数字化设备档案'}</p></section>
    <section class="card device" aria-label="${en ? 'Equipment' : '设备信息'}"><img class="device-image" src="./assets/pix-cabinet.webp" alt="PIX ${en ? 'switchgear illustration' : '中压开关柜产品示意图'}"><div class="device-info"><div class="device-id">${esc(data.current.device_id)}</div><div class="spec">${esc(spec)}</div><div class="status"><span class="dot"></span><span>${esc(t.snapshot)} · ${esc(time(data.current.as_of, route.lang))}</span></div></div></section>
    <section class="card health" aria-label="${esc(t.health)}"><div class="health-top"><div class="ring"><svg viewBox="0 0 100 100" aria-hidden="true"><defs><linearGradient id="ring-gradient" x1="0" y1="0" x2="1" y2="1"><stop offset="0%" stop-color="#009a40"/><stop offset="100%" stop-color="#59c93c"/></linearGradient></defs><circle cx="50" cy="50" r="42" stroke="#e0e7e2" stroke-width="10" fill="none"/><circle cx="50" cy="50" r="42" pathLength="100" stroke="url(#ring-gradient)" stroke-width="10" stroke-linecap="round" stroke-dasharray="${esc(data.current.health.index)} 100" fill="none"/></svg><div class="ring-value"><strong>${esc(data.current.health.index)}</strong><span>/100</span></div></div><div class="health-info"><h2>${en ? 'Equipment health overview' : '设备健康概览'}</h2><div class="warning">${icon('alert')}<span>${esc(warning)}</span></div><div class="data-note">${esc(detail)}</div></div></div>
      <div class="metrics"><div class="metric">${icon('temp')}<div><div class="metric-label">${en ? 'Contact temperature' : '触头温度'}</div><div class="metric-value">${esc(temp)} <small>°C</small></div></div></div><div class="metric">${icon('wave')}<div><div class="metric-label">${esc(t.pd)}</div><div class="metric-value">${esc(measure(data, 'pd', 'B.amplitude_pc'))} <small>pC</small></div></div></div><div class="metric">${icon('battery')}<div><div class="metric-label">${esc(t.life)}</div><div class="metric-value">${esc(measure(data, 'breaker_life', 'remaining_pct', 3))}<small>%</small></div></div></div></div></section>
    <nav class="nav-grid" aria-label="${en ? 'Equipment sections' : '设备功能'}">${homeNav.map(nav).join('')}</nav>
    <a class="card diagnosis" href="${esc(routeHref(route, { page: 'alarms' }))}">${icon('bot')}<div class="section-content"><div class="section-title">${en ? 'Alarm & diagnosis' : 'AI 智能诊断'}</div><div class="event">${icon('alert')}<span>${esc(warning)}</span></div><div class="detail">${esc(alarms.length ? (en ? 'Inspect load and connection conditions.' : '建议核查负荷及连接状态。') : (en ? 'No active alarms in this snapshot.' : '当前快照无活动告警。'))}</div></div>${icon('chevron')}</a>
    <a class="card report" href="${esc(routeHref(route, { page: 'reports' }))}">${icon('report')}<div class="section-content"><div class="section-title">${en ? 'Latest report summary' : '最新运维报告'}</div><div class="report-name">${en ? 'November 2026 equipment summary' : '2026年11月设备摘要'}</div><div class="detail">${en ? 'View summary' : '查看摘要'}</div></div>${icon('chevron')}</a>
    <footer class="footer">PIX Digital Passport</footer>
    <dialog id="home-menu-dialog" aria-label="${en ? 'Menu' : '设备功能'}"><h2>${en ? 'Equipment sections' : '设备功能'}</h2><div class="menu-list">${[...homeNav, ['alarms', 'alert', 'Alarms']].map(([page]) => `<a href="${esc(routeHref(route, { page }))}">${esc(t[page])}</a>`).join('')}<button id="home-language" type="button">${en ? '切换中文' : 'Switch to English'}</button></div><button class="close" type="button">${en ? 'Close' : '关闭'}</button></dialog>`;
}

function nameplate(route, data) {
  const labels = { cabinet_type: ['柜型', 'Cabinet type'], rated_voltage_kv: ['额定电压', 'Rated voltage'], rated_current_a: ['额定电流', 'Rated current'], rated_frequency_hz: ['额定频率', 'Rated frequency'], short_time_withstand_ka: ['额定短时耐受电流', 'Short-time withstand current'], short_time_duration_s: ['短时耐受时间', 'Short-time duration'], power_frequency_withstand_kv: ['工频耐受电压', 'Power-frequency withstand'], lightning_impulse_withstand_kv: ['雷电冲击耐受电压', 'Lightning impulse withstand'], manufactured_on: ['制造日期', 'Manufactured on'], commissioned_on: ['投运日期', 'Commissioned on'], serial_number: ['序列号', 'Serial number'], manufacturer: ['制造商', 'Manufacturer'], ip: ['防护等级', 'IP rating'], iac: ['内部电弧等级', 'IAC'], lsc: ['运行连续性', 'LSC'], partition_class: ['隔室类别', 'Partition class'] };
  const units = { rated_voltage_kv: ' kV', rated_current_a: ' A', rated_frequency_hz: ' Hz', short_time_withstand_ka: ' kA', short_time_duration_s: ' s', power_frequency_withstand_kv: ' kV', lightning_impulse_withstand_kv: ' kV' };
  return heading(route, text[route.lang].nameplate, data.current.device_id) + `<section class="panel info-list">${Object.entries(labels).map(([key, label]) => { const field = data.info.fields[key]; const value = field?.value == null || field.value === 'PENDING' ? text[route.lang].available : String(field.value) + (units[key] ?? ''); return `<div><span>${esc(label[route.lang === 'en' ? 1 : 0])}</span><strong>${esc(value)}</strong></div>`; }).join('')}</section><p class="footnote">${esc(route.lang === 'en' ? 'Nameplate fields are pending approval. Verify against the physical equipment before use.' : '铭牌字段尚待核对；正式使用前请对照实物确认。')}</p>`;
}

function monitoring(route, data) {
  const t = text[route.lang];
  const id = route.p;
  const point = pointName(data, route, id);
  const rows = data.inventory.points.map(item => `<a class="point-row ${item.id === id ? 'selected' : ''}" href="${esc(routeHref(route, { p: item.id }))}"><span><b>${esc(item.id)}</b> ${esc(pointName(data, route, item.id))}</span><strong>${esc(measure(data, 'thermal', `${item.id}.temperature_c`))} °C</strong></a>`).join('');
  return heading(route, t.monitoring, `${id} · ${point}`) + `<section class="focus ${activeAlarms(data).some(item => item.data.point_id === id) ? 'focus-alert' : ''}"><div class="eyebrow">${esc(id)} / ${esc(t.temperature)}</div><div class="focus-number">${esc(measure(data, 'thermal', `${id}.temperature_c`))}<small>°C</small></div><div class="focus-grid">${metric(t.rise, measure(data, 'thermal', `${id}.rise_k`), ' K')}${metric(t.threshold, measure(data, 'thermal', `${id}.threshold_c`), ' °C')}${metric(t.expected, measure(data, 'thermal', `${id}.expected_c`), ' °C')}${metric(route.lang === 'en' ? 'Current' : '电流', measure(data, 'thermal', `${id}.current_a`), ' A')}</div></section>
    <div class="section-label">${esc(t.allPoints)}</div><section class="panel point-list">${rows}</section>
    <div class="section-label">${esc(route.lang === 'en' ? 'Other measurements' : '其他监测量')}</div><section class="panel metric-list">${metric(route.lang === 'en' ? 'Ambient temperature' : '环境温度', measure(data, 'environment', 'ambient_c'), ' °C')}${metric(route.lang === 'en' ? 'Humidity' : '湿度', measure(data, 'environment', 'humidity_pct'), ' %')}${metric(route.lang === 'en' ? 'B phase current' : 'B 相电流', measure(data, 'electrical', 'current_B_a'), ' A')}${metric(t.pd + ' B', measure(data, 'pd', 'B.amplitude_pc'), ' pC')}${metric(t.life, measure(data, 'breaker_life', 'remaining_pct', 3), ' %')}</section>`;
}

function sparkline(values) {
  if (!values.length) return '';
  const min = Math.min(...values), max = Math.max(...values);
  const points = values.map((v, i) => `${(i / Math.max(values.length - 1, 1) * 300).toFixed(1)},${(90 - (v - min) / (max - min || 1) * 80).toFixed(1)}`).join(' ');
  return `<svg class="trend" viewBox="0 0 300 100" role="img" aria-label="Temperature trend"><path d="M0 90 H300" class="axis"/><polyline points="${points}" fill="none" stroke="currentColor" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round"/></svg>`;
}

async function history(route, data) {
  const t = text[route.lang];
  const period = new URLSearchParams(location.search).get('period') ?? 'daily';
  if (!['daily', 'weekly', 'monthly'].includes(period)) throw new Error('无效统计周期');
  const aggregates = await loadAggregate(route, period);
  const field = `${route.p}.temperature_c`;
  const rows = aggregates.filter(row => row.metrics[field]?.count).slice(period === 'daily' ? -14 : period === 'weekly' ? -12 : -6);
  const values = rows.map(row => row.metrics[field].sum / row.metrics[field].count / 10);
  const active = rows.at(-1)?.metrics[field];
  const href = p => { const url = new URL(routeHref(route, { page: 'history' }), location.href); url.searchParams.set('period', p); return url.pathname + url.search; };
  return heading(route, t.history, `${route.p} · ${pointName(data, route, route.p)}`) + `<div class="tabs">${[['daily', t.day], ['weekly', t.week], ['monthly', t.month]].map(([p, label]) => `<a class="${period === p ? 'active' : ''}" href="${esc(href(p))}">${esc(label)}</a>`).join('')}</div><section class="panel history-panel"><div class="eyebrow">${esc(t.sample)} / ${esc(t.temperature)}</div>${sparkline(values)}<div class="chart-ends"><span>${rows.length ? esc(date(rows[0].start, route.lang)) : ''}</span><span>${rows.length ? esc(date(rows.at(-1).start, route.lang)) : ''}</span></div><div class="summary-grid">${metric(t.avg, active ? fmt(active.sum / active.count / 10) : '—', ' °C')}${metric(t.max, active ? fmt(active.max / 10) : '—', ' °C')}${metric(t.min, active ? fmt(active.min / 10) : '—', ' °C')}</div></section><p class="footnote">${esc(route.lang === 'en' ? 'Historical aggregates use 15-minute samples. The selected snapshot does not change history.' : '历史统计来自每 15 分钟采样；所选快照不会改变历史数据。')}</p>`;
}

function alarmsPage(route, data) {
  const t = text[route.lang];
  const active = activeAlarms(data);
  const cards = active.map(item => `<article class="event-card"><div class="event-top"><b>${esc(item.data.point_id)}</b><span class="pill warn">${esc(t.localAlarm)}</span></div><h2>${esc(pointName(data, route, item.data.point_id))}</h2><p>${esc(t.temperature)} ${esc(fmt(item.data.value / item.data.scale))} °C · ${esc(t.threshold)} ${esc(fmt(item.data.threshold / item.data.scale))} °C</p><small>${esc(item.id)} · ${esc(time(item.timestamp, route.lang))}</small></article>`).join('');
  return heading(route, t.alarms, `${active.length} ${route.lang === 'en' ? 'active' : '条活动告警'}`) + (cards || `<div class="empty">${esc(t.noAlarm)}</div>`) + `<section class="panel note"><h2>${esc(route.lang === 'en' ? 'Assessment' : '诊断说明')}</h2><p>${esc(route.lang === 'en' ? 'The overall health index is 98. Inspect the T08 connection and load conditions using qualified personnel.' : '整柜健康指数为 98。T08 局部温升需由具备资质的人员核查连接及负荷情况。')}</p></section>`;
}

async function reports(route, data) {
  const t = text[route.lang];
  const cards = data.reports.map(item => `<article class="report-card"><div class="eyebrow">${esc(item.id)}</div><h2>${esc(item.id.endsWith('abnormal') ? (route.lang === 'en' ? 'Abnormal event summary' : '异常事件摘要') : item.id.endsWith('half-year') ? (route.lang === 'en' ? 'Half-year summary' : '半年汇总') : item.id.slice(-7))}</h2><p>${esc(time(item.start, route.lang))} – ${esc(time(item.end, route.lang))}</p><div class="report-count">${esc(route.lang === 'en' ? 'Alarm events' : '告警事件')} <strong>${item.event_ids.alarm.length}</strong></div></article>`).join('');
  const media = await Promise.all(data.media.map(async item => {
    const path = mediaPath(data, item);
    const response = await fetch(path);
    if (!response.ok) throw new Error(`读取媒体失败：${item.id}`);
    const content = await response.json();
    let figure = '';
    if (item.kind === 'waveform') {
      const samples = content.channels?.[0]?.samples ?? [];
      figure = sparkline(samples);
    } else if (item.kind === 'prpd') {
      const points = content.points ?? [];
      const maximum = Math.max(1, ...points.map(point => point[1]));
      figure = `<svg class="trend prpd" viewBox="0 0 300 100" role="img" aria-label="PRPD ${esc(item.phase)}">${points.map(point => `<circle cx="${fmt(point[0] / 360 * 290 + 5, 1)}" cy="${fmt(90 - point[1] / maximum * 75, 1)}" r="${Math.min(5, Math.max(2, point[2] / 5))}"/>`).join('')}</svg>`;
    }
    return `<article class="media-card"><div class="eyebrow">${esc(item.kind.toUpperCase())}${item.phase ? ` · ${esc(item.phase)}` : ''}</div>${figure}<a class="media-link" href="${esc(path)}" target="_blank" rel="noopener">${esc(route.lang === 'en' ? 'View source data' : '查看原始数据')} ↗</a></article>`;
  }));
  return heading(route, t.reports, `${data.reports.length} ${route.lang === 'en' ? 'summaries' : '份摘要'}`) + cards + `<div class="section-label">${esc(route.lang === 'en' ? 'Waveform & PRPD data' : '波形与 PRPD 数据')}</div>${media.join('') || `<div class="empty">${esc(t.available)}</div>`}<p class="footnote">${esc(route.lang === 'en' ? 'Approved PDF reports are not provided.' : '数据包未提供经批准的 PDF 报告。')}</p>`;
}

function maintenance(route, data) {
  const t = text[route.lang];
  return heading(route, t.maintenance) + (data.maintenance.length ? data.maintenance.map(item => `<article class="event-card"><div class="eyebrow">${esc(item.id)}</div><h2>${esc(route.lang === 'en' ? 'Inspection record' : '巡检记录')}</h2><p>${esc(time(item.timestamp, route.lang))}</p><small>${esc(item.data.status === 'completed' ? (route.lang === 'en' ? 'Completed' : '已完成') : item.data.status)}</small></article>`).join('') : `<div class="empty">${esc(t.available)}</div>`) + `<p class="footnote">${esc(route.lang === 'en' ? 'Record details are limited to the supplied data.' : '记录详情以数据包提供的字段为限。')}</p>`;
}

function documents(route, data) {
  return heading(route, text[route.lang].documents) + `<div class="empty">${esc(text[route.lang].available)}</div><p class="footnote">${esc(route.lang === 'en' ? 'No approved product documents are included in this data package.' : '当前数据包不含经批准的产品资料。')}</p>`;
}

async function main() {
  try {
    const route = parseRoute(location.search);
    const data = await loadData(route);
    const views = { home, nameplate, monitoring, history, alarms: alarmsPage, reports, maintenance, documents };
    shell(route, data, await views[route.page](route, data));
  } catch (error) {
    app.innerHTML = `<section class="error"><h1>页面无法显示</h1><p>${esc(error.message)}</p><a href="./">返回默认页面</a></section>`;
    console.error(error);
  }
}

main();
