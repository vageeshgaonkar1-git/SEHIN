// ============================================================
//  SEHIN Multi-Page Dashboard — app.js (V2.1 Enhanced)
//  Supports both Stage 1 (firebase_logger.ino) & Stage 2
//  (firebase_client.cpp) schemas over Firebase RTDB + Demo Sim.
//  Includes Weekly/Hourly Trends Bar Chart, Solar/Wind Pie,
//  24h Harvest Heatmap, Hardware Lightbox, and True Liveness.
// ============================================================

const FB         = 'https://sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app';
const LIVE_URL   = `${FB}/sehin/node01/live.json`;
const LOG_URL    = `${FB}/sehin/node01/log.json`;
const RESET_URL  = `${FB}/sehin/node01/reset_energy.json`;
const CONFIG_URL = `${FB}/sehin/node01/config.json`;

const SOLAR_MAX = 1000;
const WIND_MAX  = 300;
const BATT_MIN  = 3.0;
const BATT_MAX  = 4.2;
const BATT_AH   = 2.2;          // Stage 1 tested 18650 cell (2200 mAh)
const MAX_PTS   = 60;
const MAX_ROWS  = 50;
const RING_CIRC = 2 * Math.PI * 62; // 389.56

const PAGE_META = {
  overview:   { title: 'System Overview',       sub: 'Live dual-source V/mA telemetry, animated power flow, and hardware blueprints' },
  harvesting: { title: 'Harvesting & Gimbal',   sub: 'Dual-axis solar tracker pose, VAWT rotor RPM, lux & rain protection' },
  battery:    { title: 'Battery & BMS',         sub: '18650 SOC fusion, 5-tier adaptive sleep ladder, and DS18B20 thermal guard' },
  analytics:  { title: 'Analytics & Trends',    sub: 'Weekly/hourly harvest bar trends, charging share pie, 24h profile & CSV logs' },
  controls:   { title: 'Control & Simulator',   sub: 'Remote Firebase commands, interactive viva overrides, and fault diagnostics' },
};

let g_mode          = 'live';
let g_scenario      = 'midday';
let g_customSim     = false;
let g_pollIntervalS = 10;
let g_pollTimer     = null;
let g_lastFreshMs      = 0;
let g_lastPacketSig    = '';
let g_forceSocPolicy   = false;
let g_effectivePollS   = 10;
let g_demoSeq       = 0;
let g_demoSolarMwh  = 655.0;
let g_demoWindMwh   = 18.4;

// Analytics visual state
let g_trendView     = 'weekly'; // 'weekly' | 'hourly'
let g_pieView       = 'energy'; // 'energy' | 'live'
let g_lastNorm      = null;
let g_peakSolarMa   = 0;
let g_peakWindMa    = 0;
let g_liveLogCache  = [];       // Normalized entries hydrated from /log.json

// Calibrated 7-day baseline for Demo Mode (anchored to Stage 1 measured 655 mWh sunny day)
const DEMO_WEEKLY = [
  { day: 'Mon', solar: 540, wind: 22 },
  { day: 'Tue', solar: 615, wind: 14 },
  { day: 'Wed', solar: 290, wind: 88 },
  { day: 'Thu', solar: 655, wind: 18 },
  { day: 'Fri', solar: 480, wind: 54 },
  { day: 'Sat', solar: 195, wind: 112 },
  { day: 'Sun', solar: 632, wind: 26 },
];

const DEMO_HOURLY = [
  { hr: '06h', s: 18,  w: 6  }, { hr: '08h', s: 64,  w: 8  },
  { hr: '10h', s: 145, w: 11 }, { hr: '12h', s: 215, w: 16 },
  { hr: '14h', s: 192, w: 22 }, { hr: '16h', s: 98,  w: 34 },
  { hr: '18h', s: 24,  w: 42 }, { hr: '20h', s: 0,   w: 28 },
];

const $  = id => document.getElementById(id);
const st = (id, v) => { const e = $(id); if (e) e.textContent = v; };
const sb = (id, pct, col) => {
  const e = $(id);
  if (!e) return;
  e.style.width = Math.min(100, Math.max(0, pct)) + '%';
  if (col) e.style.background = col;
};

// ── Lightbox Modal ──────────────────────────────────────────
function openLightbox(src, title) {
  const lb = $('imgLightbox');
  if (!lb) return;
  $('lightboxImg').src = src;
  st('lightboxTitle', title || 'Hardware Visual');
  lb.classList.add('open');
}

function closeLightbox() {
  const lb = $('imgLightbox');
  if (lb) lb.classList.remove('open');
}

document.addEventListener('keydown', e => {
  if (e.key === 'Escape') closeLightbox();
});

// ── Hash Router (Multi-Page Navigation) ─────────────────────
function navigate(page) {
  const target = PAGE_META[page] ? page : 'overview';
  if (window.location.hash !== `#/${target}`) {
    history.replaceState(null, '', `#/${target}`);
  }

  document.querySelectorAll('.page').forEach(p => p.classList.toggle('active', p.id === `page-${target}`));
  document.querySelectorAll('.nav-link').forEach(a => a.classList.toggle('active', a.dataset.page === target));

  st('pageTitle', PAGE_META[target].title);
  st('pageSubtitle', PAGE_META[target].sub);

  requestAnimationFrame(() => {
    [cPower, cCurrent, cVoltage, cBatt, cTrends, cSharePie].forEach(c => c && c.resize());
  });
}

function handleHashChange() {
  const raw = (window.location.hash || '#/overview').replace(/^#\/?/, '');
  navigate(raw || 'overview');
}
window.addEventListener('hashchange', handleHashChange);

// ── Chart.js Setup (4 Original Line Charts + New Bar & Pie) ─
const labels   = [];
const dSolar   = [], dWind   = [], dBatt  = [];
const dSolarMa = [], dWindMa = [];
const dSolarV  = [], dWindV  = [];
const dPlat38  = [], dCut33  = [];

const BASE_OPTS = {
  responsive: true,
  maintainAspectRatio: false,
  animation: { duration: 0 },
  plugins: { legend: { labels: { color: '#94a3b8', font: { size: 11 } } } },
  scales: {
    x: { ticks: { color: '#64748b', font: { size: 10 }, maxTicksLimit: 8 }, grid: { color: 'rgba(148,163,184,0.08)' } },
    y: { ticks: { color: '#64748b', font: { size: 10 } }, grid: { color: 'rgba(148,163,184,0.08)' } },
  },
};

const cPower = new Chart($('chartPower'), {
  type: 'line',
  data: {
    labels,
    datasets: [
      { label: 'Solar mW', data: dSolar, borderColor: '#facc15', backgroundColor: 'rgba(250,204,21,0.1)', fill: true, tension: 0.3, pointRadius: 2 },
      { label: 'Wind mW',  data: dWind,  borderColor: '#c084fc', backgroundColor: 'rgba(192,132,252,0.1)', fill: true, tension: 0.3, pointRadius: 2 },
    ],
  },
  options: BASE_OPTS,
});

const cCurrent = new Chart($('chartCurrent'), {
  type: 'line',
  data: {
    labels,
    datasets: [
      { label: 'Solar mA', data: dSolarMa, borderColor: '#facc15', backgroundColor: 'rgba(250,204,21,0.08)', fill: true, tension: 0.3, pointRadius: 2 },
      { label: 'Wind mA',  data: dWindMa,  borderColor: '#c084fc', backgroundColor: 'rgba(192,132,252,0.08)', fill: true, tension: 0.3, pointRadius: 2 },
    ],
  },
  options: BASE_OPTS,
});

const cVoltage = new Chart($('chartVoltage'), {
  type: 'line',
  data: {
    labels,
    datasets: [
      { label: 'Solar V', data: dSolarV, borderColor: '#eab308', backgroundColor: 'rgba(234,179,8,0.06)', tension: 0.3, pointRadius: 2 },
      { label: 'Wind V',  data: dWindV,  borderColor: '#a855f7', backgroundColor: 'rgba(168,85,247,0.06)', tension: 0.3, pointRadius: 2 },
    ],
  },
  options: BASE_OPTS,
});

const cBatt = new Chart($('chartBatt'), {
  type: 'line',
  data: {
    labels,
    datasets: [
      { label: 'V_batt',        data: dBatt,   borderColor: '#4ade80', backgroundColor: 'rgba(74,222,128,0.1)', fill: true, tension: 0.3, pointRadius: 2 },
      { label: '3.80V Plateau', data: dPlat38, borderColor: '#facc15', borderDash: [5, 5], borderWidth: 1.2, pointRadius: 0 },
      { label: '3.30V Cutoff',  data: dCut33,  borderColor: '#f87171', borderDash: [4, 4], borderWidth: 1.2, pointRadius: 0 },
    ],
  },
  options: {
    ...BASE_OPTS,
    scales: {
      x: BASE_OPTS.scales.x,
      y: { ...BASE_OPTS.scales.y, min: 3.0, max: 4.3 },
    },
  },
});

// NEW: Weekly / Hourly Harvest Trends Bar Chart
const cTrends = new Chart($('chartTrends'), {
  type: 'bar',
  data: {
    labels: [],
    datasets: [
      { label: 'Solar (mWh)', data: [], backgroundColor: 'rgba(250,204,21,0.82)', borderColor: '#facc15', borderWidth: 1, borderRadius: 5 },
      { label: 'Wind (mWh)',  data: [], backgroundColor: 'rgba(192,132,252,0.82)', borderColor: '#c084fc', borderWidth: 1, borderRadius: 5 },
    ],
  },
  options: {
    ...BASE_OPTS,
    scales: {
      x: { stacked: true, ticks: { color: '#94a3b8', font: { size: 10 } }, grid: { display: false } },
      y: { stacked: true, ticks: { color: '#64748b', font: { size: 10 } }, grid: { color: 'rgba(148,163,184,0.08)' } },
    },
  },
});

// NEW: Solar vs. Wind Charging Contribution Doughnut/Pie Chart
const cSharePie = new Chart($('chartSharePie'), {
  type: 'doughnut',
  data: {
    labels: ['Solar Charging', 'Wind Charging'],
    datasets: [{
      data: [97, 3],
      backgroundColor: ['#facc15', '#c084fc'],
      borderColor: '#0f172a',
      borderWidth: 3,
      hoverOffset: 6,
    }],
  },
  options: {
    responsive: true,
    maintainAspectRatio: false,
    cutout: '66%',
    animation: { duration: 250 },
    plugins: {
      legend: { display: false },
      tooltip: {
        callbacks: {
          label: ctx => ` ${ctx.label}: ${Number(ctx.raw).toFixed(2)} ${g_pieView === 'energy' ? 'mWh' : 'mW'}`,
        },
      },
    },
  },
});

function pushChart(n, customLabel = null) {
  labels.push(customLabel || new Date().toLocaleTimeString());
  dSolar.push(n.sMw);
  dWind.push(n.wMw);
  dBatt.push(n.bV);
  dSolarMa.push(n.sMa);
  dWindMa.push(n.wMa);
  dSolarV.push(n.sV);
  dWindV.push(n.wV);
  dPlat38.push(3.80);
  dCut33.push(3.30);

  if (labels.length > MAX_PTS) {
    [labels, dSolar, dWind, dBatt, dSolarMa, dWindMa, dSolarV, dWindV, dPlat38, dCut33].forEach(a => a.shift());
  }
  cPower.update('none');
  cCurrent.update('none');
  cVoltage.update('none');
  cBatt.update('none');
}

function resetBuffers() {
  [labels, dSolar, dWind, dBatt, dSolarMa, dWindMa, dSolarV, dWindV, dPlat38, dCut33].forEach(a => (a.length = 0));
  readings.length = 0;
  g_peakSolarMa = 0;
  g_peakWindMa  = 0;
  const tbody = $('readingsBody');
  if (tbody) tbody.innerHTML = '';
  [cPower, cCurrent, cVoltage, cBatt].forEach(c => c.update('none'));
}

// ── Trend Bar Chart, Pie Chart & 24h Heatmap Updaters ───────
function setTrendView(view) {
  g_trendView = view;
  $('btnTrendWeekly')?.classList.toggle('active', view === 'weekly');
  $('btnTrendHourly')?.classList.toggle('active', view === 'hourly');
  updateTrendsAndHeatmap();
}

function setPieView(view) {
  g_pieView = view;
  $('btnPieEnergy')?.classList.toggle('active', view === 'energy');
  $('btnPieLive')?.classList.toggle('active', view === 'live');
  if (g_lastNorm) updateSharePie(g_lastNorm);
}

function updateSharePie(n) {
  let sVal = g_pieView === 'energy' ? Math.max(0, n.sMwh) : Math.max(0, n.sMw);
  let wVal = g_pieView === 'energy' ? Math.max(0, n.wMwh) : Math.max(0, n.wMw);
  const total = sVal + wVal;
  const unit  = g_pieView === 'energy' ? 'mWh' : 'mW';

  if (total < 0.0001) {
    cSharePie.data.datasets[0].data = [1, 0];
    cSharePie.data.datasets[0].backgroundColor = ['rgba(148,163,184,0.2)', 'rgba(148,163,184,0.1)'];
    st('pieCenterVal', `0 ${unit}`);
    st('pieCenterLbl', 'No Input Yet');
    st('pieSolarPct', '0.0%');
    st('pieWindPct',  '0.0%');
  } else {
    const sPct = (sVal / total) * 100;
    const wPct = 100 - sPct;
    cSharePie.data.datasets[0].data = [Number(sVal.toFixed(3)), Number(wVal.toFixed(3))];
    cSharePie.data.datasets[0].backgroundColor = ['#facc15', '#c084fc'];
    st('pieCenterVal', `${total >= 10 ? total.toFixed(1) : total.toFixed(2)} ${unit}`);
    st('pieCenterLbl', g_pieView === 'energy' ? 'Total Charged' : 'Live Input');
    st('pieSolarPct', `${sPct.toFixed(1)}%`);
    st('pieWindPct',  `${wPct.toFixed(1)}%`);
  }
  cSharePie.update();
}

function updateTrendsAndHeatmap() {
  let bLabels = [], bSolar = [], bWind = [], subtitle = '';

  if (g_mode === 'demo') {
    if (g_trendView === 'weekly') {
      bLabels = DEMO_WEEKLY.map(d => d.day);
      bSolar  = DEMO_WEEKLY.map((d, i) => i === 6 ? Number((d.solar + (g_demoSolarMwh - 655)).toFixed(1)) : d.solar);
      bWind   = DEMO_WEEKLY.map((d, i) => i === 6 ? Number((d.wind  + (g_demoWindMwh  - 18.4)).toFixed(1)) : d.wind);
      subtitle = 'Demo 7-day insights calibrated to measured Stage 1 baseline (655 mWh peak day)';
    } else {
      bLabels = DEMO_HOURLY.map(h => h.hr);
      bSolar  = DEMO_HOURLY.map(h => h.s);
      bWind   = DEMO_HOURLY.map(h => h.w);
      subtitle = 'Demo intraday harvest curve (solar midday peak vs. evening wind gusts)';
    }
  } else {
    // Live mode: aggregate hydrated /log.json + current session samples
    const pool = g_liveLogCache.length ? g_liveLogCache : (g_lastNorm ? [g_lastNorm] : []);
    if (g_trendView === 'weekly') {
      if (pool.length > 1) {
        const winCount = Math.min(7, pool.length);
        const chunk = Math.max(1, Math.ceil(pool.length / winCount));
        for (let i = 0; i < winCount; i++) {
          const slice = pool.slice(i * chunk, (i + 1) * chunk);
          const avgS  = slice.length ? slice.reduce((a, x) => a + x.sMw, 0) / slice.length : 0;
          const avgW  = slice.length ? slice.reduce((a, x) => a + x.wMw, 0) / slice.length : 0;
          bLabels.push(`Win ${i + 1}`);
          bSolar.push(Number((avgS * (slice.length * g_pollIntervalS / 3600)).toFixed(2)));
          bWind.push(Number((avgW * (slice.length * g_pollIntervalS / 3600)).toFixed(2)));
        }
        subtitle = `Live Firebase /log.json (${pool.length} logged packets across ${winCount} session windows)`;
      } else {
        bLabels = ['Session'];
        bSolar  = [g_lastNorm ? Number(g_lastNorm.sMwh.toFixed(2)) : 0];
        bWind   = [g_lastNorm ? Number(g_lastNorm.wMwh.toFixed(2)) : 0];
        subtitle = 'Live session accumulator (collect more /log.json samples for trend windows)';
      }
    } else {
      // Hourly / recent bucket view from live readings
      const buckets = 8;
      const src = pool.slice(-64);
      const step = Math.max(1, Math.ceil(src.length / buckets));
      for (let i = 0; i < src.length; i += step) {
        const sl = src.slice(i, i + step);
        const avgS = sl.reduce((a, x) => a + x.sMw, 0) / sl.length;
        const avgW = sl.reduce((a, x) => a + x.wMw, 0) / sl.length;
        bLabels.push(`B${bLabels.length + 1}`);
        bSolar.push(Number(avgS.toFixed(1)));
        bWind.push(Number(avgW.toFixed(1)));
      }
      if (!bLabels.length) { bLabels = ['Now']; bSolar = [0]; bWind = [0]; }
      subtitle = 'Live session bucketed average power (mW) across recent Firebase samples';
    }
  }

  cTrends.data.labels = bLabels;
  cTrends.data.datasets[0].data = bSolar;
  cTrends.data.datasets[1].data = bWind;
  const unit = (g_mode === 'live' && g_trendView === 'hourly') ? 'mW' : 'mWh';
  cTrends.data.datasets[0].label = `Solar (${unit})`;
  cTrends.data.datasets[1].label = `Wind (${unit})`;
  cTrends.update();

  st('trendSourceSub', subtitle);

  // Compute Insight Chips
  let peakIdx = 0, peakVal = -1, totalSum = 0;
  for (let i = 0; i < bLabels.length; i++) {
    const sum = (bSolar[i] || 0) + (bWind[i] || 0);
    totalSum += sum;
    if (sum > peakVal) { peakVal = sum; peakIdx = i; }
  }
  st('insPeakBucket', peakVal > 0 ? `${bLabels[peakIdx]} (${peakVal.toFixed(1)} ${unit})` : '—');
  st('insWindowTotal', `${totalSum.toFixed(1)} ${unit}`);
  st('insPeakMa', `${g_peakSolarMa.toFixed(1)} / ${g_peakWindMa.toFixed(1)} mA`);

  renderHeatmap24();
}

function renderHeatmap24() {
  const wrap = $('heatmap24');
  if (!wrap) return;
  const curHr = new Date().getHours();
  const cells = [];

  for (let h = 0; h < 24; h++) {
    let sInt = 0, wInt = 0;
    if (g_mode === 'demo') {
      // Realistic Bengaluru solar curve (07:00–17:00) + afternoon/evening wind gusts
      if (h >= 7 && h <= 17) {
        sInt = Math.max(0, Math.sin(((h - 6) / 12) * Math.PI));
      }
      wInt = (h >= 15 && h <= 21) ? 0.45 + 0.25 * Math.sin(h) : 0.15;
    } else if (g_lastNorm && h === curHr) {
      sInt = Math.min(1, g_lastNorm.sMw / 250);
      wInt = Math.min(1, g_lastNorm.wMw / 80);
    }

    let bg = 'rgba(30, 41, 59, 0.45)';
    let title = `${String(h).padStart(2, '0')}:00 — Idle / Night`;
    if (sInt >= wInt && sInt > 0.08) {
      const a = (0.18 + sInt * 0.72).toFixed(2);
      bg = `rgba(250, 204, 21, ${a})`;
      title = `${String(h).padStart(2, '0')}:00 — Solar Dominant (${Math.round(sInt * 100)}% peak)`;
    } else if (wInt > 0.18) {
      const a = (0.18 + wInt * 0.72).toFixed(2);
      bg = `rgba(192, 132, 252, ${a})`;
      title = `${String(h).padStart(2, '0')}:00 — Wind Gust Window (${Math.round(wInt * 100)}%)`;
    }
    const outline = (h === curHr) ? 'outline:1.5px solid #22d3ee;' : '';
    cells.push(`<div class="hm-cell num" style="background:${bg};${outline}" title="${title}">${String(h).padStart(2, '0')}</div>`);
  }
  wrap.innerHTML = cells.join('');
  st('heatmapSummary', g_mode === 'demo' ? 'Peak Window: 11:00–15:00 (Solar) · 17:00–20:00 (Wind)' : `Live Hour Highlight: ${String(curHr).padStart(2, '0')}:00`);
}

// ── BMS & Schema Normalization ──────────────────────────────
function ocvToSoc(v) {
  const tbl = [[4.20, 100], [3.95, 75], [3.75, 50], [3.60, 25], [3.30, 0]];
  if (v >= 4.20) return 100;
  if (v <= 3.30) return 0;
  for (let i = 0; i < tbl.length - 1; i++) {
    const [vh, sh] = tbl[i], [vl, sl] = tbl[i + 1];
    if (v <= vh && v >= vl) return sl + ((v - vl) / (vh - vl)) * (sh - sl);
  }
  return 50;
}

function tierFromSoc(soc, v) {
  if (v > 0 && v < 3.30) return { num: 6, mode: 'HIBERNATE' };
  if (soc >= 80) return { num: 1, mode: 'FULL' };
  if (soc >= 50) return { num: 2, mode: 'NORMAL' };
  if (soc >= 30) return { num: 3, mode: 'ECO' };
  if (soc >= 15) return { num: 4, mode: 'LOW_POWER' };
  return { num: 5, mode: 'CRITICAL' };
}

function normalize(d) {
  const sV   = parseFloat(d.solar?.v  ?? d.power?.solar_v  ?? 0);
  const sMa  = parseFloat(d.solar?.ma ?? d.power?.solar_ma ?? 0);
  const sMw  = parseFloat(d.solar?.mw ?? d.power?.solar_mw ?? (sV * sMa));

  const wV   = parseFloat(d.wind?.v     ?? d.power?.wind_v     ?? 0);
  const wMa  = parseFloat(d.wind?.ma    ?? d.power?.wind_ma    ?? 0);
  const wMw  = parseFloat(d.wind?.mw    ?? d.power?.wind_mw    ?? (wV * wMa));
  const wRaw = parseFloat(d.wind?.raw_v ?? d.power?.wind_raw_v ?? 0);

  const bV       = parseFloat(d.battery?.v  ?? d.battery?.voltage_v  ?? 0);
  const bVmin    = parseFloat(d.battery?.v_min ?? bV);
  const bSag     = parseFloat(d.battery?.sag_v ?? Math.max(0, bV - bVmin));
  const bMa      = parseFloat(d.battery?.ma ?? d.battery?.current_ma ?? 0);
  const bPeakDis = parseFloat(d.battery?.peak_dis_ma ?? (bMa < 0 ? -bMa : 0));
  const bState   = d.battery?.state ?? (bMa > 5 ? 'charging' : bMa < -5 ? 'discharging' : 'idle');

  const soc         = d.battery?.soc_pct !== undefined ? parseFloat(d.battery.soc_pct) : ocvToSoc(bV);
  const coulombMah  = d.battery?.coulomb_mah !== undefined ? parseFloat(d.battery.coulomb_mah) : (BATT_AH * 1000 * soc / 100);
  const socSrc      = d.battery?.soc_src ?? 'OCV';
  const fallbackTier = tierFromSoc(soc, bV);
  const tierNum     = parseInt(d.battery?.sleep_tier ?? fallbackTier.num, 10);
  const tierMode    = d.battery?.mode ?? fallbackTier.mode;
  const pwrSource   = d.power_source ?? ((bMa > -35 && sMw < 350) ? 'USB' : 'BATTERY');
  const socPolicyOn = d.soc_policy_enforced !== undefined ? Boolean(d.soc_policy_enforced) : (pwrSource !== 'USB');
  const wifiStride  = d.wifi_stride !== undefined ? parseInt(d.wifi_stride, 10) : (socPolicyOn ? (tierNum >= 6 ? 0 : tierNum === 5 ? 6 : tierNum === 4 ? 4 : tierNum === 3 ? 2 : 1) : 1);

  const totMw  = sMw + wMw;
  const sShare = parseFloat(d.solar_share_pct ?? d.power?.solar_share_pct ?? (totMw > 0.1 ? sMw / totMw * 100 : 0));
  const wShare = parseFloat(d.wind_share_pct  ?? d.power?.wind_share_pct  ?? (totMw > 0.1 ? 100 - sShare : 0));
  const loadMw = parseFloat(d.load_mw ?? d.power?.load_mw ?? Math.max(0, 0.85 * sMw - bMa * bV));

  const az  = d.harvesting?.azimuth_deg   !== undefined ? parseFloat(d.harvesting.azimuth_deg)   : 90;
  const el  = d.harvesting?.elevation_deg !== undefined ? parseFloat(d.harvesting.elevation_deg) : 45;
  const rpm = d.harvesting?.vawt_rpm      !== undefined ? parseInt(d.harvesting.vawt_rpm, 10)    : 0;

  const lux     = d.environment?.lux !== undefined ? parseFloat(d.environment.lux) : null;
  const raining = Boolean(d.environment?.raining);
  const envTemp = d.environment?.temp_c !== undefined ? parseFloat(d.environment.temp_c) : null;
  const envHum  = d.environment?.humidity_pct !== undefined ? parseFloat(d.environment.humidity_pct) : null;
  const bTemp   = d.battery?.temp_c !== undefined ? parseFloat(d.battery.temp_c) : null;
  const autHrs  = d.battery?.autonomy_hrs !== undefined ? parseFloat(d.battery.autonomy_hrs) : (BATT_AH * 3.7 * soc / 100) / 0.12;
  const faults  = Array.isArray(d.faults) ? d.faults : [];
  const chg     = d.charging ?? {};
  const tsSec   = d.server_ts > 1e12 ? Math.floor(d.server_ts / 1000) : (d.ts > 1700000000 ? d.ts : 0);

  return {
    raw: d,
    tsSec,
    nodeId: d.node_id ?? 'node01',
    fw: d.fw ?? 'stage1',
    wake: d.wake ?? 'LIVE',
    bootCount: d.boot_count ?? d.seq ?? 0,
    uptimeS: d.uptime_s ?? 0,
    activeMs: d.active_ms ?? 0,
    nextWakeS: d.next_wake_s ?? g_pollIntervalS,
    sV, sMa, sMw, wV, wMa, wMw, wRaw,
    sShare, wShare, loadMw,
    sMwh: parseFloat(d.solar_mwh ?? 0),
    wMwh: parseFloat(d.wind_mwh  ?? 0),
    bV, bVmin, bSag, bMa, bPeakDis, bState, soc, coulombMah, socSrc, tierNum, tierMode,
    pwrSource, socPolicyOn, wifiStride,
    bTemp, autHrs, az, el, rpm, lux, raining, envTemp, envHum, faults,
    chgLastM: parseInt(chg.last_milestone_pct ?? 0, 10),
    dur25_50: parseInt(chg.dur_25_50_s ?? 0, 10),
    dur50_75: parseInt(chg.dur_50_75_s ?? 0, 10),
    dur75_100: parseInt(chg.dur_75_100_s ?? 0, 10),
  };
}

// ── Readings Table & CSV Export ─────────────────────────────
const readings = [];

function pushReading(n, customTime = null) {
  const t = customTime || new Date().toLocaleTimeString();
  const stateColor = n.bState === 'charging' ? '#4ade80' : n.bState === 'discharging' ? '#fb923c' : '#94a3b8';
  readings.unshift({
    t,
    sV: n.sV.toFixed(2), sMa: n.sMa.toFixed(1), sMw: n.sMw.toFixed(1),
    wV: n.wV.toFixed(2), wMa: n.wMa.toFixed(1), wMw: n.wMw.toFixed(1),
    rpm: n.rpm,
    bV: n.bV.toFixed(3), bMa: n.bMa.toFixed(1), soc: n.soc.toFixed(1),
    lux: n.lux !== null ? Math.round(n.lux) : '—',
    bs: n.bState, stateColor,
  });
  if (readings.length > MAX_ROWS) readings.pop();

  const tbody = $('readingsBody');
  if (!tbody) return;
  tbody.innerHTML = readings.map(r => `
    <tr>
      <td>${r.t}</td>
      <td style="color:#facc15;">${r.sV}</td>
      <td style="color:#facc15;">${r.sMa}</td>
      <td style="color:#facc15;">${r.sMw}</td>
      <td style="color:#c084fc;">${r.wV}</td>
      <td style="color:#c084fc;">${r.wMa}</td>
      <td class="demo-only" style="color:#c084fc;">${r.rpm}</td>
      <td style="color:#4ade80;">${r.bV}</td>
      <td style="color:#86efac;">${r.soc}%</td>
      <td>${r.lux}</td>
      <td style="color:${r.stateColor};font-weight:700;">${r.bs}</td>
    </tr>`).join('');
}

function exportCSV() {
  if (!readings.length) return;
  const includeRpm = (g_mode === 'demo');
  const hdr = includeRpm
    ? 'Time,Sol_V,Sol_mA,Sol_mW,Wind_V,Wind_mA,Wind_mW,RPM,Bat_V,Bat_mA,SOC_pct,Lux,State\n'
    : 'Time,Sol_V,Sol_mA,Sol_mW,Wind_V,Wind_mA,Wind_mW,Bat_V,Bat_mA,SOC_pct,Lux,State\n';
  const body = readings.map(r => includeRpm
    ? `${r.t},${r.sV},${r.sMa},${r.sMw},${r.wV},${r.wMa},${r.wMw},${r.rpm},${r.bV},${r.bMa},${r.soc},${r.lux},${r.bs}`
    : `${r.t},${r.sV},${r.sMa},${r.sMw},${r.wV},${r.wMa},${r.wMw},${r.bV},${r.bMa},${r.soc},${r.lux},${r.bs}`
  ).join('\n');
  const a = document.createElement('a');
  a.href = URL.createObjectURL(new Blob([hdr + body], { type: 'text/csv' }));
  a.download = `sehin_telemetry_${Date.now()}.csv`;
  a.click();
}

// ── Particle Motion Helper ──────────────────────────────────
function updateFlowParticle(pathId, particleId, active, ma) {
  const path = $(pathId);
  const part = $(particleId);
  if (path) path.setAttribute('class', active ? 'flow-on' : 'flow-off');
  if (!part) return;
  part.style.display = active ? 'block' : 'none';
  if (active) {
    const mot = part.querySelector('animateMotion');
    if (mot) {
      const dur = Math.max(0.55, Math.min(2.0, 2.1 - (Math.abs(ma) / 60))).toFixed(2);
      mot.setAttribute('dur', `${dur}s`);
    }
  }
}

// ── Master Render Across All 5 Pages ────────────────────────
function render(rawPayload, skipHistoryPush = false) {
  const n = normalize(rawPayload);
  g_lastNorm = n;
  g_peakSolarMa = Math.max(g_peakSolarMa, n.sMa);
  g_peakWindMa  = Math.max(g_peakWindMa,  n.wMa);
  const nowStr = new Date().toLocaleTimeString();

  // Sidebar & Topbar metadata
  st('sideNodeId', n.nodeId);
  st('sideFw', `v${n.fw}`);
  st('sideWake', n.wake);
  st('sideNextWake', `${n.nextWakeS}s`);
  st('uptimeEl', `Uptime ${n.uptimeS}s`);
  st('lastSeen', nowStr);

  const tierShort = `T${n.tierNum}`;
  const tierFull  = `T${n.tierNum} ${n.tierMode}`;
  st('navTierBadge', tierShort);
  const fBadge = $('navFaultBadge');
  if (fBadge) {
    fBadge.textContent = n.faults.length;
    fBadge.className = 'nav-badge ' + (n.faults.length ? 'crit' : '');
  }

  // Page 1: Overview KPIs (Current mA & Voltage V PRIMARY, Power mW subtitle)
  st('ovSolarMa', n.sMa.toFixed(1));
  st('ovSolarV',  n.sV.toFixed(2));
  st('ovSolarMw', `${n.sMw.toFixed(1)} mW`);
  st('ovSolarShare', `${n.sShare.toFixed(1)}%`);
  sb('progSolar', (n.sMw / SOLAR_MAX) * 100, '#facc15');

  st('ovWindMa',  n.wMa.toFixed(1));
  st('ovWindV',   n.wV.toFixed(2));
  st('ovWindMw',  `${n.wMw.toFixed(1)} mW`);
  st('ovWindRaw', n.wRaw.toFixed(2));
  st('ovRpm',     n.rpm);
  st('ovWindShare', `${n.wShare.toFixed(1)}%`);
  sb('progWind', (n.wMw / WIND_MAX) * 100, '#c084fc');

  st('ovSoc',      n.soc.toFixed(0));
  st('ovBattV',    n.bV.toFixed(3));
  st('ovBattMa',   `${n.bMa >= 0 ? '+' : ''}${n.bMa.toFixed(1)}`);
  st('ovAutonomy', n.autHrs.toFixed(1));
  const battCol = n.bV > 3.7 ? '#4ade80' : n.bV > 3.5 ? '#facc15' : '#f87171';
  sb('progBatt', ((n.bV - BATT_MIN) / (BATT_MAX - BATT_MIN)) * 100, battCol);

  const bb = $('battBadge');
  if (bb) {
    bb.textContent = n.bState;
    bb.className = 'badge ' + (n.bState === 'charging' ? 'b-charging' : n.bState === 'discharging' ? 'b-discharging' : 'b-idle');
  }

  st('ovTierBadge', tierFull);
  st('ovLoadMw', `${n.loadMw.toFixed(1)} mW`);
  st('ovTotalMwh', (n.sMwh + n.wMwh).toFixed(2));
  st('ovSeq', n.bootCount);
  sb('progLoad', Math.min(100, (n.loadMw / 400) * 100), '#22d3ee');

  const totMa = n.sMa + n.wMa;
  const totMw = n.sMw + n.wMw;
  st('flowStatusText', `Combined: ${totMa.toFixed(1)} mA (${totMw.toFixed(1)} mW)`);
  st('svgSolarIv', `${n.sMa.toFixed(1)} mA · ${n.sV.toFixed(2)} V`);
  st('svgSolarMw', `Power: ${n.sMw.toFixed(1)} mW · ${Math.round(n.az)}°/${Math.round(n.el)}°`);
  st('svgWindIv',  `${n.wMa.toFixed(1)} mA · ${n.wV.toFixed(2)} V`);
  st('svgWindMw',  g_mode === 'demo' ? `Power: ${n.wMw.toFixed(1)} mW · ${n.rpm} RPM` : `Power: ${n.wMw.toFixed(1)} mW · Raw ${n.wRaw.toFixed(2)} V`);
  st('svgTotMa',   `${totMa.toFixed(1)} mA IN`);
  st('svgTotMw',   `Total: ${totMw.toFixed(1)} mW · I2C 0x40`);
  st('svgShareTxt', `Solar ${n.sShare.toFixed(0)}% · Wind ${n.wShare.toFixed(0)}%`);
  st('svgBattIv',  `${n.bV.toFixed(3)} V · ${n.bMa >= 0 ? '+' : ''}${n.bMa.toFixed(1)} mA`);
  st('svgBattSoc', `SOC ${n.soc.toFixed(1)}% · ${tierShort}`);
  st('svgBattTemp', `${n.bTemp !== null && n.bTemp > -100 ? n.bTemp.toFixed(1) + '°C' : n.pwrSource} · ${n.autHrs.toFixed(1)}h left`);
  st('svgLoad',    `${n.loadMw.toFixed(1)} mW`);
  const wifiTxt = n.wifiStride === 0 ? 'Wi-Fi OFF' : `Wi-Fi 1/${n.wifiStride}`;
  st('svgTierTxt', g_mode === 'demo' ? `Demo (${wifiTxt})` : `${n.pwrSource} · ${wifiTxt}`);
  st('svgEnvTxt',  `${n.lux !== null ? Math.round(n.lux) + ' lx' : '— lx'} · ${n.raining ? 'RAIN' : 'Dry'}`);

  const polBtn = $('btnSocPolicy');
  if (polBtn) {
    if (g_forceSocPolicy || n.socPolicyOn) {
      polBtn.textContent = g_forceSocPolicy ? '🔋 SOC Policy: ON' : (n.pwrSource === 'BATTERY' ? '🔋 Battery SOC Mode' : '⚙ Mode: AUTO');
      polBtn.style.borderColor = (g_forceSocPolicy || n.pwrSource === 'BATTERY') ? 'rgba(250,204,21,0.55)' : 'rgba(56,189,248,0.35)';
      polBtn.style.color = (g_forceSocPolicy || n.pwrSource === 'BATTERY') ? '#fde68a' : '#e2e8f0';
    } else {
      polBtn.textContent = '🔌 USB Full Mode';
      polBtn.style.borderColor = 'rgba(74,222,128,0.45)';
      polBtn.style.color = '#86efac';
    }
  }
  const pwrMeta = $('pwrPolicyMeta');
  if (pwrMeta) {
    const modeLabel = n.socPolicyOn
      ? (g_forceSocPolicy && n.pwrSource === 'USB' ? 'USB + Forced SOC Policy' : 'Battery SOC Policy Active')
      : 'USB Full Mode (Override Active)';
    pwrMeta.textContent = `${modeLabel} · Source: ${n.pwrSource} · Upload Cadence: ${wifiTxt} · Servo: ${(!n.socPolicyOn || n.tierNum === 1) && n.bV >= 3.5 ? 'ON' : 'SHED (T1 >=80% Only)'}`;
  }

  updateFlowParticle('fSolar', 'pSolar', n.sMa > 1.0, n.sMa);
  updateFlowParticle('fWind',  'pWind',  n.wMa > 0.5, n.wMa);
  updateFlowParticle('fChg',   'pChg',   totMa > 1.0, totMa);

  // Alert Strip
  const strip = $('alertStrip');
  st('alertTime', nowStr);
  if (n.faults.includes('TAMPER')) {
    strip.className = 'alert-strip crit';
    $('alertText').innerHTML = `<strong>TAMPER ALERT:</strong> Unexpected hardware or battery disconnection detected!`;
  } else if (n.faults.includes('BATT_REMOVED')) {
    strip.className = 'alert-strip crit';
    $('alertText').innerHTML = `<strong>BATTERY REMOVED:</strong> Ch3 terminal voltage ${n.bV.toFixed(3)} V (&lt; 1.50 V) — check 18650 holder.`;
  } else if (n.faults.includes('OVER_TEMP') || (n.bTemp !== null && n.bTemp > 45)) {
    strip.className = 'alert-strip crit';
    $('alertText').innerHTML = `<strong>OVER_TEMP (${(n.bTemp ?? 0).toFixed(1)} °C):</strong> Extreme temperature latch engaged.`;
  } else if (n.faults.includes('BROWNOUT')) {
    strip.className = 'alert-strip crit';
    $('alertText').innerHTML = `<strong>BROWNOUT RESET DETECTED:</strong> Cell sagged under Wi-Fi/servo load (V_min ${n.bVmin.toFixed(3)} V) — servo locked &amp; TX power throttled.`;
  } else if (n.faults.includes('VOLT_SAG') || n.bSag >= 0.55 || (n.bVmin > 0.5 && n.bVmin < 3.35)) {
    strip.className = 'alert-strip warn';
    $('alertText').innerHTML = `<strong>LOW LOADED VOLTAGE:</strong> Resting ${n.bV.toFixed(3)} V dropped to <strong>${n.bVmin.toFixed(3)} V</strong> under load (peak ${n.bPeakDis.toFixed(0)} mA) — check cell charge or holder.`;
  } else if (n.bV > 0 && n.bV < 3.30) {
    strip.className = 'alert-strip crit';
    $('alertText').innerHTML = `<strong>CRITICAL (T6 HIBERNATE):</strong> Battery ${n.bV.toFixed(3)} V below 3.30 V cutoff — comms &amp; servos disabled.`;
  } else if (n.soc < 15 || n.faults.includes('LOW_SOC')) {
    strip.className = 'alert-strip crit';
    $('alertText').innerHTML = `<strong>LOW SOC (${n.soc.toFixed(0)}%):</strong> Entering Tier 5 Critical Sleep — servo rail cutoff active.`;
  } else if (n.faults.includes('EXTREME_HUMIDITY')) {
    strip.className = 'alert-strip warn';
    $('alertText').innerHTML = `<strong>EXTREME HUMIDITY (${(n.envHum ?? 0).toFixed(0)}% RH):</strong> Condensation risk detected on DHT22.`;
  } else if (n.raining) {
    strip.className = 'alert-strip warn';
    $('alertText').innerHTML = `<strong>RAIN ALERT:</strong> Moisture detected on GPIO 17 — solar gimbal parked flat (90° / 90°).`;
  } else {
    strip.className = 'alert-strip';
    $('alertText').innerHTML = `<strong>NOMINAL (${tierFull}):</strong> Solar ${n.sMa.toFixed(1)} mA · Wind ${n.wMa.toFixed(1)} mA · Battery ${n.bState} (${n.soc.toFixed(0)}%).`;
  }

  // Page 2: Harvesting & Gimbal
  const oneAxisTilt = (Math.abs(n.az) < 0.5 && n.el >= -55 && n.el <= 55);
  const azGrp = $('gimbalAzGroup');
  const elGrp = $('gimbalElGroup');
  if (azGrp) azGrp.style.transform = oneAxisTilt ? 'rotate(0deg)' : `rotate(${(n.az - 90).toFixed(1)}deg)`;
  if (elGrp) elGrp.style.transform = oneAxisTilt ? `rotate(${n.el.toFixed(1)}deg)` : `rotate(${(n.el - 90).toFixed(1)}deg)`;
  st('vizAzTxt', oneAxisTilt ? 'Azimuth: Fixed (1-Axis)' : `Azimuth: ${Math.round(n.az)}°`);
  st('vizElTxt', oneAxisTilt ? `Panel Tilt: ${n.el >= 0 ? '+' : ''}${Math.round(n.el)}°` : `Elevation: ${Math.round(n.el)}°`);
  st('harvSolarStats', `${n.sV.toFixed(2)} V · ${n.sMa.toFixed(1)} mA · ${n.sMw.toFixed(1)} mW`);
  st('harvGimbalState',
    n.raining ? 'State: Rain Park (0°)' :
    (n.lux !== null && n.lux < 5 ? 'State: Dusk / Night Stow' :
    ((n.socPolicyOn && n.tierNum > 1) ? 'State: Load Shed (Battery Servo T1 ≥80% Only)' : 'State: Active Solar Tracking'))
  );

  const rotor = $('vawtRotor');
  if (rotor) {
    if (g_mode === 'demo' && n.rpm > 10) {
      rotor.classList.remove('stopped');
      const period = Math.max(0.28, Math.min(2.6, 480 / n.rpm)).toFixed(2);
      rotor.style.setProperty('--rotor-period', `${period}s`);
    } else if (g_mode === 'live' && (n.wMa > 0.5 || n.wRaw > 0.35)) {
      rotor.classList.remove('stopped');
      const period = Math.max(0.45, Math.min(2.2, 2.1 - n.wRaw * 0.3)).toFixed(2);
      rotor.style.setProperty('--rotor-period', `${period}s`);
    } else {
      rotor.classList.add('stopped');
    }
  }
  st('harvRpm', `${n.rpm} RPM`);
  const liveWinTxt = $('harvWindLiveTxt');
  if (liveWinTxt) {
    liveWinTxt.style.display = g_mode === 'demo' ? 'none' : 'block';
    liveWinTxt.textContent = (n.wMa > 0.5 || n.wRaw > 0.35)
      ? `${n.wRaw.toFixed(2)} V Raw · Active Wind`
      : `Node W: ${n.wRaw.toFixed(2)} V · Calm`;
  }
  st('harvWindRaw', `${n.wRaw.toFixed(3)} V`);
  sb('progWindRaw', (n.wRaw / 5.1) * 100, n.wRaw >= 2.0 ? '#4ade80' : '#facc15');
  st('harvWindOut', `${n.wV.toFixed(2)} V · ${n.wMa.toFixed(1)} mA`);
  st('harvWindMw', `${n.wMw.toFixed(1)} mW`);

  const wBadge = $('windCutinBadge');
  if (wBadge) {
    if (n.wMa > 0.5) {
      wBadge.textContent = 'Spinning (Ch2)';
      wBadge.className = 'badge b-charging';
    } else if (n.wRaw > 0.25) {
      wBadge.textContent = 'Low Breeze';
      wBadge.className = 'badge b-discharging';
    } else {
      wBadge.textContent = 'Calm';
      wBadge.className = 'badge b-idle';
    }
  }

  st('harvLux', n.lux !== null ? Math.round(n.lux).toLocaleString() : '—');
  sb('progLux', n.lux !== null ? Math.min(100, (n.lux / 30000) * 100) : 0);
  const luxBadge = $('luxZoneBadge');
  if (luxBadge) {
    if (n.lux === null) { luxBadge.textContent = 'No BH1750'; luxBadge.className = 'badge b-idle'; }
    else if (n.lux < 5) { luxBadge.textContent = 'Night'; luxBadge.className = 'badge b-tier'; }
    else if (n.lux < 1500) { luxBadge.textContent = 'Low Light'; luxBadge.className = 'badge b-discharging'; }
    else { luxBadge.textContent = 'Trackable Sun'; luxBadge.className = 'badge b-charging'; }
  }

  const rainTxt = $('harvRainState');
  const rainDrops = $('rainDropsGroup');
  if (rainTxt) {
    rainTxt.textContent = n.raining ? 'RAIN DETECTED' : 'Dry';
    rainTxt.style.color = n.raining ? '#38bdf8' : '#4ade80';
  }
  st('harvRainSub', n.raining ? 'Solar gimbal locked at 90°/90° safe park' : 'Gimbal free to track sun');
  if (rainDrops) rainDrops.style.display = n.raining ? 'block' : 'none';

  st('harvEnvTemp', n.envTemp !== null ? n.envTemp.toFixed(1) : '—');
  st('harvEnvHum',  n.envHum  !== null ? n.envHum.toFixed(0)  : '—');
  sb('progEnvHum',  n.envHum  !== null ? n.envHum : 0, '#38bdf8');

  // Page 3: Battery & BMS
  const fg = $('socRingFg');
  if (fg) {
    const offset = RING_CIRC * (1 - Math.min(100, Math.max(0, n.soc)) / 100);
    fg.style.strokeDashoffset = offset.toFixed(2);
    fg.style.stroke = n.soc >= 50 ? '#4ade80' : n.soc >= 20 ? '#facc15' : '#f87171';
  }
  st('batSocPct', `${n.soc.toFixed(1)}%`);
  st('batSocSrc', `${n.socSrc} · ${tierFull}`);
  st('batV', n.bV.toFixed(3));
  st('batMa', `${n.bMa >= 0 ? '+' : ''}${n.bMa.toFixed(1)}`);
  const sagColor = n.bSag >= 0.55 || (n.bVmin > 0.5 && n.bVmin < 3.35) ? '#fb923c' : '#94a3b8';
  const sagEl = $('batSagLine');
  if (sagEl) {
    sagEl.style.color = sagColor;
    sagEl.textContent = `Loaded Min: ${n.bVmin.toFixed(3)} V · Coulomb Q: ${n.coulombMah.toFixed(0)} mAh · Peak: ${n.bPeakDis.toFixed(0)} mA`;
  }
  st('batAutonomy', n.autHrs.toFixed(1));
  const bTempStr = (n.bTemp !== null && n.bTemp > -100)
    ? `${n.bTemp.toFixed(1)} °C`
    : (n.envTemp !== null ? `N/A (DHT22 ${n.envTemp.toFixed(1)} °C)` : 'N/A (No DS18B20)');
  st('batTemp', bTempStr);
  if (n.bTemp !== null && n.bTemp > -100) {
    sb('progTemp', (n.bTemp / 55) * 100, n.bTemp > 45 ? '#f87171' : n.bTemp > 38 ? '#facc15' : '#4ade80');
  }
  const bPageBadge = $('batPageBadge');
  if (bPageBadge) {
    bPageBadge.textContent = n.bState;
    bPageBadge.className = 'badge ' + (n.bState === 'charging' ? 'b-charging' : n.bState === 'discharging' ? 'b-discharging' : 'b-idle');
  }
  document.querySelectorAll('#tierLadder .tier-row').forEach(row => {
    row.classList.toggle('active', parseInt(row.dataset.tier, 10) === n.tierNum);
  });

  // Charging Milestones (25 / 50 / 75 / 100%)
  const fmtDur = s => {
    if (!s || s <= 0) return 'Done';
    const h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60), sec = s % 60;
    return h > 0 ? `${h}h ${m}m` : (m > 0 ? `${m}m ${sec}s` : `${sec}s`);
  };
  const setMs = (id, reached, dur) => {
    const el = $(id);
    if (!el) return;
    el.textContent = reached ? (dur > 0 ? `✓ ${fmtDur(dur)}` : '✓ Reached') : 'Pending';
    el.style.color = reached ? '#4ade80' : '#94a3b8';
  };
  const mPct = Math.max(n.chgLastM, n.soc >= 99.5 ? 100 : n.soc >= 75 ? 75 : n.soc >= 50 ? 50 : n.soc >= 25 ? 25 : 0);
  st('chgMilestoneBadge', `${mPct}% Reached`);
  setMs('ms25State',  mPct >= 25,  0);
  setMs('ms50State',  mPct >= 50,  n.dur25_50);
  setMs('ms75State',  mPct >= 75,  n.dur50_75);
  setMs('ms100State', mPct >= 100, n.dur75_100);

  // Page 4: Analytics (Summary + Bar Trends + Charging Pie + 24h Heatmap)
  st('anSolarMwh', `${n.sMwh.toFixed(4)} mWh`);
  st('anWindMwh',  `${n.wMwh.toFixed(4)} mWh`);
  st('anShareS',   `${n.sShare.toFixed(1)}%`);
  st('anShareW',   `${n.wShare.toFixed(1)}%`);
  updateSharePie(n);
  updateTrendsAndHeatmap();

  // Page 5: Diagnostics & Raw JSON
  st('diagWakeMeta', `Wake: ${n.wake} · Boot #${n.bootCount} · Active ${n.activeMs} ms`);
  document.querySelectorAll('#faultGrid .fault-item').forEach(el => {
    const tripped = n.faults.includes(el.dataset.fault);
    el.classList.toggle('tripped', tripped);
    const stat = el.querySelector('.fstat');
    if (stat) stat.textContent = tripped ? 'ACTIVE' : 'OK';
  });
  st('rawJson', JSON.stringify(n.raw, null, 2));

  if (!skipHistoryPush) {
    pushChart(n);
    pushReading(n);
  }
}

// ── Demo & Interactive Simulator ────────────────────────────
function demoTick() {
  g_demoSeq++;
  const j = a => (Math.random() - 0.5) * a;
  let sV, sMa, wV, wMa, wRaw, bV, bMa, bs, soc, az, el, rpm, lux, raining, bTemp = 28.5, envT = 27.5, envRh = 52.0, faults = [];

  if (g_customSim) {
    soc = parseFloat($('simSoc').value);
    rpm = parseInt($('simRpm').value, 10);
    lux = parseFloat($('simLux').value);
    raining = $('simRain').checked;
    envT = raining ? 21.5 : 27.5;
    envRh = raining ? 88.0 : 50.0;
    sV = lux > 300 ? 3.85 + j(0.08) : 0.6;
    sMa = lux > 300 ? Math.min(85, (lux / 350) + j(3)) : 0;
    wRaw = rpm > 0 ? Math.min(5.0, 0.8 + rpm / 420) : 0.2;
    wV = wRaw >= 2.0 ? 4.35 + j(0.1) : 0.3;
    wMa = wRaw >= 2.0 ? Math.max(0, (rpm - 450) / 55) : 0;
    bV = 3.30 + (soc / 100) * 0.88;
    bMa = (sV * sMa + wV * wMa) > 50 ? 28.0 + j(3) : -9.5 + j(1.5);
    bs = bMa > 5 ? 'charging' : bMa < -5 ? 'discharging' : 'idle';
    az = raining ? 90 : Math.round(70 + (lux / 40000) * 60);
    el = raining ? 90 : Math.round(35 + (lux / 40000) * 40);
    if (soc < 15) faults.push('LOW_SOC');
  } else if (g_scenario === 'midday') {
    sV = 3.95 + j(0.06); sMa = 54.0 + j(5);
    wV = 4.18 + j(0.1);  wMa = 5.6 + j(1.0); wRaw = 4.50 + j(0.15);
    bV = 3.885 + Math.min(0.05, g_demoSeq * 0.001); bMa = 48.0 + j(4); bs = 'charging';
    soc = 78.0; az = 105; el = 62; rpm = Math.round(840 + j(40)); lux = 24500; raining = false;
    envT = 28.6 + j(0.4); envRh = 48.0 + j(2.0);
  } else if (g_scenario === 'windy') {
    sV = 3.35 + j(0.08); sMa = 14.0 + j(3);
    wV = 4.82 + j(0.12); wMa = 27.0 + j(4); wRaw = 4.92 + j(0.2);
    bV = 3.790 + j(0.008); bMa = 21.5 + j(3); bs = 'charging';
    soc = 61.0; az = 96; el = 54; rpm = Math.round(1620 + j(60)); lux = 4200; raining = false;
    envT = 24.8 + j(0.4); envRh = 62.0 + j(2.0);
  } else if (g_scenario === 'rain') {
    sV = 2.10 + j(0.08); sMa = 2.0 + j(0.5);
    wV = 4.30 + j(0.10); wMa = 15.0 + j(2.5); wRaw = 4.60 + j(0.18);
    bV = 3.745 + j(0.006); bMa = -4.2 + j(1.0); bs = 'discharging';
    soc = 49.0; az = 90; el = 90; rpm = Math.round(1180 + j(50)); lux = 850; raining = true;
    envT = 21.4 + j(0.4); envRh = 88.0 + j(2.0);
  } else if (g_scenario === 'overtemp') {
    sV = 4.05 + j(0.04); sMa = 60.0 + j(4);
    wV = 4.10 + j(0.1);  wMa = 4.0 + j(0.8); wRaw = 4.30;
    bV = 3.920; bMa = 0.0; bs = 'idle';
    soc = 82.0; az = 90; el = 90; rpm = 600; lux = 32000; raining = false;
    bTemp = 47.4; envT = 36.2; envRh = 34.0; faults = ['OVER_TEMP'];
  } else {
    sV = 0.35; sMa = 0.0; wV = 0.28; wMa = 0.0; wRaw = 1.15 + j(0.2);
    bV = 3.440 + j(0.005); bMa = -9.2 + j(1.5); bs = 'discharging';
    soc = 12.0; az = 90; el = 45; rpm = 0; lux = 12; raining = false;
    envT = 22.0 + j(0.3); envRh = 71.0 + j(2.0); faults = ['LOW_SOC'];
  }

  const tierObj = tierFromSoc(soc, bV);
  const sMw = sV * sMa, wMw = wV * wMa, tot = sMw + wMw;
  g_demoSolarMwh += sMw / 3600;
  g_demoWindMwh  += wMw / 3600;

  render({
    v: 2, node_id: 'node01', fw: '0.3.1-demo',
    wake: raining ? 'RAIN' : 'TIMER',
    seq: g_demoSeq, boot_count: g_demoSeq, uptime_s: g_demoSeq * 2, active_ms: 1320, next_wake_s: 10,
    solar: { v: sV, ma: sMa, mw: sMw },
    wind:  { v: wV, ma: wMa, mw: wMw, raw_v: wRaw },
    battery: {
      v: bV, ma: bMa, state: bs,
      soc_pct: soc, soc_src: 'FUSED', temp_c: bTemp,
      autonomy_hrs: (BATT_AH * 3.7 * soc / 100) / 0.12,
      sleep_tier: tierObj.num, mode: tierObj.mode,
    },
    harvesting: { azimuth_deg: az, elevation_deg: el, vawt_rpm: rpm },
    environment: { lux, raining, temp_c: envT, humidity_pct: envRh },
    faults,
    solar_mwh: g_demoSolarMwh, wind_mwh: g_demoWindMwh,
    solar_share_pct: tot > 0.1 ? (sMw / tot * 100) : 0,
    wind_share_pct:  tot > 0.1 ? (wMw / tot * 100) : 0,
    load_mw: Math.max(0, 0.85 * sMw + wMw - (bMa * bV)),
  });
}

function applyCustomSim() {
  st('simSocVal', `${$('simSoc').value}%`);
  st('simRpmVal', `${$('simRpm').value} RPM`);
  st('simLuxVal', `${$('simLux').value} lx`);
  g_customSim = true;
  if (g_mode !== 'demo') switchMode('demo');
  else demoTick();
}

function setScenario(sc) {
  g_customSim = false;
  g_scenario = sc;
  document.querySelectorAll('.sc-btn').forEach(b => b.classList.toggle('active', b.dataset.sc === sc));
  if (g_mode !== 'demo') switchMode('demo');
  else demoTick();
}

function switchMode(next) {
  const changed = (g_mode !== next);
  g_mode = next;
  document.body.classList.toggle('is-demo', next === 'demo');
  if (g_pollTimer) clearInterval(g_pollTimer);
  if (changed) resetBuffers();

  $('btnLive').className = 'mbtn ' + (next === 'live' ? 'active-live' : '');
  $('btnDemo').className = 'mbtn ' + (next === 'demo' ? 'active-demo' : '');
  $('demoBar').className = 'demo-bar ' + (next === 'demo' ? 'show' : '');

  const p = $('connPill');
  if (next === 'demo') {
    if (p) { p.textContent = '● Demo Mode'; p.className = 'pill p-demo'; }
    demoTick();
    g_pollTimer = setInterval(demoTick, 1500);
  } else {
    g_customSim = false;
    g_lastPacketSig = '';
    g_lastFreshMs = 0;
    if (p) { p.textContent = '● Connecting…'; p.className = 'pill p-offline'; }
    hydrateLogs().then(() => {
      poll();
      g_pollTimer = setInterval(poll, g_pollIntervalS * 1000);
    });
  }
}

// ── Firebase Remote Commands & Energy Reset ─────────────────
async function sendCommand(cmd, cmd_val = 0) {
  if (g_mode === 'demo') {
    if (cmd === 'park') setScenario('rain');
    else if (cmd === 'force_track') setScenario('midday');
    else if (cmd === 'set_demo') setScenario(cmd_val ? 'windy' : 'midday');
    st('cmdStatus', `Simulated "${cmd}" in Demo Mode.`);
    return;
  }
  try {
    // Full Unix epoch seconds (avoids 18-hour modulo wrap bug)
    const cmd_id = Math.floor(Date.now() / 1000);
    const r = await fetch(CONFIG_URL, {
      method: 'PATCH',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ cmd_id, cmd, cmd_val }),
    });
    if (!r.ok) throw new Error(`HTTP ${r.status}`);
    st('cmdStatus', `✓ Command "${cmd}" queued (ID ${cmd_id}) — executes on next ESP32 wake.`);
  } catch (e) {
    st('cmdStatus', `✗ Command failed: ${e.message}`);
  }
}

async function setIntervalKnob(s) {
  s = Math.max(5, Math.min(120, parseInt(s, 10)));
  st('intervalLabel', `${s} s`);
  g_pollIntervalS = s;
  if (g_mode === 'live') {
    try {
      await fetch(CONFIG_URL, {
        method: 'PATCH',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ push_interval_s: s }),
      });
    } catch (e) { console.warn('[SEHIN] config write:', e.message); }
    if (g_pollTimer) clearInterval(g_pollTimer);
    g_pollTimer = setInterval(poll, s * 1000);
  }
}

async function resetEnergy() {
  if (g_mode === 'demo') {
    g_demoSolarMwh = 0; g_demoWindMwh = 0;
    st('resetMsg', '✓ Demo accumulators reset');
    setTimeout(() => st('resetMsg', ''), 3000);
    return;
  }
  const btn = $('resetBtn');
  if (btn) { btn.disabled = true; btn.textContent = '…sending'; }
  try {
    const r = await fetch(RESET_URL, {
      method: 'PUT', headers: { 'Content-Type': 'application/json' }, body: 'true',
    });
    if (!r.ok) throw new Error(`HTTP ${r.status}`);
    st('resetMsg', '✓ Reset sent — clears on next wake');
    setTimeout(() => st('resetMsg', ''), 4000);
  } catch (err) {
    st('resetMsg', `✗ Failed: ${err.message}`);
  } finally {
    if (btn) { btn.disabled = false; btn.textContent = '↺ Reset Energy to 0'; }
  }
}

async function setSocPolicy(enabled) {
  g_forceSocPolicy = Boolean(enabled);
  const chk = $('chkForceSocPolicy');
  if (chk) chk.checked = g_forceSocPolicy;
  if (g_mode === 'demo') {
    demoTick();
    st('cmdStatus', g_forceSocPolicy
      ? '✓ Demo: SOC Policy Forced ON (following tier Wi-Fi/OLED/servo limits).'
      : '✓ Demo: Auto Mode (Full on USB / SOC Policy on Battery).');
    return;
  }
  try {
    const r = await fetch(CONFIG_URL, {
      method: 'PATCH',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ force_soc_policy: g_forceSocPolicy ? 1 : 0 }),
    });
    if (!r.ok) throw new Error(`HTTP ${r.status}`);
    st('cmdStatus', g_forceSocPolicy
      ? '✓ SOC Policy Mode ENABLED on ESP32 (applies even when plugged into USB).'
      : '✓ Auto Mode ENABLED (Full Mode on USB 5V; SOC Policy on battery).');
    if (g_lastNorm) render(g_lastNorm.raw, true);
  } catch (e) {
    st('cmdStatus', `✗ SOC Policy update failed: ${e.message}`);
  }
}

function toggleSocPolicy() {
  setSocPolicy(!g_forceSocPolicy);
}

async function hydrateConfig() {
  if (g_mode !== 'live') return;
  try {
    const r = await fetch(`${CONFIG_URL}?nc=${Date.now()}`, { cache: 'no-store' });
    if (!r.ok) return;
    const cfg = await r.json();
    if (cfg && cfg.force_soc_policy !== undefined) {
      g_forceSocPolicy = Boolean(Number(cfg.force_soc_policy));
      const chk = $('chkForceSocPolicy');
      if (chk) chk.checked = g_forceSocPolicy;
    }
  } catch (e) { /* ignore optional config hydrate failure */ }
}

// ── Live Firebase Boot Hydration (/log.json) & True Liveness ─
async function hydrateLogs() {
  if (g_mode !== 'live') return;
  try {
    const url = `${LOG_URL}?orderBy=%22$key%22&limitToLast=60`;
    const r = await fetch(url, { cache: 'no-store' });
    if (!r.ok) return;
    const obj = await r.json();
    if (!obj || typeof obj !== 'object') return;
    const entries = Object.values(obj).filter(Boolean).map(normalize);
    g_liveLogCache = entries;
    entries.forEach((n, idx) => {
      g_peakSolarMa = Math.max(g_peakSolarMa, n.sMa);
      g_peakWindMa  = Math.max(g_peakWindMa,  n.wMa);
      const lbl = n.tsSec > 0 ? new Date(n.tsSec * 1000).toLocaleTimeString() : `#${n.bootCount || idx + 1}`;
      pushChart(n, lbl);
      pushReading(n, lbl);
    });
    if (entries.length) {
      g_lastNorm = entries[entries.length - 1];
      updateTrendsAndHeatmap();
    }
  } catch (e) {
    console.warn('[SEHIN] log hydration skipped:', e.message);
  }
}

async function poll() {
  if (g_mode !== 'live') return;
  const p = $('connPill');
  try {
    const r = await fetch(`${LIVE_URL}?nc=${Date.now()}`, { cache: 'no-store' });
    if (!r.ok) throw new Error(`HTTP ${r.status}`);
    const data = await r.json();
    if (!data) throw new Error('null payload');

    const n = normalize(data);
    const sig = `${n.bootCount}|${n.uptimeS}|${n.sV.toFixed(2)}|${n.sMa.toFixed(1)}|${n.wMa.toFixed(1)}|${n.bV.toFixed(3)}|${n.rpm}|${n.lux ?? -1}|${n.raining ? 1 : 0}|${Math.round(n.az)}|${Math.round(n.el)}`;
    const isFresh = (g_lastPacketSig === '' || sig !== g_lastPacketSig);

    if (isFresh) {
      g_lastPacketSig = sig;
      g_lastFreshMs   = Date.now();
      g_liveLogCache.push(n);
      if (g_liveLogCache.length > 200) g_liveLogCache.shift();
      if (p) { p.textContent = '● Live'; p.className = 'pill p-live'; }
      render(data, false);
    } else {
      // Static packet already rendered — update UI without duplicating chart points
      render(data, true);
    }
  } catch (err) {
    if (p) { p.textContent = '● Offline'; p.className = 'pill p-offline'; }
  }
}

setInterval(() => {
  if (g_mode !== 'live' || !g_lastFreshMs) return;
  const p = $('connPill');
  const tNum = g_lastNorm?.tierNum ?? 1;
  const stride = tNum >= 5 ? 6 : tNum === 4 ? 4 : tNum === 3 ? 2 : 1;
  const baseWaitMs = Math.max(g_pollIntervalS * 1000, (g_lastNorm?.nextWakeS ?? g_pollIntervalS) * 1000 * stride);
  const ageMs = Date.now() - g_lastFreshMs;
  if (ageMs > Math.max(30000, baseWaitMs * 2.5)) {
    if (p) {
      p.textContent = '⚠ Offline / Stale';
      p.className = 'pill p-stale';
    }
    const strip = $('alertStrip');
    if (strip && !strip.classList.contains('crit')) {
      strip.className = 'alert-strip warn';
      $('alertText').innerHTML = `<strong>NODE OFFLINE / SLEEPING (${Math.round(ageMs / 1000)}s since last packet):</strong> Displaying last cached telemetry — node may be in deep sleep or battery brownout.`;
    }
  }
}, 5000);

// ── Boot ────────────────────────────────────────────────────
document.body.classList.toggle('is-demo', g_mode === 'demo');
handleHashChange();
hydrateConfig();
hydrateLogs().then(() => {
  poll();
  g_pollTimer = setInterval(poll, g_pollIntervalS * 1000);
});
