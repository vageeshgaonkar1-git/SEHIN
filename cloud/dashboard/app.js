// ============================================================
//  SEHIN Dashboard — app.js
//  MQTT.js over WSS → HiveMQ Cloud → live telemetry & alerts.
//  Owner: Member 3 — Cloud, MQTT & UI
// ============================================================

// ── Config ──────────────────────────────────────────────────
// config.js (gitignored) must define SEHIN_CONFIG before this script.
const BROKER_URL = typeof SEHIN_CONFIG !== 'undefined'
    ? SEHIN_CONFIG.brokerUrl  : 'wss://CONFIGURE_ME:8884/mqtt';
const MQTT_USER  = typeof SEHIN_CONFIG !== 'undefined'
    ? SEHIN_CONFIG.username   : 'dashboard_ro';
const MQTT_PASS  = typeof SEHIN_CONFIG !== 'undefined'
    ? SEHIN_CONFIG.password   : '';
const NODE_ID    = typeof SEHIN_CONFIG !== 'undefined'
    ? SEHIN_CONFIG.nodeId     : 'node01';

const TOPIC_TELEM  = `sehin/${NODE_ID}/telemetry`;
const TOPIC_ALERTS = `sehin/${NODE_ID}/alerts`;
const TOPIC_STATUS = `sehin/${NODE_ID}/status`;

// ── Stale watchdog ───────────────────────────────────────────
let g_lastMsgMs   = 0;
let g_nextWakeS   = 300;
const STALE_MULT  = 2.5;

// ── Chart data ───────────────────────────────────────────────
const MAX_PTS = 60;
const times = [];
const dataSolar = [], dataWind = [], dataSoc = [], dataBattV = [];

// ── Chart.js setup ──────────────────────────────────────────
const chartCfgBase = {
    type: 'line',
    options: {
        responsive: true, maintainAspectRatio: false,
        animation: { duration: 0 },
        plugins: { legend: { labels: { color: '#94a3b8', font: { size: 10 } } } },
        scales: {
            x: { ticks: { color: '#475569', font: { size: 9 } }, grid: { color: '#1f2d40' } },
            y: { ticks: { color: '#475569', font: { size: 9 } }, grid: { color: '#1f2d40' } }
        }
    }
};

const powerChart = new Chart(document.getElementById('chartPower'), {
    ...chartCfgBase,
    data: {
        labels: times,
        datasets: [
            { label: 'Solar mW', data: dataSolar, borderColor: '#facc15',
              backgroundColor: 'rgba(250,204,21,0.08)', tension: 0.3, pointRadius: 2 },
            { label: 'Wind mW',  data: dataWind,  borderColor: '#c084fc',
              backgroundColor: 'rgba(192,132,252,0.08)', tension: 0.3, pointRadius: 2 }
        ]
    }
});

const socChart = new Chart(document.getElementById('chartSoc'), {
    ...chartCfgBase,
    data: {
        labels: times,
        datasets: [
            { label: 'SOC %',  data: dataSoc,   borderColor: '#22d3ee',
              backgroundColor: 'rgba(34,211,238,0.08)', tension: 0.3, pointRadius: 2,
              yAxisID: 'yL' },
            { label: 'V_batt', data: dataBattV, borderColor: '#4ade80',
              backgroundColor: 'rgba(74,222,128,0.08)', tension: 0.3, pointRadius: 2,
              yAxisID: 'yR' }
        ]
    },
    options: {
        ...chartCfgBase.options,
        scales: {
            x:  { ticks: { color: '#475569', font: { size: 9 } }, grid: { color: '#1f2d40' } },
            yL: { type: 'linear', position: 'left',  min: 0, max: 100,
                  ticks: { color: '#22d3ee', font: { size: 9 } }, grid: { color: '#1f2d40' } },
            yR: { type: 'linear', position: 'right', min: 3.0, max: 4.3,
                  ticks: { color: '#4ade80', font: { size: 9 } }, grid: { drawOnChartArea: false } }
        }
    }
});

function pushChart(d) {
    const t = new Date().toLocaleTimeString();
    times.push(t);
    dataSolar.push(d.power.solar_mw);
    dataWind.push(d.power.wind_mw);
    dataSoc.push(d.battery.soc_pct);
    dataBattV.push(d.battery.voltage_v);
    if (times.length > MAX_PTS) {
        [times, dataSolar, dataWind, dataSoc, dataBattV]
            .forEach(a => a.shift());
    }
    powerChart.update('none');
    socChart.update('none');
}

// ── DOM helpers ─────────────────────────────────────────────
function setText(id, val)  { const e = document.getElementById(id); if (e) e.textContent = val; }
function setColor(id, col) { const e = document.getElementById(id); if (e) e.style.color = col; }

const TIER_NAMES  = ['','FULL','NORMAL','ECO','LOW_POWER','CRITICAL','HIBERNATE'];
const TIER_COLORS = ['','#4ade80','#22d3ee','#facc15','#fb923c','#f87171','#c084fc'];

function renderTelemetry(d) {
    g_lastMsgMs = Date.now();
    g_nextWakeS = d.next_wake_s ?? 300;

    // SOC
    setText('kpiSoc',     d.battery.soc_pct.toFixed(1));
    setText('kpiSocSrc',  d.battery.soc_src);
    document.getElementById('progSoc').style.width = d.battery.soc_pct + '%';
    document.getElementById('progSoc').style.background =
        d.battery.soc_pct > 50 ? '#22d3ee' : d.battery.soc_pct > 20 ? '#facc15' : '#f87171';

    // Battery
    setText('kpiBattV',    d.battery.voltage_v.toFixed(3));
    setText('kpiBattI',    d.battery.current_ma.toFixed(1));
    setText('kpiBattTemp', d.battery.temp_c.toFixed(1) + ' °C');
    setColor('kpiBattI', d.battery.current_ma >= 0 ? '#4ade80' : '#f87171');

    // Solar
    setText('kpiSolarMw',    d.power.solar_mw.toFixed(1));
    setText('kpiSolarV',     d.power.solar_v.toFixed(2));
    setText('kpiSolarShare', d.power.solar_share_pct.toFixed(1));

    // Wind
    setText('kpiWindMw',    d.power.wind_mw.toFixed(1));
    setText('kpiWindRpm',   d.harvesting.vawt_rpm);
    setText('kpiWindShare', d.power.wind_share_pct.toFixed(1));

    // Tier
    const tier = d.battery.sleep_tier;
    const tb   = document.getElementById('tierBadge');
    if (tb) {
        tb.textContent = TIER_NAMES[tier] ?? '?';
        tb.className   = `tier-badge tier-${tier}`;
    }
    setText('nextWake', d.next_wake_s);
    setText('autonomy', d.battery.autonomy_hrs.toFixed(1));

    // Tracker
    setText('kpiAz', Math.round(d.harvesting.azimuth_deg));
    setText('kpiEl', Math.round(d.harvesting.elevation_deg));
    // Rotate az needle (0° = North, clockwise)
    const needle = document.getElementById('azNeedle');
    if (needle) {
        const ang = d.harvesting.azimuth_deg - 90;  // SVG x-right = East
        const rad = ang * Math.PI / 180;
        const r = 35;
        const x2 = 50 + r * Math.cos(rad);
        const y2 = 50 - r * Math.sin(rad);
        needle.setAttribute('x2', x2.toFixed(1));
        needle.setAttribute('y2', y2.toFixed(1));
    }

    // Environment
    setText('kpiLux', d.environment.lux.toFixed(0));
    const rainEl = document.getElementById('kpiRain');
    if (rainEl) {
        rainEl.textContent = d.environment.raining ? '🌧 WET' : '☀ DRY';
        rainEl.style.color = d.environment.raining ? '#f87171' : '#4ade80';
    }
    setText('kpiEnvTemp',  d.environment.temp_c    != null ? d.environment.temp_c.toFixed(1)    : '—');
    setText('kpiHumidity', d.environment.humidity_pct != null ? d.environment.humidity_pct.toFixed(0) : '—');
    setText('kpiPressure', d.environment.pressure_hpa != null ? d.environment.pressure_hpa.toFixed(0) + ' hPa' : '—');

    // Faults
    const fa = document.getElementById('faultArea');
    if (fa) {
        if (d.faults && d.faults.length > 0) {
            fa.innerHTML = d.faults.map(f =>
                `<span class="fault-pill">${f}</span>`).join('');
        } else {
            fa.innerHTML = '<span style="color:#4ade80;font-size:0.7rem;">✓ No faults</span>';
        }
    }

    // Node info
    setText('infoWake',   d.wake);
    setText('infoFw',     d.fw);
    setText('infoActive', d.active_ms);
    setText('infoLoad',   d.power.load_mw.toFixed(1));
    setText('bootCount',  `Boot #${d.boot_count}`);
    setText('lastSeen',   new Date().toLocaleTimeString());

    pushChart(d);
}

// ── Stale watchdog ───────────────────────────────────────────
setInterval(() => {
    if (g_lastMsgMs === 0) return;
    const stale = (Date.now() - g_lastMsgMs) > g_nextWakeS * STALE_MULT * 1000;
    const pill = document.getElementById('connPill');
    if (stale && pill && pill.classList.contains('conn-online')) {
        pill.textContent = '⚠ Stale';
        pill.className = 'conn-pill conn-stale';
    }
}, 2000);

// ── MQTT connection ─────────────────────────────────────────
const clientId = 'sehin_dash_' + Math.random().toString(16).slice(2, 8);
const client   = mqtt.connect(BROKER_URL, {
    clientId,
    username: MQTT_USER,
    password: MQTT_PASS,
    reconnectPeriod: 3000,
    keepalive: 30,
});

client.on('connect', () => {
    const pill = document.getElementById('connPill');
    if (pill) { pill.textContent = '● Online'; pill.className = 'conn-pill conn-online'; }
    client.subscribe([TOPIC_TELEM, TOPIC_ALERTS, TOPIC_STATUS]);
    console.log('[SEHIN] MQTT connected, subscribed to topics');
});

client.on('disconnect', () => {
    const pill = document.getElementById('connPill');
    if (pill) { pill.textContent = '● Offline'; pill.className = 'conn-pill conn-offline'; }
});

client.on('error', (err) => {
    console.error('[SEHIN] MQTT error:', err.message);
});

client.on('message', (topic, payload) => {
    const str = payload.toString();
    try {
        if (topic === TOPIC_TELEM) {
            renderTelemetry(JSON.parse(str));
        } else if (topic === TOPIC_ALERTS) {
            const a = JSON.parse(str);
            console.warn('[SEHIN] ALERT:', a.alert);
            // Could show a toast notification here
        } else if (topic === TOPIC_STATUS) {
            console.log('[SEHIN] Status:', str);
        }
    } catch (e) {
        console.error('[SEHIN] Parse error:', e);
    }
});
