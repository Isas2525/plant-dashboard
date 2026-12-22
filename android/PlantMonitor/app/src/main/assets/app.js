/* Plant Observatory — dashboard for the two-board Spresense plant monitor (BluetoothMonitor.h)
 * Sensor board : PLANT-SENSOR (soil, temperature, humidity, CO2)
 * Sound board  : PLANT-SOUND  (4 microphones, insect classifier)
 * Both         : service 0x3802, notify characteristic 0x4A02, one "key=value\n" line per notification.
 * Each board has its own link and its own decoder, so lines from the two boards never mix.
 * The older one-board firmware (SPR-PERIPHERAL, no role= line) still works on the sound link.
 */
(function () {
  'use strict';

  const BOARDS = {
    sensor: { name: 'PLANT-SENSOR', label: 'Sensor board', short: 'Sensor' },
    sound: { name: 'PLANT-SOUND', label: 'Sound board', short: 'Sound' },
  };
  const BOARD_IDS = ['sensor', 'sound'];
  const LEGACY_NAME = 'SPR-PERIPHERAL';
  const SERVICE_UUID = 0x3802;
  const CHAR_UUID = 0x4a02;
  const STALE_MS = 6000;          // a full snapshot normally arrives every ~1.4 s
  const MAX_HISTORY = 4000;       // ~1 h at 1 snapshot/s, more than the largest range
  const MAX_RECONNECTS = 3;

  const META = {
    soil_pct: { title: 'Soil moisture', unit: '%', digits: 1 },
    temp_C: { title: 'Temperature', unit: '°C', digits: 1 },
    rh_pct: { title: 'Humidity', unit: '%', digits: 1 },
    co2_ppm: { title: 'Carbon dioxide', unit: 'ppm', digits: 0 },
  };
  const MICS = ['micA_dBFS', 'micB_dBFS', 'micC_dBFS', 'micD_dBFS'];
  const SENSOR_KEYS = ['soil_pct', 'soil_V', 'soil_raw', 'temp_C', 'rh_pct', 'co2_ppm'];
  const EXPORT_FIELDS = ['sample', ...SENSOR_KEYS, ...MICS, 'audio', 'insect', 'insect_pct'];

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
    latest: null,          // both boards merged (what the cards and meters show)
    selected: 'soil_pct',
    userDisconnect: false,
    demo: false,
    demoTimer: null,
    demoSample: 0,
    connectedSince: null,
    events: [],            // {time, text, level}
    lastExport: null,
  };

  // One link per board.
  const links = {};
  for (const id of BOARD_IDS) {
    links[id] = {
      id, mode: 'idle',    // idle | connecting | live
      reconnects: 0, rssi: null, name: null, message: '',
      device: null, characteristic: null,
      latest: null, readings: 0, expected: 0, received: 0, lastSample: null, lastUp: null,
      decoder: null,
    };
    links[id].decoder = new SnapshotDecoder((s) => onSample(id, s));
  }
  const textDecoder = new TextDecoder('utf-8');

  /* ---------- helpers ---------- */
  const fmt = (v, d) => (v === null || v === undefined || !Number.isFinite(v) ? '—' : v.toFixed(d));
  const timeStr = (t) => new Date(t).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit', second: '2-digit' });
  function setNotice(text, demo = false) {
    ui.notice.textContent = text;
    ui.notice.classList.toggle('demo-notice', demo);
  }
  function svgEl(name, attrs) {
    const el = document.createElementNS('http://www.w3.org/2000/svg', name);
    for (const k in attrs) el.setAttribute(k, attrs[k]);
    return el;
  }
  // Overall mode: demo, live (any board live), connecting, idle.
  function mode() {
    if (state.demo) return 'demo';
    if (BOARD_IDS.some((b) => links[b].mode === 'live')) return 'live';
    if (BOARD_IDS.some((b) => links[b].mode === 'connecting')) return 'connecting';
    return 'idle';
  }
  // The newest reading with soil/air values, and the newest with sound values.
  // A one-board (legacy) snapshot has both.
  function sensorSample() {
    const a = links.sensor.latest, b = links.sound.latest;
    const legacy = b && b.role === 'legacy' ? b : null;
    if (a && legacy) return legacy.time > a.time ? legacy : a;   // whichever is newer
    return a || legacy;
  }
  function soundSample() {
    const a = links.sound.latest, b = links.sensor.latest;
    const legacy = b && b.role === 'legacy' ? b : null;
    if (a && legacy) return legacy.time > a.time ? legacy : a;
    return a || legacy;
  }
  const isFresh = (s) => !!s && (mode() === 'live' || mode() === 'demo') && Date.now() - s.time <= STALE_MS;

  /* ---------- meters (built once) ---------- */
  const meterEls = MICS.map((key, i) => {
    const wrap = document.createElement('div');
    wrap.className = 'meter';
    wrap.innerHTML = '<div class="track"><div class="fill"></div></div><b>MIC ' + 'ABCD'[i] + '</b><span>— dBFS</span>';
    ui.meters.appendChild(wrap);
    return { fill: wrap.querySelector('.fill'), value: wrap.querySelector('span') };
  });

  /* ---------- per-board connection rows (built once, under the main status) ---------- */
  const linkRows = {};
  {
    const box = document.createElement('div');
    box.className = 'link-rows';
    for (const id of BOARD_IDS) {
      const row = document.createElement('p');
      row.className = 'link-row';
      row.innerHTML = '<span class="dot"></span><b></b> <span class="link-text">Not connected</span>';
      row.querySelector('b').textContent = BOARDS[id].label + ' · ' + BOARDS[id].name + ':';
      box.appendChild(row);
      linkRows[id] = { dot: row.querySelector('.dot'), text: row.querySelector('.link-text') };
    }
    ui.lastUpdate.after(box);
  }

  /* ---------- incoming data ---------- */
  function mergeLatest() {
    const a = sensorSample(), b = soundSample();
    if (!a && !b) return null;
    const m = {};
    if (b) { for (const k of MICS) m[k] = b[k]; Object.assign(m, { audio: b.audio, insect: b.insect, insect_pct: b.insect_pct, maybe: b.maybe, buzz: b.buzz }); }
    if (a) { for (const k of SENSOR_KEYS) m[k] = a[k]; m.scd = a.scd; m.sample = a.sample; }
    m.time = Math.max(a ? a.time : 0, b ? b.time : 0);
    return m;
  }

  function onSample(board, sample) {
    const link = links[board];
    trackSample(link, sample);
    link.latest = sample;
    state.latest = mergeLatest();
    // The history (graphs, export) follows the soil/air readings.
    if (sample.role === 'sensor' || sample.role === 'legacy') {
      const snd = soundSample();
      const point = { time: sample.time, sample: sample.sample };
      for (const k of SENSOR_KEYS) point[k] = sample[k];
      for (const k of MICS) point[k] = snd ? snd[k] : null;
      point.audio = snd ? snd.audio : null;
      point.insect = snd ? snd.insect : null;
      point.insect_pct = snd ? snd.insect_pct : null;
      state.history.push(point);
      if (state.history.length > MAX_HISTORY) state.history.splice(0, state.history.length - MAX_HISTORY);
    }
    render();
  }

  /* ---------- Android app bridge ----------
   * Inside the Android app, MainActivity injects window.AndroidBle
   * (connect / reconnectBoard / disconnect / saveCsv) and reports back by calling
   * window.__nativeBle({type, board, ...}) with board "sensor", "sound" or "all".
   * In a normal browser AndroidBle does not exist and Web Bluetooth is used instead. */
  const native = typeof window.AndroidBle === 'object' && window.AndroidBle ? window.AndroidBle : null;

  function onNativeEvent(ev) {
    if (!ev) return;
    const link = links[ev.board];
    if (ev.type === 'rssi') {
      if (link) link.rssi = Number.isFinite(ev.value) ? ev.value : null;
      renderStatus();
      return;
    }
    if (ev.type === 'data') {
      if (link && link.mode === 'live' && typeof ev.text === 'string') link.decoder.feed(ev.text);
      return;
    }
    if (!link) {   // permission / Bluetooth-off messages are for both boards
      if (ev.state === 'permission') {
        renderLinks('Waiting for Bluetooth permission…');
        setNotice('Allow “Nearby devices” (or Location on older Android) so the app can find the boards.');
      } else if (ev.state === 'error') {
        for (const b of BOARD_IDS) { links[b].mode = 'idle'; links[b].rssi = null; }
        resetButtons();
        setNotice(ev.message || 'Bluetooth error. Try again.');
        renderLinks();
      }
      return;
    }
    switch (ev.state) {
      case 'scanning':
        link.mode = 'connecting'; link.message = 'Searching…';
        setNotice('Searching for both boards… keep the phone near them and close nRF Connect.');
        break;
      case 'connecting':
        link.mode = 'connecting'; link.message = 'Connecting…';
        break;
      case 'connected':
        onConnected(link, ev.name || BOARDS[link.id].name);
        break;
      case 'disconnected':
        onLinkLost(link);
        break;
      case 'error':
        link.mode = 'idle'; link.rssi = null;
        link.message = 'Not found';
        addEvent(ev.message || BOARDS[link.id].label + ': Bluetooth error.', 'warn');
        if (mode() === 'idle') resetButtons();
        break;
    }
    renderLinks();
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

  // Which board a Web Bluetooth device is, from its name.
  function boardOfName(name) {
    if (name === BOARDS.sensor.name) return 'sensor';
    if (name === BOARDS.sound.name || name === LEGACY_NAME) return 'sound';
    return null;
  }

  async function connect() {
    const problem = bluetoothProblem();
    if (problem) { setNotice(problem); return; }
    stopDemo();
    state.userDisconnect = false;
    if (native) {
      ui.connect.disabled = true;
      for (const b of BOARD_IDS) { links[b].reconnects = 0; links[b].mode = 'connecting'; links[b].message = 'Starting Bluetooth…'; }
      renderLinks();
      native.connect();
      return;
    }
    // Browser: the chooser opens once per tap, so each tap adds one board.
    try {
      const missing = BOARD_IDS.filter((b) => links[b].mode === 'idle');
      const names = (missing.length ? missing : BOARD_IDS).map((b) => BOARDS[b].name);
      if (missing.includes('sound')) names.push(LEGACY_NAME);
      ui.connect.disabled = true;
      const device = await navigator.bluetooth.requestDevice({
        filters: names.map((name) => ({ name })),
        optionalServices: [SERVICE_UUID],
      });
      const board = boardOfName(device.name);
      if (!board) { ui.connect.disabled = false; setNotice('That device is not one of the plant boards.'); return; }
      const link = links[board];
      link.device = device;
      device.addEventListener('gattserverdisconnected', () => onGattDisconnected(link));
      link.reconnects = 0;
      await openGatt(link);
    } catch (err) {
      ui.connect.disabled = false;
      if (err && err.name === 'NotFoundError') {
        setNotice('No device chosen. If a board was not listed, close nRF Connect, reset the board and try again.');
      } else {
        setNotice('Could not connect: ' + (err && err.message ? err.message : err));
      }
      renderLinks();
    }
  }

  async function openGatt(link) {
    link.mode = 'connecting'; link.message = 'Connecting…';
    renderLinks();
    const server = await link.device.gatt.connect();
    const service = await server.getPrimaryService(SERVICE_UUID);
    const ch = await service.getCharacteristic(CHAR_UUID);
    ch.addEventListener('characteristicvaluechanged', (event) => {
      const dv = event.target.value;
      link.decoder.feed(textDecoder.decode(new Uint8Array(dv.buffer, dv.byteOffset, dv.byteLength)));
    });
    link.decoder.reset();
    await ch.startNotifications();
    link.characteristic = ch;
    onConnected(link, link.device.name || BOARDS[link.id].name);
  }

  function onConnected(link, name) {
    if (!state.connectedSince) state.connectedSince = Date.now();
    link.decoder.reset();
    link.mode = 'live';
    link.name = name;
    link.reconnects = 0;
    link.message = 'Connected · waiting for first reading';
    ui.disconnect.hidden = false;
    ui.connect.disabled = false;
    const other = links[link.id === 'sensor' ? 'sound' : 'sensor'];
    // Browser: keep the button so the second board can be added.
    ui.connect.hidden = native ? true : other.mode !== 'idle';
    if (!native && other.mode === 'idle') ui.connect.textContent = 'Connect ' + BOARDS[other.id].label.toLowerCase() + ' ↗';
    setNotice('Connected to ' + name + (name === LEGACY_NAME ? ' (one-board firmware)' : '') + '. A full reading takes about 1–2 seconds.');
    renderLinks();
  }

  function onGattDisconnected(link) {
    link.characteristic = null;
    onLinkLost(link);
  }

  function retryLink(link) {
    if (state.userDisconnect || state.demo) return;
    if (native) native.reconnectBoard(link.id);
    else openGatt(link).catch(() => onGattDisconnected(link));
  }

  function onLinkLost(link) {
    link.decoder.reset(); // drop any half-received snapshot
    link.rssi = null;
    if (state.userDisconnect || state.demo) { link.mode = 'idle'; return resetButtons(); }
    if (link.mode === 'idle') return; // already gave up or never connected
    if (link.reconnects < MAX_RECONNECTS) {
      link.reconnects++;
      link.mode = 'connecting';
      link.message = 'Connection lost · reconnecting (' + link.reconnects + '/' + MAX_RECONNECTS + ')';
      setTimeout(() => retryLink(link), 1500 * link.reconnects);
    } else {
      link.mode = 'idle';
      link.message = 'Lost · move closer, then tap Connect';
      addEvent(BOARDS[link.id].label + ' link lost at ' + timeStr(Date.now()) + '.', 'bad');
      if (mode() === 'idle') {
        if (native) native.disconnect(); // stop retrying and let the screen sleep again
        resetButtons();
        setNotice('Lost the boards. Move the phone closer, then tap Connect devices.');
      } else if (!native) {
        ui.connect.hidden = false;
        ui.connect.textContent = 'Connect ' + BOARDS[link.id].label.toLowerCase() + ' ↗';
      }
    }
    renderLinks();
  }

  function disconnect() {
    state.userDisconnect = true;
    state.connectedSince = null;
    if (native) native.disconnect();
    for (const b of BOARD_IDS) {
      const link = links[b];
      if (!native && link.device && link.device.gatt.connected) link.device.gatt.disconnect();
      link.mode = 'idle'; link.rssi = null; link.message = '';
    }
    resetButtons();
    setNotice('Disconnected. Your readings stay on this page until you close it.');
    renderLinks();
  }

  function resetButtons() {
    ui.connect.hidden = false;
    ui.connect.disabled = false;
    ui.connect.textContent = native ? 'Connect devices ↗' : 'Connect a board ↗';
    ui.disconnect.hidden = mode() !== 'live' && mode() !== 'connecting';
  }

  /* ---------- demo ---------- */
  function startDemo() {
    if (state.demo) return stopDemo(true);
    if (mode() === 'live' || mode() === 'connecting') disconnect();
    state.demo = true;
    state.connectedSince = Date.now();
    ui.demoBtn.textContent = 'Stop demo';
    setNotice('DEMO — these numbers are made up, not from your boards.', true);
    const tick = () => {
      const t = Date.now() / 1000;
      const listening = Math.floor(t / 20) % 2 === 0;
      const n = ++state.demoSample;
      links.sensor.decoder.feed([
        'sample=' + n, 'role=sensor',
        'soil_pct=' + (55 + 8 * Math.sin(t / 40)).toFixed(1),
        'soil_V=' + (2.1 + 0.2 * Math.sin(t / 40)).toFixed(3),
        'soil_raw=' + Math.round(400 + 20 * Math.sin(t / 40)),
        'temp_C=' + (24 + 1.5 * Math.sin(t / 60)).toFixed(1),
        'rh_pct=' + (60 + 5 * Math.cos(t / 50)).toFixed(1),
        'co2_ppm=' + Math.round(650 + 80 * Math.sin(t / 30)),
        'scd=ok', 'sd=log.csv', 'rtc=rx8130', 'up=' + Math.floor(performance.now() / 1000 + 5400), 'audio=none',
      ].join('\n') + '\n');
      links.sound.decoder.feed([
        'sample=' + n, 'role=sound',
        ...MICS.map((m, i) => m + '=' + (listening ? (-55 + 15 * Math.random() + i * 3).toFixed(1) : 'NA')),
        'sd=sounds5.csv', 'rtc=rx8130', 'up=' + Math.floor(performance.now() / 1000 + 5300),
        'insect=' + (listening ? 'KO' : 'off'), 'insect_pct=' + (listening ? 92 : 'NA'), 'maybe=-',
        'buzz=' + (listening ? 'none' : 'off'), 'audio=' + (listening ? 'listening' : 'off'),
      ].join('\n') + '\n');
    };
    tick();
    state.demoTimer = setInterval(tick, 1200);
    renderLinks();
  }

  function stopDemo(announce) {
    if (state.demoTimer) clearInterval(state.demoTimer);
    state.demoTimer = null;
    ui.demoBtn.textContent = 'Preview with demo data';
    if (state.demo) {
      state.demo = false;
      state.history = [];   // never mix demo numbers with real ones
      resetSessionStats();
      for (const b of BOARD_IDS) links[b].latest = null;
      state.latest = null;
      render();
      if (announce) setNotice('Demo stopped. Demo readings were cleared.');
      renderLinks();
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
    const filename = 'spresense_readings_' + new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-') + (state.demo ? '_DEMO' : '') + '.csv';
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
    off: ['off', 'Off · starting after Bluetooth'], fault: ['bad', 'Fault · open SOUND on the TFT or reset'],
  };

  // Tiles are built once; renderStatus() only updates text and level.
  const TILES = [['soil', 'Soil probe'], ['scd', 'CO₂ sensor (SCD40)'], ['mics', 'Microphones'],
    ['sd_sensor', 'SD card · sensor'], ['rtc_sensor', 'Clock · sensor'], ['link_sensor', 'Bluetooth · sensor'],
    ['sd_sound', 'SD card · sound'], ['rtc_sound', 'Clock · sound'], ['link_sound', 'Bluetooth · sound']];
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
  const bars = {};
  for (const b of BOARD_IDS) {
    const el = document.createElement('span');
    el.className = 'bars';
    el.innerHTML = '<i style="height:4px"></i><i style="height:7px"></i><i style="height:10px"></i><i style="height:12px"></i>';
    tileEls['link_' + b].title.appendChild(el);
    bars[b] = el;
  }

  function setTile(id, level, text) {
    tileEls[id].el.dataset.level = level;
    tileEls[id].text.textContent = text;
  }

  function resetSessionStats() {
    for (const b of BOARD_IDS) Object.assign(links[b], { readings: 0, expected: 0, received: 0, lastSample: null, lastUp: null });
    state.events = [];
  }

  function addEvent(text, level) {
    state.events.unshift({ time: Date.now(), text, level });
    state.events.length = Math.min(state.events.length, 5);
  }

  // Counts gaps in a board's sample numbers and spots board restarts.
  function trackSample(link, s) {
    link.readings++;
    const restarted = link.lastSample !== null &&
      (s.sample <= link.lastSample || (Number.isFinite(s.up) && Number.isFinite(link.lastUp) && s.up < link.lastUp));
    if (restarted) {
      if (mode() === 'live') addEvent(BOARDS[link.id].label + ' restarted at ' + timeStr(Date.now()) + ' (power, reset or a crash).', 'bad');
      link.expected += 1;
    } else if (link.lastSample === null) {
      link.expected += 1;
    } else {
      link.expected += s.sample - link.lastSample;
    }
    link.received += 1;
    link.lastSample = s.sample;
    link.lastUp = Number.isFinite(s.up) ? s.up : null;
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

  // One board's connection, as [level, text] for its tile and its row.
  function linkStatus(link) {
    const s = link.latest;
    const fresh = isFresh(s);
    const sig = signal(link.rssi);
    if (state.demo) return ['warn', 'Demo data · not connected', null];
    if (link.mode === 'live' && s && !fresh) return ['warn', 'Connected · no new data', sig];
    if (link.mode === 'live' && !s) return ['warn', 'Connected · waiting for first reading', sig];
    if (link.mode === 'live') return [sig ? sig[2] : 'ok', sig ? link.rssi + ' dBm · ' + sig[1] : native ? 'Live · measuring signal…' : 'Live · signal n/a in browser', sig];
    if (link.mode === 'connecting') return ['warn', link.message || 'Connecting…', null];
    // The other board is live but this one isn't: that's a problem, not just "off".
    if (BOARD_IDS.some((b) => links[b].mode === 'live')) return ['warn', link.message || 'Not connected', null];
    return ['off', link.message || 'Not connected', null];
  }

  function renderLinks(override) {
    const m = mode();
    const up = BOARD_IDS.filter((b) => links[b].mode === 'live');
    let label, dot;
    if (override) { label = override; dot = 'stale'; }
    else if (m === 'demo') { label = 'Demo data'; dot = 'live'; }
    else if (m === 'live') {
      const fresh = up.filter((b) => isFresh(links[b].latest));
      label = fresh.length === 2 ? 'Live · both boards' : fresh.length === 1 ? 'Live · ' + BOARDS[fresh[0]].short.toLowerCase() + ' board only' : 'Connected · no new data (stale)';
      dot = fresh.length === 2 ? 'live' : 'stale';
    } else if (m === 'connecting') { label = 'Connecting…'; dot = 'stale'; }
    else { label = 'Not connected'; dot = ''; }
    ui.connection.textContent = label;
    ui.dot.className = 'dot' + (dot ? ' ' + dot : '');
    for (const b of BOARD_IDS) {
      const [level, text] = linkStatus(links[b]);
      linkRows[b].text.textContent = text;
      linkRows[b].dot.className = 'dot' + (level === 'ok' ? ' live' : level === 'warn' || level === 'bad' ? ' stale' : '');
    }
    if (statusPanelReady) renderStatus();
  }
  let statusPanelReady = false;

  function renderStatus() {
    const a = sensorSample(), b = soundSample();
    const freshA = isFresh(a), freshB = isFresh(b);
    const alerts = [];

    // Bluetooth links
    for (const id of BOARD_IDS) {
      const [level, text, sig] = linkStatus(links[id]);
      bars[id].querySelectorAll('i').forEach((el, i) => el.classList.toggle('on', !!sig && i < sig[0]));
      setTile('link_' + id, level, text);
      if (links[id].mode === 'live' && sig && sig[0] <= 1) alerts.push(['warn', 'Weak Bluetooth signal from the ' + BOARDS[id].label.toLowerCase() + ' (' + links[id].rssi + ' dBm). Move the phone closer.']);
    }
    if (mode() === 'live') {
      for (const id of BOARD_IDS) if (links[id].mode === 'idle') alerts.push(['warn', BOARDS[id].label + ' (' + BOARDS[id].name + ') is not connected. Check it is on, then tap Connect.']);
    }

    // Sensor board
    if (!a) {
      for (const id of ['soil', 'scd', 'sd_sensor', 'rtc_sensor']) setTile(id, 'off', '—');
    } else {
      const old = freshA ? '' : ' (last known)';
      if (!Number.isFinite(a.soil_pct)) setTile('soil', 'bad', 'No value');
      else if (a.soil_pct <= 0 || a.soil_pct >= 100) {
        setTile('soil', 'warn', 'At ' + (a.soil_pct <= 0 ? 'dry' : 'wet') + ' calibration limit · ADC ' + a.soil_raw + old);
        if (freshA) alerts.push(['warn', 'Soil reading is pinned at ' + a.soil_pct + ' %. Check the probe or recalibrate dry/wet.']);
      } else setTile('soil', freshA ? 'ok' : 'warn', 'Reading · ADC ' + a.soil_raw + old);
      const scd = a.scd ? SCD_TEXT[a.scd] : Number.isFinite(a.co2_ppm) ? ['ok', 'Measuring'] : ['bad', 'No data'];
      setTile('scd', freshA ? scd[0] : 'warn', scd[1] + old);
      if (freshA && scd[0] === 'bad') alerts.push(['bad', 'CO₂ / temperature / humidity sensor not found. Check its 4 wires on the sensor board.']);
      if (freshA && a.scd === 'stale') alerts.push(['warn', 'CO₂ sensor stopped sending values. The sensor board is retrying.']);
      sdTile('sd_sensor', a, freshA, alerts, 'sensor board');
      rtcTile('rtc_sensor', a, freshA);
      if (!freshA) dim(['soil', 'scd', 'sd_sensor', 'rtc_sensor']);
    }

    // Sound board
    if (!b) {
      for (const id of ['mics', 'sd_sound', 'rtc_sound']) setTile(id, 'off', '—');
    } else {
      const old = freshB ? '' : ' (last known)';
      const au = AUDIO_TEXT[b.audio] || AUDIO_TEXT.off;
      setTile('mics', au[0], au[1] + old);
      if (freshB && b.audio === 'fault') alerts.push(['bad', 'Microphone capture fault. Open SOUND on the sound board’s screen or reset it.']);
      sdTile('sd_sound', b, freshB, alerts, 'sound board');
      rtcTile('rtc_sound', b, freshB);
      if (!freshB) dim(['mics', 'sd_sound', 'rtc_sound']);
    }

    // Numbers
    const active = mode() === 'live' || mode() === 'demo';
    document.getElementById('statConnected').textContent = state.connectedSince && active ? duration((Date.now() - state.connectedSince) / 1000) : '—';
    document.getElementById('statReadings').textContent = String(links.sensor.readings + links.sound.readings);
    const exp = links.sensor.expected + links.sound.expected, rec = links.sensor.received + links.sound.received;
    const pct = exp ? Math.round((100 * rec) / exp) : null;
    document.getElementById('statReceived').textContent = pct === null ? '—' : pct + ' %';
    if (pct !== null && pct < 90 && exp >= 20) alerts.push(['warn', 'Only ' + pct + ' % of readings arrived. A link is dropping data.']);
    const upOf = (s) => (s && Number.isFinite(s.up) ? duration(s.up + (isFresh(s) ? (Date.now() - s.time) / 1000 : 0)) : '—');
    document.getElementById('statUptime').textContent = !a && !b ? '—' : upOf(a) + ' · ' + upOf(b);

    const levels = TILES.map(([id]) => tileEls[id].el.dataset.level);
    const bad = levels.filter((l) => l === 'bad').length, warn = levels.filter((l) => l === 'warn').length;
    document.getElementById('statusSummary').textContent = !a && !b && !active ? 'Waiting for the boards'
      : bad ? bad + (bad > 1 ? ' problems' : ' problem') + (warn ? ' · ' + warn + ' warning' + (warn > 1 ? 's' : '') : '')
      : warn ? warn + ' warning' + (warn > 1 ? 's' : '') : 'All systems normal';

    // Alerts: current problems first, then recent events
    const list = document.getElementById('alerts');
    list.textContent = '';
    const items = alerts.concat(state.events.map((e) => [e.level, e.text]));
    if (!items.length && freshA && freshB && !bad && !warn) items.push(['ok', 'All systems normal.']);
    if (state.lastExport) items.push(['info', 'Last export ' + timeStr(state.lastExport) + '.']);
    for (const [level, text] of items) {
      const li = document.createElement('li');
      li.className = level;
      li.textContent = text;
      list.appendChild(li);
    }
  }
  function dim(ids) {   // no new data: nothing should look healthy, so green turns amber
    for (const id of ids) if (tileEls[id].el.dataset.level === 'ok') tileEls[id].el.dataset.level = 'warn';
  }
  function sdTile(id, s, fresh, alerts, where) {
    const old = fresh ? '' : ' (last known)';
    if (s.sd === undefined) setTile(id, 'off', 'Unknown · update the board sketch');
    else if (s.sd === 'off') {
      setTile(id, 'bad', 'Not logging · check the card' + old);
      if (fresh) alerts.push(['bad', 'SD card on the ' + where + ' is not logging. Reseat the card and reset that board.']);
    } else if (s.sd === 'wait') setTile(id, 'warn', 'Logging starts after 60 s warm-up' + old);
    else setTile(id, 'ok', 'Logging to ' + s.sd + old);
  }
  function rtcTile(id, s, fresh) {
    const old = fresh ? '' : ' (last known)';
    if (s.rtc === undefined) setTile(id, 'off', 'Unknown · update the board sketch');
    else setTile(id, RTC_TEXT[s.rtc][0], RTC_TEXT[s.rtc][1] + old);
  }
  statusPanelReady = true;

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
    const s = sensorSample();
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
    const a = sensorSample(), b = soundSample();
    for (const key in META) {
      $(key).textContent = a ? fmt(a[key], META[key].digits) : '—';
      const spark = document.querySelector('svg[data-spark="' + key + '"]');
      drawLine(spark, key, 260, 50, 4, state.history.slice(-60));
    }
    ui.soilMeta.textContent = a
      ? 'Estimated voltage ' + fmt(a.soil_V, 2) + ' V · ADC ' + fmt(a.soil_raw, 0)
      : 'Estimated voltage — · ADC —';

    const audio = b ? b.audio : 'off';
    ui.audioState.textContent = { off: 'Off', listening: 'Listening', recording: '● Recording', fault: 'Fault' }[audio] || 'Off';
    ui.micHint.textContent = !b ? 'Connect the sound board (PLANT-SOUND) to see the microphones.'
      : audio === 'fault' ? 'The sound board reported a microphone fault. Check its screen / Serial monitor.'
      : audio === 'off' ? 'The microphones start a few seconds after the sound board’s Bluetooth.' : 'Live levels from the sound board’s four microphones.';
    MICS.forEach((key, i) => {
      const v = b ? b[key] : null;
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
    const a = sensorSample(), b = soundSample();
    const m = mode();
    if (m !== 'live' && m !== 'demo') {
      if (state.latest) ui.lastUpdate.textContent = 'Last reading ' + timeStr(state.latest.time) + ' (not live).';
      else ui.lastUpdate.textContent = 'Connect both Spresense boards to see live readings.';
      renderLinks();
      return;
    }
    const age = (s) => { if (!s) return '—'; const sec = Math.round((Date.now() - s.time) / 1000); return sec <= 1 ? 'just now' : sec + ' s ago'; };
    ui.lastUpdate.textContent = 'Sensor reading ' + (a ? '#' + a.sample + ' · ' + age(a) : '—') + ' · Sound ' + (b ? age(b) : '—');
    renderLinks();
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
    if (state.history.length && mode() === 'live') { e.preventDefault(); e.returnValue = ''; }
  });
  setInterval(() => { updateFreshness(); renderStatus(); }, 1000);

  resetButtons();
  const problem = bluetoothProblem();
  if (problem) setNotice(problem + ' You can still try “Preview with demo data”.');
  if (native) {
    const help = document.getElementById('helpText');
    if (help) help.textContent = 'Turn on Bluetooth, tap Connect devices and allow “Nearby devices” (Android 12+) or Location (Android 11 and older). The app finds PLANT-SENSOR and PLANT-SOUND by itself and keeps a link to each; if one board is off, the other still shows. Close nRF Connect first: each board accepts only one connection. Works fully offline. Exported CSV files go to Downloads/PlantMonitor.';
  }
  render();

  // exposed for testing only
  window.__plantDashboard = { state, links, renderStatus, soilTrend, sensorSample, soundSample, mode };
})();
