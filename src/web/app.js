'use strict';

const $ = id => document.getElementById(id);
const message = text => { $('message').textContent = text; };

$('token').value = localStorage.getItem('token') ?? '';
$('token').addEventListener('input', () => localStorage.setItem('token', $('token').value));
const authorization = () => ({ Authorization: 'Bearer ' + $('token').value });

async function request(path, options) {
  const r = await fetch(path, options);
  const body = r.status === 204 ? null : await r.json();
  if (!r.ok) throw new Error(body.error);
  return body;
}

function show(list, rows) {
  list.replaceChildren(...rows.map(([name, value]) => {
    const row = document.createElement('div');
    row.append(document.createElement('dt'), document.createElement('dd'));
    row.children[0].textContent = name;
    row.children[1].textContent = value;
    return row;
  }));
}

// --- live values ---

const number = (x, digits, unit) => (x === null ? '–' : `${x.toFixed(digits)} ${unit}`);
const percent = x => number(x === null ? null : x * 100, 1, '%');

async function pollStatus() {
  try {
    const s = await request('/api/status', { signal: AbortSignal.timeout(3000) });
    show($('status'), [
      ['Mode', s.mode],
      ['Brew', s.brewing ? 'running' : 'off'],
      ['NTC1', number(s.ntc1_c, 1, '°C')],
      ['Puck, from NTC1', number(s.puck_c, 1, '°C')],
      ['Probe', number(s.probe_c, 1, '°C')],
      ['Heater, 1 s', percent(s.heater_duty_1s)],
      ['Heater, 10 s', percent(s.heater_duty_10s)],
      ['Pump', percent(s.pump_power)],
      ['Flow', s.flow_ml_s === null ? number(s.flow_hz, 1, 'pulses/s') : number(s.flow_ml_s, 2, 'ml/s')],
      ['Flow total', `${s.flow_pulses} pulses`],
      ['E-FAST duty', percent(s.ef1_duty)],
      ['Mains', number(s.mains_hz, 2, 'Hz')],
      ['50/60 signal', `${s.zc_mode}, ${number(s.zc_raw_hz, 1, 'Hz')}, ${percent(s.zc_raw_duty)} high`],
      ['Pressure', number(s.pressure_v, 3, 'V')],
    ]);
    $('connection').textContent = 'connected';
    if (s.last_log !== lastLog) {
      await loadLogs();
      lastLog = s.last_log;
    }
  } catch {
    $('connection').textContent = 'no connection';
  }
  setTimeout(pollStatus, 1000);
}

// --- brew logs ---

let lastLog;  // undefined: not loaded yet

const twoDigits = x => String(x).padStart(2, '0');

// Local time, also usable in a file name. The clock of the device needs an NTP server.
function timeText(unix) {
  if (unix === null) return 'unknown';
  const d = new Date(unix * 1000);
  return `${[d.getFullYear(), d.getMonth() + 1, d.getDate()].map(twoDigits).join('-')} `
    + [d.getHours(), d.getMinutes()].map(twoDigits).join(':');
}

function logRow(log) {
  const row = document.createElement('tr');
  for (const text of [`#${log.id}`, timeText(log.start_unix), `${log.brew_s.toFixed(1)} s`, `${Math.ceil(log.bytes / 1024)} KB`]) {
    row.insertCell().textContent = text;
  }
  const date = log.start_unix === null ? '' : `-${timeText(log.start_unix).replace(' ', '-').replace(':', '')}`;
  const file = `brew-${log.id}${date}`;
  const links = row.insertCell();
  for (const [type, name] of [['csv', `${file}.csv`], ['json', `${file}.json`]]) {
    const link = document.createElement('a');
    Object.assign(link, { href: `/api/logs/${log.id}.${type}`, download: name });
    link.textContent = type === 'csv' ? 'CSV' : 'parameters';
    links.append(link, ' ');
  }
  const button = document.createElement('button');
  button.textContent = 'Delete';
  button.addEventListener('click', () => deleteLog(log.id));
  row.insertCell().append(button);
  return row;
}

async function loadLogs() {
  const logs = await request('/api/logs');
  $('logs').replaceChildren(...logs.map(logRow));
  $('no-logs').hidden = logs.length > 0;
}

async function deleteLog(id) {
  if (!confirm(`Delete log #${id}?`)) return;
  try {
    await request(`/api/logs/${id}`, { method: 'DELETE', headers: authorization() });
    message(`Log #${id} deleted.`);
    await loadLogs();
  } catch (error) {
    message(error.message);
  }
}

// --- parameters ---

function fillParams(params) {
  for (const input of $('fields').querySelectorAll('input')) {
    input.value = params[input.dataset.group][input.dataset.name];
  }
}

async function loadParams() {
  const schema = await request('/api/params/schema');
  $('fields').replaceChildren(...schema.map(f => {
    const label = document.createElement('label');
    const input = document.createElement('input');
    const range = document.createElement('small');
    Object.assign(input, { type: 'number', step: 'any', min: f.min, max: f.max, required: true });
    Object.assign(input.dataset, { group: f.group, name: f.name });
    range.textContent = `${f.min} to ${f.max} ${f.unit}, default ${f.default}`;
    label.append(`${f.group}.${f.name}`, input, range);
    return label;
  }));
  fillParams(await request('/api/params'));
}

async function saveParams(params) {
  try {
    fillParams(await request('/api/params', {
      method: 'PUT', headers: authorization(), body: JSON.stringify(params),
    }));
    message('Parameters saved.');
  } catch (error) {
    message(error.message);
  }
}

$('params').addEventListener('submit', event => {
  event.preventDefault();
  const params = {};
  for (const input of $('fields').querySelectorAll('input')) {
    (params[input.dataset.group] ??= {})[input.dataset.name] = input.valueAsNumber;
  }
  saveParams(params);
});

$('export').addEventListener('click', async () => {
  try {
    const text = JSON.stringify(await request('/api/params'), null, 2) + '\n';
    const link = document.createElement('a');
    link.href = URL.createObjectURL(new Blob([text], { type: 'application/json' }));
    link.download = 'sage-params.json';
    link.click();
    URL.revokeObjectURL(link.href);
  } catch (error) {
    message(error.message);
  }
});

$('import').addEventListener('change', async () => {
  const text = await $('import').files[0].text();
  $('import').value = '';
  try {
    await saveParams(JSON.parse(text));
  } catch {
    message('The file is not valid JSON.');
  }
});

// --- firmware ---

async function loadDiag() {
  const d = await request('/api/diag');
  show($('diag'), [
    ['Version', d.version],
    ['Partition', d.partition],
    ['Image', d.image_state === 'pending' ? 'not confirmed yet' : 'confirmed'],
    ['Clock', d.time_unix === null ? 'not set' : timeText(d.time_unix)],
    ['WiFi signal', `${d.rssi_dbm} dBm`],
    ['Free memory', `${Math.round(d.heap_free / 1024)} KB`],
  ]);
}

$('ota').addEventListener('submit', event => {
  event.preventDefault();
  // fetch() has no upload progress.
  const xhr = new XMLHttpRequest();
  const done = text => { $('progress').hidden = true; message(text); };
  xhr.upload.onprogress = e => { $('progress').value = e.loaded / e.total; };
  xhr.onload = () => done(xhr.status === 204
    ? 'Update installed, the device restarts. It is confirmed after one minute of normal operation.'
    : JSON.parse(xhr.responseText).error);
  xhr.onerror = () => done('Upload failed.');
  xhr.open('POST', '/api/ota');
  xhr.setRequestHeader('Authorization', authorization().Authorization);
  $('progress').hidden = false;
  message('Uploading…');
  xhr.send($('image').files[0]);
});

pollStatus();
loadParams().catch(error => message(error.message));
loadDiag().catch(error => message(error.message));
setInterval(() => loadDiag().catch(() => {}), 10000);
