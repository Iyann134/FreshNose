'use strict';

const $ = (id) => document.getElementById(id);
const FIELD_METRICS = [
  { field: 1, label: 'Suhu (°C)' },
  { field: 2, label: 'Kelembapan (%)' },
  { field: 3, label: 'MQ-135 (ADC)' },
  { field: 4, label: 'MQ-3 (ADC)' },
  { field: 5, label: 'ID Pengukuran' }
];
const STATUS = {
  0: { label: 'Segar', className: 'status-fresh' },
  1: { label: 'Kualitas mulai menurun', className: 'status-warning' },
  2: { label: 'Perlu segera diperiksa/dikonsumsi', className: 'status-danger' }
};
const INVALID_STATUS = { label: 'Data tidak valid', className: 'status-invalid' };
const THRESHOLDS = { medium: 1200, high: 2200 };
const SESSION_KEY = 'freshnose-session';

let feeds = [];
let busy = false;
const charts = {};

function numberValue(value) {
  if (value == null || String(value).trim() === '') return null;
  const parsed = Number(value);
  return Number.isFinite(parsed) ? parsed : null;
}

function formatValue(value) {
  return numberValue(value) ?? '—';
}

function formatTimestamp(value) {
  const date = new Date(value);
  if (!Number.isFinite(date.getTime())) return '—';
  return date.toLocaleString('id-ID', { timeZone: 'Asia/Jakarta' });
}

function readSensorValues(feed) {
  const suhu = numberValue(feed.field1);
  const kelembapan = numberValue(feed.field2);
  const mq135 = numberValue(feed.field3);
  const mq3 = numberValue(feed.field4);

  if (suhu === null || suhu < 0 || suhu > 60 ||
      kelembapan === null || kelembapan < 0 || kelembapan > 100 ||
      mq135 === null || mq135 < 0 ||
      mq3 === null || mq3 < 0) {
    return null;
  }

  return { suhu, kelembapan, mq135, mq3 };
}

function classifyValues(values) {
  if (values.mq135 >= THRESHOLDS.high || values.mq3 >= THRESHOLDS.high) return 2;
  if (values.mq135 >= THRESHOLDS.medium || values.mq3 >= THRESHOLDS.medium) return 1;
  return 0;
}

function classifyFeedHistory(records) {
  const ordered = [...records].sort((a, b) => {
    return Date.parse(a.created_at) - Date.parse(b.created_at);
  });
  const result = new Map();
  let confirmedCode = 0;
  let candidateCode = null;
  let candidateCount = 0;

  for (const feed of ordered) {
    const values = readSensorValues(feed);
    if (!values) {
      result.set(feed, INVALID_STATUS);
      candidateCode = null;
      candidateCount = 0;
      continue;
    }

    const observedCode = classifyValues(values);
    if (observedCode === confirmedCode) {
      candidateCode = null;
      candidateCount = 0;
    } else if (observedCode !== candidateCode) {
      candidateCode = observedCode;
      candidateCount = 1;
    } else {
      candidateCount++;
      if (candidateCount >= 2) {
        confirmedCode = candidateCode;
        candidateCode = null;
        candidateCount = 0;
      }
    }

    const state = STATUS[confirmedCode];
    result.set(feed, candidateCode === null
      ? state
      : { ...state, pending: STATUS[candidateCode].label });
  }

  return result;
}

function applyStatus(state, feed) {
  const card = $('status-card');
  card.className = `hero ${state.className}`;
  $('status').textContent = state.label;

  if (state === INVALID_STATUS) {
    $('status-note').textContent =
      'Data sensor ThingSpeak tidak tersedia atau berada di luar rentang valid.';
  } else if (state.pending) {
    $('status-note').textContent =
      `Status dihitung website, bukan dikirim oleh LED ESP32. Perubahan ke "${state.pending}" menunggu satu data valid berikutnya.`;
  } else {
    $('status-note').textContent =
      'Status dihitung website dari MQ-135/MQ-3 menggunakan ambang firmware, bukan dikirim langsung oleh LED ESP32.';
  }

  $('updated').textContent = feed
    ? `Waktu diterima cloud: ${formatTimestamp(feed.created_at)}`
    : 'Waktu diterima cloud: —';
}

function updateChart(id, series, scales) {
  if (!window.Chart) return;

  const data = {
    labels: feeds.map((feed) => formatTimestamp(feed.created_at)),
    datasets: series.map(([label, field, color, axis]) => ({
      label,
      data: feeds.map((feed) => numberValue(feed[`field${field}`])),
      borderColor: color,
      yAxisID: axis,
      pointRadius: 0,
      tension: 0.2
    }))
  };

  if (charts[id]) {
    charts[id].data = data;
    charts[id].update();
    return;
  }

  charts[id] = new Chart($(id), {
    type: 'line',
    data,
    options: { scales }
  });
}

function render() {
  const latest = feeds.length ? feeds[feeds.length - 1] : null;
  const statuses = classifyFeedHistory(feeds);
  applyStatus(latest ? statuses.get(latest) : INVALID_STATUS, latest);

  $('metrics').replaceChildren(...FIELD_METRICS.map(({ field, label }) => {
    const article = document.createElement('article');
    const title = document.createElement('p');
    const value = document.createElement('div');
    title.textContent = label;
    value.className = 'metric';
    value.textContent = latest ? formatValue(latest[`field${field}`]) : '—';
    article.append(title, value);
    return article;
  }));

  $('rows').replaceChildren(...feeds.slice().reverse().map((feed) => {
    const row = document.createElement('tr');
    const state = statuses.get(feed) ?? INVALID_STATUS;
    const values = [
      formatTimestamp(feed.created_at),
      formatValue(feed.field5),
      formatValue(feed.field1),
      formatValue(feed.field2),
      formatValue(feed.field3),
      formatValue(feed.field4),
      state.label
    ];
    for (const value of values) {
      const cell = document.createElement('td');
      cell.textContent = value;
      row.append(cell);
    }
    return row;
  }));

  updateChart('gas', [
    ['MQ-135', 3, '#27884d', 'y'],
    ['MQ-3', 4, '#d4a51e', 'y']
  ], {
    y: { min: 0, max: 4095 }
  });
  updateChart('env', [
    ['Suhu', 1, '#d97735', 'y'],
    ['Kelembapan', 2, '#3979bd', 'rh']
  ], {
    y: { position: 'left' },
    rh: { position: 'right', min: 0, max: 100 }
  });
}

async function load() {
  if (busy) return;
  if (!/^\d+$/.test(String(CONFIG.channel))) {
    $('connection').textContent = 'Isi Channel ID di config.js';
    render();
    return;
  }

  busy = true;
  const controller = new AbortController();
  const timeout = setTimeout(() => controller.abort(), 10000);

  try {
    const response = await fetch(
      `https://api.thingspeak.com/channels/${CONFIG.channel}/feeds.json?results=${$('limit').value}`,
      { signal: controller.signal, cache: 'no-store' }
    );
    if (!response.ok) throw new Error(`ThingSpeak HTTP ${response.status}`);

    const payload = await response.json();
    if (!Array.isArray(payload.feeds)) throw new Error('Respons ThingSpeak tidak memiliki daftar feeds');

    feeds = payload.feeds;
    render();

    if (!feeds.length) {
      $('connection').textContent = 'Belum ada data ThingSpeak';
      return;
    }

    const latestTime = Date.parse(feeds[feeds.length - 1].created_at);
    $('connection').textContent = Number.isFinite(latestTime) &&
      Date.now() - latestTime > 180000
      ? 'Data cloud terakhir sudah lebih dari 3 menit'
      : 'Data cloud terbaru';
  } catch (error) {
    console.error('Gagal memuat data ThingSpeak:', error);
    $('connection').textContent = feeds.length
      ? 'Gagal akses cloud — menampilkan data terakhir yang diterima'
      : 'Gagal akses cloud — data sensor tidak tersedia';
  } finally {
    clearTimeout(timeout);
    busy = false;
  }
}

function csvCell(value) {
  return `"${String(value ?? '').replaceAll('"', '""')}"`;
}

function downloadCsv() {
  if (!feeds.length) return;

  const statuses = classifyFeedHistory(feeds);
  const rows = [
    ['created_at', 'field1_suhu_c', 'field2_kelembapan_pct', 'field3_mq135_adc',
      'field4_mq3_adc', 'field5_id_pengukuran', 'status_website'],
    ...feeds.map((feed) => [
      feed.created_at,
      feed.field1 ?? '',
      feed.field2 ?? '',
      feed.field3 ?? '',
      feed.field4 ?? '',
      feed.field5 ?? '',
      (statuses.get(feed) ?? INVALID_STATUS).label
    ])
  ];
  const csv = rows.map((row) => row.map(csvCell).join(',')).join('\n');
  const url = URL.createObjectURL(new Blob([csv], { type: 'text/csv;charset=utf-8' }));
  const link = document.createElement('a');
  link.href = url;
  link.download = 'freshnose.csv';
  link.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

function updateSession() {
  const raw = localStorage.getItem(SESSION_KEY);
  let session = null;
  if (raw) {
    try {
      session = JSON.parse(raw);
    } catch (error) {
      console.error('Data sesi FreshNose di localStorage tidak valid:', error);
    }
  }

  if (!session || !Number.isFinite(Number(session.start))) {
    $('session').textContent = 'Belum dimulai';
    return;
  }

  const minutes = Math.max(0, Math.floor((Date.now() - Number(session.start)) / 60000));
  $('session').textContent = `${session.label || 'Pisang'} · ${minutes} menit (lokal)`;
}

$('refresh').addEventListener('click', load);
$('limit').addEventListener('change', load);
$('csv').addEventListener('click', downloadCsv);
$('start').addEventListener('click', () => {
  localStorage.setItem(SESSION_KEY, JSON.stringify({
    label: $('label').value || 'Pisang',
    start: Date.now()
  }));
  updateSession();
});
$('reset').addEventListener('click', () => {
  localStorage.removeItem(SESSION_KEY);
  updateSession();
});

updateSession();
render();
load();
setInterval(updateSession, 1000);
setInterval(load, CONFIG.refresh);
