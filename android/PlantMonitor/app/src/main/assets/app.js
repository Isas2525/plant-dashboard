/* Plant Observatory — Web Bluetooth client for spresense_sensor_menu / BluetoothMonitor.h
 * Device name : SPR-PERIPHERAL
 * Service     : 0x3802  (BT SIG base UUID → 00003802-0000-1000-8000-00805f9b34fb)
 * Notify char : 0x4A02  (one "key=value\n" text line per notification, 12 lines per snapshot)
 */
(function () {
  'use strict';

  const DEVICE_NAME = 'SPR-PERIPHERAL';
  const SERVICE_UUID = 0x3802;
  const CHAR_UUID = 0x4a02;
  const STALE_MS = 6000;          // a full snapshot normally arrives every ~1.2 s
  const MAX_HISTORY = 4000;       // ~1 h at 1 snapshot/s, more than the largest range
  const MAX_RECONNECTS = 3;

  const META = {
    soil_pct: { title: 'Soil moisture', unit: '%', digits: 1 },
    temp_C: { title: 'Temperature', unit: '°C', digits: 1 },
    rh_pct: { title: 'Humidity', unit: '%', digits: 1 },
    co2_ppm: { title: 'Carbon dioxide', unit: 'ppm', digits: 0 },
  };
  const MICS = ['micA_dBFS', 'micB_dBFS', 'micC_dBFS', 'micD_dBFS'];
  const EXPORT_FIELDS = ['sample', 'soil_pct', 'soil_V', 'soil_raw', 'temp_C', 'rh_pct', 'co2_ppm', ...MICS, 'audio'];

  const $ = (id) => document.getElementById(id);
  const ui = {
    clock: $('clock'), dot: $('dot'), connection: $('connection'), lastUpdate: $('lastUpdate'),
    connect: $('connect'), disconnect: $('disconnect'), notice: $('notice'),
    chart: $('chart'), chartTitle: $('chartTitle'), range: $('range'), emptyChart: $('emptyChart'),
    minimum: $('minimum'), maximum: $('maximum'), meters: $('meters'), audioState: $('audioState'),
    micHint: $('micHint'), soilMeta: $('soilMeta'), exportBtn: $('export'), demoBtn: $('demo'),
  };

  const state = {
    history: [],
    latest: null,
    selected: 'soil_pct',
    device: null,
    characteristic: null,
    userDisconnect: false,
    reconnects: 0,
    demoTimer: null,
    demoSample: 0,
    mode: 'idle',   // idle | connecting | live | demo
    // status panel
    rssi: null,            // dBm, Android app only
    connectedSince: null,
    sessionReadings: 0,
    expected: 0,           // readings the board numbered since we started counting
    received: 0,           // readings that arrived complete
    lastSample: null,
    lastUp: null,
    events: [],            // {time, text, level}
    lastExport: null,
  };

  const decoder = new SnapshotDecoder(onSample);
  const textDecoder = new TextDecoder('utf-8');

  /* ---------- helpers ---------- */
  const fmt = (v, d) => (v === null || v === undefined || !Number.isFinite(v) ? '—' : v.toFixed(d));
  const timeStr = (t) => new Date(t).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit', second: '2-digit' });
  function setNotice(text, demo = false) {
    ui.notice.textContent = text;
    ui.notice.classList.toggle('demo-notice', demo);
  }
  let statusPanelReady = false;   // set once the status tiles exist
  function setStatus(label, dot) {
    ui.connection.textContent = label;
    ui.dot.className = 'dot' + (dot ? ' ' + dot : '');
    if (statusPanelReady) renderStatus();   // connection changes show up at once
  }
  function svgEl(name, attrs) {
    const el = document.createElementNS('http://www.w3.org/2000/svg', name);
    for (const k in attrs) el.setAttribute(k, attrs[k]);
    return el;
  }

  /* ---------- meters (built once) ---------- */
  const meterEls = MICS.map((key, i) => {
    const wrap = document.createElement('div');
    wrap.className = 'meter';
    wrap.innerHTML = '<div class="track"><div class="fill"></div></div><b>MIC ' + 'ABCD'[i] + '</b><span>— dBFS</span>';
    ui.meters.appendChild(wrap);
    return { fill: wrap.querySelector('.fill'), value: wrap.querySelector('span') };
  });

  /* ---------- incoming data ---------- */
  function onSample(sample) {
    trackSample(sample);
    state.latest = sample;
    state.history.push(sample);
    if (state.history.length > MAX_HISTORY) state.history.splice(0, state.history.length - MAX_HISTORY);
    render();
  }

  function onNotification(event) {
    const dv = event.target.value;
    const text = textDecoder.decode(new Uint8Array(dv.buffer, dv.byteOffset, dv.byteLength));
    decoder.feed(text);
  }

  /* ---------- Android app bridge ----------
   * Inside the Android app, MainActivity injects window.AndroidBle
   * (connect / reconnect / disconnect / saveCsv) and reports back by calling
   * window.__nativeBle({type:'status', state, message?, name?}) or
   * window.__nativeBle({type:'data', text}). In a normal browser AndroidBle
   * does not exist and Web Bluetooth is used instead. */
  const native = typeof window.AndroidBle === 'object' && window.AndroidBle ? window.AndroidBle : null;

  function onNativeEvent(ev) {
    if (!ev) return;
    if (ev.type === 'rssi') {
      state.rssi = Number.isFinite(ev.value) ? ev.value : null;
      renderStatus();
      return;
    }
    if (ev.type === 'data') {
      if (state.mode === 'live' && typeof ev.text === 'string') decoder.feed(ev.text);
      return;
    }
    switch (ev.state) {
      case 'permission':
        setStatus('Waiting for Bluetooth permission…', 'stale');
        setNotice('Allow “Nearby devices” (or Location on older Android) so the app can find the board.');
        break;
      case 'scanning':
        state.mode = 'connecting';
        setStatus('Searching for ' + DEVICE_NAME + '…', 'stale');
        setNotice('Searching… keep the phone near the board and close nRF Connect.');
        break;
      case 'connecting':
        state.mode = 'connecting';
        setStatus('Connecting…', 'stale');
        break;
      case 'connected':
        onConnected(ev.name || DEVICE_NAME);
        break;
      case 'disconnected':
        onLinkLost();
        break;
      case 'error':
        state.mode = 'idle';
        resetButtons();
        setStatus('Not connected', '');
        setNotice(ev.message || 'Bluetooth error. Try again.');
        break;
    }
  }
  window.__nativeBle = onNativeEvent;

  /* ---------- Bluetooth ---------- */
  function bluetoothProblem() {
    if (native) return null;
    if (!window.isSecureContext)
      return 'This page must be opened over HTTPS (or http://localhost). Bluetooth is blocked on plain http:// and file pages.';
    if (!navigator.bluetooth)
      return 'This browser has no Web Bluetooth. Use Chrome on Android (iPhone browsers do not support it).';
    return null;
  }

  async function connect() {
    const problem = bluetoothProblem();
    if (problem) { setNotice(problem); return; }
    stopDemo();
    ui.connect.disabled = true;
    state.userDisconnect = false;
    state.connectedSince = null;
    if (native) {
      state.reconnects = 0;
      state.mode = 'connecting';
      setStatus('Starting Bluetooth…', 'stale');
      native.connect();
      return;
    }
    try {
      setStatus('Choose your device…', '');
      const device = await navigator.bluetooth.requestDevice({
        filters: [{ name: DEVICE_NAME }, { services: [SERVICE_UUID] }],
        optionalServices: [SERVICE_UUID],
      });
      state.device = device;
      device.addEventListener('gattserverdisconnected', onGattDisconnected);
      state.reconnects = 0;
      await openGatt();
    } catch (err) {
      ui.connect.disabled = false;
      if (err && err.name === 'NotFoundError') {
        setStatus('Not connected', '');
        setNotice('No device chosen. If SPR-PERIPHERAL was not listed, close nRF Connect, reset the board and try again.');
      } else {
        setStatus('Connection failed', 'stale');
        setNotice('Could not connect: ' + (err && err.message ? err.message : err));
      }
    }
  }

  async function openGatt() {
    state.mode = 'connecting';
    setStatus('Connecting…', 'stale');
    const server = await state.device.gatt.connect();
    const service = await server.getPrimaryService(SERVICE_UUID);
    const ch = await service.getCharacteristic(CHAR_UUID);
    ch.addEventListener('characteristicvaluechanged', onNotification);
    decoder.reset();
    await ch.startNotifications();
    state.characteristic = ch;
    onConnected(state.device.name || DEVICE_NAME);
  }

  function onConnected(name) {
    if (!state.connectedSince) state.connectedSince = Date.now();
    decoder.reset();
    state.mode = 'live';
    state.reconnects = 0;
    ui.connect.hidden = true;
    ui.connect.disabled = false;
    ui.disconnect.hidden = false;
    setStatus('Connected · waiting for first reading', 'stale');
    setNotice('Connected to ' + name + '. A full reading takes about 1–2 seconds.');
  }

  function onGattDisconnected() {
    if (state.characteristic) state.characteristic.removeEventListener('characteristicvaluechanged', onNotification);
    state.characteristic = null;
    onLinkLost();
  }

  function retryLink() {
    if (state.userDisconnect || state.mode === 'demo') return;
    if (native) native.reconnect();
    else openGatt().catch(() => onGattDisconnected());
  }

  function onLinkLost() {
    decoder.reset(); // drop any half-received snapshot
    state.rssi = null;
    if (state.userDisconnect || state.mode === 'demo') return resetButtons();
    if (state.mode === 'idle') return; // already gave up or never connected
    if (state.reconnects < MAX_RECONNECTS) {
      state.reconnects++;
      state.mode = 'connecting';
      setStatus('Connection lost · reconnecting (' + state.reconnects + '/' + MAX_RECONNECTS + ')', 'stale');
      setTimeout(retryLink, 1500 * state.reconnects);
    } else {
      state.mode = 'idle';
      if (native) native.disconnect(); // stop retrying and let the screen sleep again
      resetButtons();
      setStatus('Disconnected', '');
      setNotice('Lost the board. Move the phone closer, then tap Connect device.');
    }
  }

  function disconnect() {
    state.userDisconnect = true;
    state.rssi = null;
    state.connectedSince = null;
    if (native) native.disconnect();
    else if (state.device && state.device.gatt.connected) state.device.gatt.disconnect();
    state.mode = 'idle';
    resetButtons();
    setStatus('Not connected', '');
    setNotice('Disconnected. Your readings stay on this page until you close it.');
  }

  function resetButtons() {
    ui.connect.hidden = false;
    ui.connect.disabled = false;
    ui.disconnect.hidden = true;
  }

  /* ---------- demo ---------- */
  function startDemo() {
    if (state.mode === 'demo') return stopDemo(true);
    if (state.mode === 'live') disconnect();
    state.mode = 'demo';
    state.connectedSince = Date.now();
    ui.demoBtn.textContent = 'Stop demo';
    setStatus('Demo data', 'live');
    setNotice('DEMO — these numbers are made up, not from your board.', true);
    const tick = () => {
      const t = Date.now() / 1000;
      const listening = Math.floor(t / 20) % 2 === 0;
      const lines = [
        'sample=' + ++state.demoSample,
        'soil_pct=' + (55 + 8 * Math.sin(t / 40)).toFixed(1),
        'soil_V=' + (2.1 + 0.2 * Math.sin(t / 40)).toFixed(3),
        'soil_raw=' + Math.round(400 + 20 * Math.sin(t / 40)),
        'temp_C=' + (24 + 1.5 * Math.sin(t / 60)).toFixed(1),
        'rh_pct=' + (60 + 5 * Math.cos(t / 50)).toFixed(1),
        'co2_ppm=' + Math.round(650 + 80 * Math.sin(t / 30)),
        ...MICS.map((m, i) => m + '=' + (listening ? (-55 + 15 * Math.random() + i * 3).toFixed(1) : 'NA')),
        'scd=ok', 'sd=log.csv', 'rtc=rx8130', 'up=' + Math.floor(performance.now() / 1000 + 5400),
        'audio=' + (listening ? 'listening' : 'off'),
      ];
      decoder.feed(lines.join('\n') + '\n');
    };
    tick();
    state.demoTimer = setInterval(tick, 1200);
  }

  function stopDemo(announce) {
    if (state.demoTimer) clearInterval(state.demoTimer);
    state.demoTimer = null;
    ui.demoBtn.textContent = 'Preview with demo data';
    if (state.mode === 'demo') {
      state.mode = 'idle';
      state.history = [];   // never mix demo numbers with real ones
      resetSessionStats();
      state.latest = null;
      render();
      if (announce) { setStatus('Not connected', ''); setNotice('Demo stopped. Demo readings were cleared.'); }
    }
  }

  /* ---------- export ---------- */
  function exportCsv() {
    if (!state.history.length) { setNotice('Nothing to export yet.'); return; }
    const rows = [['time', ...EXPORT_FIELDS].join(',')];
    for (const s of state.history) {
      rows.push([new Date(s.time).toISOString(), ...EXPORT_FIELDS.map((k) => (s[k] === null || s[k] === undefined ? 'NA' : s[k]))].join(','));
    }
    const csv = rows.join('\n') + '\n';
    const filename = 'spresense_readings_' + new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-') + (state.mode === 'demo' ? '_DEMO' : '') + '.csv';
    if (native && typeof native.saveCsv === 'function') {
      // WebView cannot download blob: links, so the app writes the file itself.
      setNotice(native.saveCsv(filename, csv));
      state.lastExport = Date.now();
      return;
    }
    const blob = new Blob([csv], { type: 'text/csv' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = filename;
    document.body.appendChild(a);
    a.click();
    a.remove();
    state.lastExport = Date.now();
    setTimeout(() => URL.revokeObjectURL(a.href), 1000);
  }

  /* ---------- status panel ---------- */
  const SCD_TEXT = {
    ok: ['ok', 'Measuring'], warm: ['warn', 'Warming up (first value ~5 s)'], start: ['warn', 'Starting measurements'],
    stale: ['warn', 'No new value for 10 s'], none: ['bad', 'Not found · check wiring / power'],
  };
  const RTC_TEXT = {
    rx8130: ['ok', 'RX8130 · keeps time'], board: ['warn', 'Board clock · resets when unplugged'], none: ['bad', 'No clock'],
  };
  const AUDIO_TEXT = {
    listening: ['ok', 'Listening'], recording: ['ok', '● Recording to SD'],
    off: ['off', 'Off · open SOUND on the TFT'], fault: ['bad', 'Fault · reopen SOUND or reset'],
  };

  // Tiles are built once; renderStatus() only updates text and level.
  const TILES = [['soil', 'Soil probe'], ['scd', 'CO₂ sensor (SCD40)'], ['mics', 'Microphones'],
    ['sd', 'SD card'], ['rtc', 'Clock'], ['link', 'Bluetooth']];
  const tileEls = {};
  for (const [id, title] of TILES) {
    const el = document.createElement('div');
    el.className = 'tile';
    el.dataset.tile = id;
    el.dataset.level = 'off';
    el.innerHTML = '<span class="light"></span><div><b></b><small>—</small></div>';
    el.querySelector('b').textContent = title;
    document.getElementById('health').appendChild(el);
    tileEls[id] = { el, title: el.querySelector('b'), text: el.querySelector('small') };
  }
  const bars = document.createElement('span');
  bars.className = 'bars';
  bars.innerHTML = '<i style="height:4px"></i><i style="height:7px"></i><i style="height:10px"></i><i style="height:12px"></i>';
  tileEls.link.title.appendChild(bars);
  statusPanelReady = true;

  function setTile(id, level, text) {
    tileEls[id].el.dataset.level = level;
    tileEls[id].text.textContent = text;
  }

  function resetSessionStats() {
    Object.assign(state, { sessionReadings: 0, expected: 0, received: 0, lastSample: null, lastUp: null, events: [] });
  }

  function addEvent(text, level) {
    state.events.unshift({ time: Date.now(), text, level });
    state.events.length = Math.min(state.events.length, 5);
  }

  // Counts gaps in the board's sample numbers and spots board restarts.
  function trackSample(s) {
    state.sessionReadings++;
    const restarted = state.lastSample !== null &&
      (s.sample <= state.lastSample || (Number.isFinite(s.up) && Number.isFinite(state.lastUp) && s.up < state.lastUp));
    if (restarted) {
      if (state.mode === 'live') addEvent('Board restarted at ' + timeStr(Date.now()) + ' (power, reset or a crash).', 'bad');
      state.expected += 1;
    } else if (state.lastSample === null) {
      state.expected += 1;
    } else {
      state.expected += s.sample - state.lastSample;
    }
    state.received += 1;
    state.lastSample = s.sample;
    state.lastUp = Number.isFinite(s.up) ? s.up : null;
  }

  const duration = (sec) => {
    if (!Number.isFinite(sec) || sec < 0) return '—';
    if (sec < 60) return Math.floor(sec) + ' s';
    if (sec < 3600) return Math.floor(sec / 60) + ' min';
    return Math.floor(sec / 3600) + ' h ' + String(Math.floor((sec % 3600) / 60)).padStart(2, '0') + ' m';
  };

  function signal(rssi) {
    if (!Number.isFinite(rssi)) return null;
    if (rssi >= -60) return [4, 'Strong', 'ok'];
    if (rssi >= -70) return [3, 'Good', 'ok'];
    if (rssi >= -80) return [2, 'Fair', 'warn'];
    return [1, 'Weak · move closer', 'warn'];
  }

  function renderStatus() {
    const s = state.latest;
    const active = state.mode === 'live' || state.mode === 'demo';
    const fresh = !!s && active && Date.now() - s.time <= STALE_MS;
    const alerts = [];

    // Bluetooth link
    const sig = signal(state.rssi);
    bars.querySelectorAll('i').forEach((b, i) => b.classList.toggle('on', !!sig && i < sig[0]));
    if (state.mode === 'demo') setTile('link', 'warn', 'Demo data · not connected');
    else if (state.mode === 'live' && !fresh && s) setTile('link', 'warn', 'Connected · no new data');
    else if (state.mode === 'live') setTile('link', sig ? sig[2] : 'ok', sig ? state.rssi + ' dBm · ' + sig[1] : native ? 'Connected · measuring signal…' : 'Connected · signal n/a in browser');
    else if (state.mode === 'connecting') setTile('link', 'warn', ui.connection.textContent);
    else setTile('link', 'off', 'Not connected');
    if (state.mode === 'live' && sig && sig[0] <= 1) alerts.push(['warn', 'Weak Bluetooth signal (' + state.rssi + ' dBm). Move the phone closer to the board.']);

    if (!s) {
      for (const id of ['soil', 'scd', 'mics', 'sd', 'rtc']) setTile(id, 'off', '—');
    } else {
      const old = fresh ? '' : ' (last known)';
      // Soil probe
      if (!Number.isFinite(s.soil_pct)) setTile('soil', 'bad', 'No value');
      else if (s.soil_pct <= 0 || s.soil_pct >= 100) {
        setTile('soil', 'warn', 'At ' + (s.soil_pct <= 0 ? 'dry' : 'wet') + ' calibration limit · ADC ' + s.soil_raw + old);
        if (fresh) alerts.push(['warn', 'Soil reading is pinned at ' + s.soil_pct + ' %. Check the probe or recalibrate dry/wet.']);
      } else setTile('soil', fresh ? 'ok' : 'warn', 'Reading · ADC ' + s.soil_raw + old);

      // SCD40: from the board's own state, or guessed from NA values on older firmware
      const scd = s.scd ? SCD_TEXT[s.scd] : Number.isFinite(s.co2_ppm) ? ['ok', 'Measuring'] : ['bad', 'No data'];
      setTile('scd', fresh ? scd[0] : 'warn', scd[1] + old);
      if (fresh && scd[0] === 'bad') alerts.push(['bad', 'CO₂ / temperature / humidity sensor not found. Check its 4 wires.']);
      if (fresh && s.scd === 'stale') alerts.push(['warn', 'CO₂ sensor stopped sending values. The board is retrying.']);

      // Microphones
      const au = AUDIO_TEXT[s.audio] || AUDIO_TEXT.off;
      setTile('mics', au[0], au[1] + old);
      if (fresh && s.audio === 'fault') alerts.push(['bad', 'Microphone capture fault. Reopen SOUND on the TFT or reset the board.']);

      // SD card
      if (s.sd === undefined) setTile('sd', 'off', 'Unknown · update the board sketch');
      else if (s.sd === 'off') {
        setTile('sd', 'bad', 'Not logging · check the card' + old);
        if (fresh) alerts.push(['bad', 'SD card is not logging. Reseat the card / boards and reset.']);
      } else if (s.sd === 'wait') setTile('sd', 'warn', 'Logging starts after 60 s warm-up' + old);
      else setTile('sd', 'ok', 'Logging to ' + s.sd + old);

      // Clock
      if (s.rtc === undefined) setTile('rtc', 'off', 'Unknown · update the board sketch');
      else setTile('rtc', RTC_TEXT[s.rtc][0], RTC_TEXT[s.rtc][1] + old);

      // No new data: nothing should look healthy, so green turns amber.
      if (!fresh) {
        for (const id of ['soil', 'scd', 'mics', 'sd', 'rtc']) {
          if (tileEls[id].el.dataset.level === 'ok') tileEls[id].el.dataset.level = 'warn';
        }
      }
    }

    // Numbers
    document.getElementById('statConnected').textContent = state.connectedSince && active ? duration((Date.now() - state.connectedSince) / 1000) : '—';
    document.getElementById('statReadings').textContent = String(state.sessionReadings);
    const pct = state.expected ? Math.round((100 * state.received) / state.expected) : null;
    document.getElementById('statReceived').textContent = pct === null ? '—' : pct + ' %';
    if (pct !== null && pct < 90 && state.expected >= 20) alerts.push(['warn', 'Only ' + pct + ' % of readings arrived. The link is dropping data.']);
    const up = s && Number.isFinite(s.up) ? s.up + (fresh ? (Date.now() - s.time) / 1000 : 0) : null;
    document.getElementById('statUptime').textContent = up === null ? '—' : duration(up);

    const levels = TILES.map(([id]) => tileEls[id].el.dataset.level);
    const bad = levels.filter((l) => l === 'bad').length, warn = levels.filter((l) => l === 'warn').length;
    document.getElementById('statusSummary').textContent = !s && !active ? 'Waiting for the board'
      : bad ? bad + (bad > 1 ? ' problems' : ' problem') + (warn ? ' · ' + warn + ' warning' + (warn > 1 ? 's' : '') : '')
      : warn ? warn + ' warning' + (warn > 1 ? 's' : '') : 'All systems normal';

    // Alerts: current problems first, then recent events
    const list = document.getElementById('alerts');
    list.textContent = '';
    const items = alerts.concat(state.events.map((e) => [e.level, e.text]));
    if (!items.length && fresh && !bad && !warn) items.push(['ok', 'All systems normal.']);
    if (state.lastExport) items.push(['info', 'Last export ' + timeStr(state.lastExport) + '.']);
    for (const [level, text] of items) {
      const li = document.createElement('li');
      li.className = level;
      li.textContent = text;
      list.appendChild(li);
    }

  }

  /* ---------- condition badges (same thresholds as the TFT) ---------- */
  function badge(key, level, text) {
    const el = document.querySelector('[data-badge="' + key + '"]');
    if (!el) return;
    el.hidden = !text;
    el.dataset.level = level || '';
    el.textContent = text || '';
  }

  // Soil trend: least-squares slope over the last 60 min, in % per hour.
  // Needs 15 min of data because one ADC step is ~0.6 %.
  function soilTrend() {
    const since = Date.now() - 3600 * 1000;
    const pts = state.history.filter((p) => p.time >= since && Number.isFinite(p.soil_pct));
    if (pts.length < 20) return null;
    const span = (pts[pts.length - 1].time - pts[0].time) / 3600000;
    if (span < 0.25) return { waiting: Math.ceil(15 - span * 60) };
    const t0 = pts[0].time;
    let sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (const p of pts) { const x = (p.time - t0) / 3600000; sx += x; sy += p.soil_pct; sxx += x * x; sxy += x * p.soil_pct; }
    const n = pts.length, den = n * sxx - sx * sx;
    if (den <= 0) return null;
    return { slope: (n * sxy - sx * sy) / den, minutes: Math.round(span * 60) };
  }

  function renderBadges() {
    const s = state.latest;
    if (!s) { for (const k of ['soil_pct', 'temp_C', 'rh_pct', 'co2_ppm']) badge(k); return; }
    const t = s.temp_C, h = s.rh_pct, c = s.co2_ppm;
    if (!Number.isFinite(t)) badge('temp_C');
    else if (t < 18) badge('temp_C', 'warn', 'Cold');
    else if (t > 28) badge('temp_C', 'bad', 'Hot');
    else badge('temp_C', 'ok', 'Comfortable');
    if (!Number.isFinite(h)) badge('rh_pct');
    else if (h < 30) badge('rh_pct', 'warn', 'Dry air');
    else if (h > 65) badge('rh_pct', 'warn', 'Humid');
    else badge('rh_pct', 'ok', 'Comfortable');
    if (!Number.isFinite(c)) badge('co2_ppm');
    else if (c < 800) badge('co2_ppm', 'ok', 'Good');
    else if (c < 1200) badge('co2_ppm', 'warn', 'Fair · ventilate soon');
    else if (c < 2000) badge('co2_ppm', 'bad', 'Poor · ventilate');
    else badge('co2_ppm', 'bad', 'Bad · ventilate now');
    const tr = soilTrend();
    if (!tr) badge('soil_pct', '', 'Trend after ~15 min');
    else if (tr.waiting) badge('soil_pct', '', 'Trend in ~' + tr.waiting + ' min');
    else if (tr.slope <= -5) badge('soil_pct', 'bad', 'Drying fast · ' + tr.slope.toFixed(1) + ' %/h');
    else if (tr.slope <= -1) badge('soil_pct', 'warn', 'Drying · ' + tr.slope.toFixed(1) + ' %/h');
    else if (tr.slope >= 1) badge('soil_pct', 'ok', 'Getting wetter · +' + tr.slope.toFixed(1) + ' %/h');
    else badge('soil_pct', 'ok', 'Stable · last ' + tr.minutes + ' min');
  }

  /* ---------- rendering ---------- */
  function drawLine(svg, key, w, h, pad, points) {
    svg.textContent = '';
    const vals = points.map((p) => p[key]).filter((v) => Number.isFinite(v));
    if (vals.length < 2) return null;
    let min = Math.min(...vals), max = Math.max(...vals);
    if (max - min < 1e-6) { min -= 1; max += 1; }
    const t0 = points[0].time, t1 = points[points.length - 1].time || t0 + 1;
    const x = (t) => pad + ((t - t0) / Math.max(1, t1 - t0)) * (w - 2 * pad);
    const y = (v) => h - pad - ((v - min) / (max - min)) * (h - 2 * pad);
    let d = '', pen = false;
    for (const p of points) {
      const v = p[key];
      if (!Number.isFinite(v)) { pen = false; continue; } // NA leaves a gap
      d += (pen ? 'L' : 'M') + x(p.time).toFixed(1) + ' ' + y(v).toFixed(1);
      pen = true;
    }
    svg.appendChild(svgEl('path', { d, fill: 'none', stroke: 'currentColor', 'stroke-width': 2, 'stroke-linejoin': 'round', 'stroke-linecap': 'round' }));
    return { min: Math.min(...vals), max: Math.max(...vals), x, y };
  }

  function renderChart() {
    const key = state.selected, meta = META[key];
    const card = document.querySelector('.card[data-key="' + key + '"]');
    ui.chart.style.color = card ? getComputedStyle(card).getPropertyValue('--accent') : '#d1ec9b';
    ui.chartTitle.textContent = meta.title;
    const since = Date.now() - Number(ui.range.value) * 1000;
    const points = state.history.filter((p) => p.time >= since);
    const res = drawLine(ui.chart, key, 640, 230, 18, points);
    ui.emptyChart.hidden = !!res;
    if (res) {
      ui.minimum.textContent = 'MIN ' + res.min.toFixed(meta.digits) + ' ' + meta.unit;
      ui.maximum.textContent = 'MAX ' + res.max.toFixed(meta.digits) + ' ' + meta.unit;
      ui.chart.appendChild(svgEl('text', { x: 18, y: 14, fill: '#a4b4a6', 'font-size': 11 })).textContent = timeStr(points[0].time);
      ui.chart.appendChild(svgEl('text', { x: 622, y: 14, fill: '#a4b4a6', 'font-size': 11, 'text-anchor': 'end' })).textContent = timeStr(points[points.length - 1].time);
    } else {
      ui.minimum.textContent = 'MIN —';
      ui.maximum.textContent = 'MAX —';
    }
  }

  function render() {
    const s = state.latest;
    for (const key in META) {
      $(key).textContent = s ? fmt(s[key], META[key].digits) : '—';
      const spark = document.querySelector('svg[data-spark="' + key + '"]');
      drawLine(spark, key, 260, 50, 4, state.history.slice(-60));
    }
    ui.soilMeta.textContent = s
      ? 'Estimated voltage ' + fmt(s.soil_V, 2) + ' V · ADC ' + fmt(s.soil_raw, 0)
      : 'Estimated voltage — · ADC —';

    const audio = s ? s.audio : 'off';
    ui.audioState.textContent = { off: 'Off', listening: 'Listening', recording: '● Recording', fault: 'Fault' }[audio] || 'Off';
    ui.micHint.textContent = audio === 'fault' ? 'The board reported a microphone fault. Check the TFT / Serial monitor.'
      : audio === 'off' ? 'Open SOUND on the TFT to start listening.' : 'Live levels from the four microphones.';
    MICS.forEach((key, i) => {
      const v = s ? s[key] : null;
      const pct = Number.isFinite(v) ? Math.max(0, Math.min(100, ((v + 90) / 90) * 100)) : 0; // -90..0 dBFS
      meterEls[i].fill.style.height = pct + '%';
      meterEls[i].value.textContent = fmt(v, 1) + ' dBFS';
    });
    renderBadges();
    renderChart();
    updateFreshness();
    renderStatus();
  }

  function updateFreshness() {
    ui.clock.textContent = new Date().toLocaleString([], { weekday: 'short', hour: '2-digit', minute: '2-digit', second: '2-digit' });
    if (state.mode !== 'live' && state.mode !== 'demo') {
      if (state.latest) ui.lastUpdate.textContent = 'Last reading ' + timeStr(state.latest.time) + ' (not live).';
      return;
    }
    if (!state.latest) { ui.lastUpdate.textContent = 'Waiting for the first full snapshot…'; return; }
    const age = Date.now() - state.latest.time;
    const sec = Math.round(age / 1000);
    ui.lastUpdate.textContent = 'Reading #' + state.latest.sample + ' · ' + (sec <= 1 ? 'just now' : sec + ' s ago');
    if (state.mode === 'live') {
      if (age > STALE_MS) setStatus('Connected · no new data (stale)', 'stale');
      else setStatus('Live', 'live');
    }
  }

  /* ---------- wiring ---------- */
  document.querySelectorAll('.card').forEach((card) => {
    card.addEventListener('click', () => {
      document.querySelectorAll('.card').forEach((c) => c.classList.toggle('selected', c === card));
      state.selected = card.dataset.key;
      renderChart();
    });
  });
  ui.range.addEventListener('change', renderChart);
  ui.connect.addEventListener('click', connect);
  ui.disconnect.addEventListener('click', disconnect);
  ui.demoBtn.addEventListener('click', startDemo);
  ui.exportBtn.addEventListener('click', exportCsv);
  window.addEventListener('beforeunload', (e) => {
    if (state.history.length && state.mode === 'live') { e.preventDefault(); e.returnValue = ''; }
  });
  setInterval(() => { updateFreshness(); renderStatus(); }, 1000);

  const problem = bluetoothProblem();
  if (problem) setNotice(problem + ' You can still try “Preview with demo data”.');
  if (native) {
    const help = document.getElementById('helpText');
    if (help) help.textContent = 'Turn on Bluetooth, tap Connect device and allow “Nearby devices” (Android 12+) or Location (Android 11 and older). The app finds SPR-PERIPHERAL by itself. Close nRF Connect first: the board accepts only one connection. Works fully offline. Exported CSV files go to Downloads/PlantMonitor.';
  }
  render();

  // exposed for testing only
  window.__plantDashboard = { state, decoder, renderStatus, soilTrend };
})();
