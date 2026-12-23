'use strict';

// Calibration helpers. The device collects the runs and points and proposes the parameters.
(() => {
  let state;
  let refresh;

  const row = texts => {
    const tr = document.createElement('tr');
    for (const text of texts) tr.insertCell().textContent = text;
    return tr;
  };

  function show(cal) {
    state = cal;
    const { flow, ntc1 } = cal;
    $('flowcal-start').textContent = flow.running ? 'Restart run' : 'Start run';
    $('flowcal-stop').disabled = !flow.running;
    $('flowcal-pulses').textContent = flow.running ? `${flow.pulses} pulses` : '';
    $('flowcal-runs').replaceChildren(...flow.runs.map((r, i) => (
      row([`${i + 1}`, `${r.pulses}`, number(r.grams, 1, 'g'), r.ppml.toFixed(3)]))));
    $('flowcal-remove').disabled = flow.runs.length === 0;
    $('flowcal-apply').disabled = !flow.proposal;
    $('flowcal-result').textContent = result(flow.runs, flow.proposal,
      p => `Mean: ${p.flow_ppml.toFixed(3)} pulses per ml`);

    $('ntc-points').replaceChildren(...ntc1.points.map((p, i) => (
      row([`${i + 1}`, number(p.ntc1_c, 2, '°C'), number(p.ntc1_spread_k, 2, 'K'), number(p.probe_c, 2, '°C')]))));
    $('ntc-remove').disabled = ntc1.points.length === 0;
    $('ntc-apply').disabled = !ntc1.proposal;
    $('ntc-result').textContent = result(ntc1.points, ntc1.proposal,
      p => `Correction at 93 °C: ${p.ntc1_map_offset.toFixed(2)} K, slope ${p.ntc1_map_slope.toFixed(3)} K/K`);

    clearTimeout(refresh);
    if (flow.running) refresh = setTimeout(load, 1000);
  }

  function result(entries, proposal, text) {
    if (proposal) return text(proposal.cal);
    return entries.length > 0 ? 'The result is out of range.' : '';
  }

  async function load() {
    try {
      show(await request('/api/cal'));
    } catch {
      refresh = setTimeout(load, 5000);
    }
  }

  // True on success.
  async function send(method, path, body) {
    try {
      show(await request(path, { method, headers: authorization(), body: body && JSON.stringify(body) }));
      message('');
      return true;
    } catch (error) {
      message(error.message);
      return false;
    }
  }

  $('flowcal-start').addEventListener('click', () => send('POST', '/api/flowcal/start'));
  $('flowcal').addEventListener('submit', async event => {
    event.preventDefault();
    if (await send('POST', '/api/flowcal/stop', { grams: $('grams').valueAsNumber })) $('grams').value = '';
  });
  $('flowcal-remove').addEventListener('click', () => send('DELETE', '/api/flowcal/run'));
  $('flowcal-apply').addEventListener('click', () => saveParams(state.flow.proposal));

  $('ntc-point').addEventListener('submit', async event => {
    event.preventDefault();
    const probe = $('probe').valueAsNumber;
    if (await send('POST', '/api/cal/ntc_point', Number.isNaN(probe) ? undefined : { probe_c: probe })) $('probe').value = '';
  });
  $('ntc-remove').addEventListener('click', () => send('DELETE', '/api/cal/ntc_point'));
  $('ntc-apply').addEventListener('click', () => saveParams(state.ntc1.proposal));

  for (const id of ['flowcal-stop', 'flowcal-remove', 'flowcal-apply', 'ntc-remove', 'ntc-apply']) $(id).disabled = true;
  load();
})();
