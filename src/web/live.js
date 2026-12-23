'use strict';

// Live charts: binary log samples over the WebSocket, decoded with the field list of the firmware.
(() => {
  const WINDOW_S = 180;
  const RECONNECT_MS = 2000;
  const SILENCE_MS = 10000;  // a download or an update can block the stream for some seconds
  const SIZE = { u8: 1, u32: 4, f32: 4 };
  const READ = {
    u8: (view, offset) => view.getUint8(offset),
    u32: (view, offset) => view.getUint32(offset, true),
    f32: (view, offset) => view.getFloat32(offset, true),
  };

  const clockTime = uPlot.fmtDate('{HH}:{mm}:{ss}');
  const fixed = digits => x => (x === null ? '–' : x.toFixed(digits));
  const line = (label, color, value, format) => ({ label, color, value, format });

  // One unit per chart. `value` gets a decoded sample and may return NaN.
  const charts = [
    {
      title: () => 'Temperature (°C)',
      lines: [line('NTC1', '--ntc1', s => s.ntc1_c, fixed(1)), line('Probe', '--probe', s => s.probe_c, fixed(1))],
    },
    {
      title: () => 'Power (%)',
      range: [0, 100],
      lines: [
        line('Heater, 1 s', '--heater', s => s.heater_duty_1s * 100, fixed(0)),
        line('Pump', '--pump', s => s.pump_power * 100, fixed(0)),
      ],
    },
    {
      title: () => (calibrated ? 'Flow (ml/s)' : 'Flow (pulses/s)'),
      lines: [line('Flow', '--flow', s => (calibrated ? s.flow_ml_s : s.flow_hz), fixed(2))],
    },
  ];

  let calibrated = false;  // flow meter
  let drawing = false;

  const css = name => getComputedStyle(document.documentElement).getPropertyValue(name).trim();
  const width = () => document.getElementById('charts').clientWidth;

  function build(chart) {
    chart.plot?.destroy();
    const axis = { stroke: css('--text'), grid: { stroke: css('--grid'), width: 1 }, ticks: { stroke: css('--grid') } };
    chart.plot = new uPlot({
      width: width(),
      height: 180,
      cursor: { sync: { key: 'live' }, drag: { x: false, y: false } },
      scales: { y: chart.range ? { range: chart.range } : {} },
      axes: [{ ...axis, space: 80, values: (_, times) => times.map(t => clockTime(new Date(t * 1000))) }, { ...axis, size: 50 }],
      series: [
        { label: 'Time', value: (_, t) => (t == null ? '–' : clockTime(new Date(t * 1000))) },
        ...chart.lines.map(l => ({
          label: l.label, stroke: css(l.color), width: 2, points: { show: false }, value: (_, x) => l.format(x ?? null),
        })),
      ],
    }, chart.data, chart.element);
  }

  function setTitles() {
    for (const chart of charts) chart.heading.textContent = chart.title();
  }

  function draw() {
    if (drawing) return;
    drawing = true;
    requestAnimationFrame(() => {
      drawing = false;
      for (const chart of charts) chart.plot.setData(chart.data);
    });
  }

  // Without a sample: a gap in the lines.
  function append(time, sample) {
    for (const chart of charts) {
      const [times, ...values] = chart.data;
      if (times.length > 0 && time <= times.at(-1)) continue;
      times.push(time);
      chart.lines.forEach((l, i) => {
        const x = sample ? l.value(sample) : NaN;
        values[i].push(Number.isFinite(x) ? x : null);
      });
      while (times[0] < time - WINDOW_S) chart.data.forEach(column => column.shift());
    }
    draw();
  }

  function decode(fields, buffer) {
    const view = new DataView(buffer);
    const sample = {};
    let offset = 0;
    for (const f of fields) {
      sample[f.name] = READ[f.type](view, offset);
      offset += SIZE[f.type];
    }
    return sample;
  }

  function receive(sample, clock) {
    if (sample.t_ms === clock.last) return;
    clock.last = sample.t_ms;
    clock.offset ??= Date.now() - sample.t_ms;  // the device does not know the time of day

    const now = Number.isFinite(sample.flow_ml_s);
    if (now !== calibrated) {  // the old values have another unit
      calibrated = now;
      charts.at(-1).data[1].fill(null);
      setTitles();
    }
    append((sample.t_ms + clock.offset) / 1000, sample);
  }

  async function connect() {
    const retry = () => setTimeout(connect, RECONNECT_MS);
    let fields;
    try {
      // Every time, because the firmware may have changed.
      const response = await fetch('/api/fields', { signal: AbortSignal.timeout(SILENCE_MS) });
      if (!response.ok) throw new Error(response.statusText);
      fields = await response.json();
    } catch {
      retry();
      return;
    }
    const clock = {};
    const socket = new WebSocket(`ws://${location.host}/ws`);
    let silence;
    let closed = false;
    const close = () => {
      if (closed) return;
      closed = true;
      clearTimeout(silence);
      socket.close();
      append(Date.now() / 1000, null);
      retry();
    };
    const alive = () => {
      clearTimeout(silence);
      silence = setTimeout(close, SILENCE_MS);
    };
    socket.binaryType = 'arraybuffer';
    socket.onmessage = event => {
      if (closed) return;
      alive();
      receive(decode(fields, event.data), clock);
    };
    socket.onclose = close;
    alive();
  }

  for (const chart of charts) {
    chart.data = [[], ...chart.lines.map(() => [])];
    chart.element = document.createElement('div');
    chart.element.className = 'chart';
    chart.heading = document.createElement('h3');
    chart.element.append(chart.heading);
    document.getElementById('charts').append(chart.element);
    build(chart);
  }
  setTitles();
  new ResizeObserver(() => {
    for (const chart of charts) {
      if (chart.plot.width !== width()) chart.plot.setSize({ width: width(), height: 180 });
    }
  }).observe(document.getElementById('charts'));
  matchMedia('(prefers-color-scheme: dark)').addEventListener('change', () => charts.forEach(build));
  connect();
})();
