// ============================================================
//  SEHIN Dashboard — app.js
//  Polls Firebase RTDB /sehin/node01/live.json every 1 s
//  and renders live energy telemetry.
// ============================================================

const FB_BASE  = 'https://sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app';
const LIVE_URL = `${FB_BASE}/sehin/node01/live.json`;

// Max power for progress-bar scaling (mW)
const SOLAR_MAX_MW = 1000;
const WIND_MAX_MW  = 300;
const BATT_MIN_V   = 3.0;
const BATT_MAX_V   = 4.2;

// ── Chart data ───────────────────────────────────────────────
const MAX_PTS = 60;
const labels  = [];
const dataSolar = [], dataWind = [], dataBattV = [];

// ── Chart.js setup ──────────────────────────────────────────
const BASE_OPTS = {
    responsive: true, maintainAspectRatio: false,
    animation: { duration: 0 },
    plugins: { legend: { labels: { color: '#94a3b8', font: { size: 10 } } } },
    scales: {
        x: { ticks: { color: '#475569', font: { size: 9 } }, grid: { color: '#1f2d40' } },
        y: { ticks: { color: '#475569', font: { size: 9 } }, grid: { color: '#1f2d40' } }
    }
};

const powerChart = new Chart(document.getElementById('chartPower'), {
    type: 'line',
    data: {
        labels,
        datasets: [
            { label: 'Solar mW', data: dataSolar, borderColor: '#facc15',
              backgroundColor: 'rgba(250,204,21,0.08)', tension: 0.3, pointRadius: 2 },
            { label: 'Wind mW',  data: dataWind,  borderColor: '#c084fc',
              backgroundColor: 'rgba(192,132,252,0.08)', tension: 0.3, pointRadius: 2 }
        ]
    },
    options: BASE_OPTS
});

const battChart = new Chart(document.getElementById('chartBatt'), {
    type: 'line',
    data: {
        labels,
        datasets: [
            { label: 'V_batt', data: dataBattV, borderColor: '#4ade80',
              backgroundColor: 'rgba(74,222,128,0.08)', tension: 0.3, pointRadius: 2 }
        ]
    },
    options: {
        ...BASE_OPTS,
        scales: {
            x: BASE_OPTS.scales.x,
            y: { ...BASE_OPTS.scales.y, min: 3.0, max: 4.3 }
        }
    }
});

function pushChart(d) {
    const t = new Date().toLocaleTimeString();
    labels.push(t);
    dataSolar.push(parseFloat(d.solar?.mw ?? 0));
    dataWind.push(parseFloat(d.wind?.mw   ?? 0));
    dataBattV.push(parseFloat(d.battery?.v ?? 0));
    if (labels.length > MAX_PTS) {
        [labels, dataSolar, dataWind, dataBattV].forEach(a => a.shift());
    }
    powerChart.update('none');
    battChart.update('none');
}

// ── DOM helpers ─────────────────────────────────────────────
function setText(id, val) {
    const e = document.getElementById(id);
    if (e) e.textContent = val;
}

function setBar(id, pct, color) {
    const e = document.getElementById(id);
    if (!e) return;
    e.style.width = Math.min(100, Math.max(0, pct)) + '%';
    if (color) e.style.background = color;
}

// ── Render one payload ───────────────────────────────────────
function render(d) {
    // Solar
    const sMw = parseFloat(d.solar?.mw ?? 0);
    setText('kpiSolarMw',    sMw.toFixed(1));
    setText('kpiSolarV',     parseFloat(d.solar?.v  ?? 0).toFixed(2));
    setText('kpiSolarMa',    parseFloat(d.solar?.ma ?? 0).toFixed(1));
    setText('kpiSolarShare', parseFloat(d.solar_share_pct ?? 0).toFixed(1));
    setBar('progSolar', sMw / SOLAR_MAX_MW * 100, '#facc15');

    // Wind
    const wMw = parseFloat(d.wind?.mw ?? 0);
    setText('kpiWindMw',  wMw.toFixed(1));
    setText('kpiWindV',   parseFloat(d.wind?.v     ?? 0).toFixed(2));
    setText('kpiWindMa',  parseFloat(d.wind?.ma    ?? 0).toFixed(1));
    setText('kpiWindRaw', parseFloat(d.wind?.raw_v ?? 0).toFixed(3));
    setBar('progWind', wMw / WIND_MAX_MW * 100, '#c084fc');

    // Battery
    const bV  = parseFloat(d.battery?.v  ?? 0);
    const bMa = parseFloat(d.battery?.ma ?? 0);
    setText('kpiBattV',  bV.toFixed(3));
    setText('kpiBattMa', bMa.toFixed(1));

    const battPct = (bV - BATT_MIN_V) / (BATT_MAX_V - BATT_MIN_V) * 100;
    const battColor = bV > 3.7 ? '#4ade80' : bV > 3.5 ? '#facc15' : '#f87171';
    setBar('progBatt', battPct, battColor);

    const bState  = d.battery?.state ?? 'idle';
    const stateBadge = document.getElementById('battStateBadge');
    if (stateBadge) {
        stateBadge.textContent = bState;
        stateBadge.className = 'tier-badge ' + (
            bState === 'charging'    ? 'tier-1' :
            bState === 'discharging' ? 'tier-4' : 'tier-2'
        );
    }

    const baMaEl = document.getElementById('kpiBattMa');
    if (baMaEl) baMaEl.style.color = bMa >= 0 ? '#4ade80' : '#f87171';

    // Energy
    setText('kpiSolarMwh', parseFloat(d.solar_mwh ?? 0).toFixed(4));
    setText('kpiWindMwh',  parseFloat(d.wind_mwh  ?? 0).toFixed(4));

    // Load & shares
    setText('kpiLoadMw',    parseFloat(d.load_mw ?? 0).toFixed(1));
    setText('shareBar',     parseFloat(d.solar_share_pct ?? 0).toFixed(1));
    setText('shareWindBar', parseFloat(d.wind_share_pct  ?? 0).toFixed(1));
    setText('kpiSeq',       d.seq ?? '—');

    // Header
    setText('uptimeEl', `Uptime ${d.uptime_s ?? 0}s`);
    setText('lastSeen', new Date().toLocaleTimeString());

    // Raw JSON
    const rawEl = document.getElementById('rawJson');
    if (rawEl) rawEl.textContent = JSON.stringify(d, null, 2);

    pushChart(d);
}

// ── Stale watchdog ───────────────────────────────────────────
let g_lastFetchMs = 0;
setInterval(() => {
    if (g_lastFetchMs === 0) return;
    const pill = document.getElementById('connPill');
    if (!pill) return;
    const stale = Date.now() - g_lastFetchMs > 5000;
    if (stale) {
        pill.textContent = '⚠ Stale';
        pill.className   = 'conn-pill conn-stale';
    }
}, 2000);

// ── Poll Firebase every 1 s ──────────────────────────────────
async function poll() {
    const pill = document.getElementById('connPill');
    try {
        const r = await fetch(LIVE_URL + '?nocache=' + Date.now(),
                              { cache: 'no-store' });
        if (!r.ok) throw new Error(`HTTP ${r.status}`);
        const data = await r.json();
        if (!data) throw new Error('null payload');

        g_lastFetchMs = Date.now();
        if (pill) { pill.textContent = '● Live'; pill.className = 'conn-pill conn-online'; }
        render(data);
    } catch (err) {
        if (pill) { pill.textContent = '● Offline'; pill.className = 'conn-pill conn-offline'; }
        console.warn('[SEHIN] Fetch error:', err.message);
    }
}

setInterval(poll, 1000);
poll();
