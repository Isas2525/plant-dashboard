/* Plant Monitor 2.6 — dashboard for the two-board Spresense plant monitor (BluetoothMonitor.h)
 * Sensor board : PLANT-SENSOR (soil, temperature, humidity, CO2)
 * Sound board  : PLANT-SOUND  (4 microphones, insect classifier)
 * Both         : service 0x3802, notify characteristic 0x4A02, one "key=value\n" line per notification.
 * Each board has its own link and its own decoder, so lines from the two boards never mix.
 * The older one-board firmware (SPR-PERIPHERAL, no role= line) still works on the sound link.
 * Settings (language, theme, design) are kept in localStorage.
 */
(function () {
  'use strict';
  const t = (k, v) => I18N.t(k, v);

  const BOARDS = { sensor: { name: 'PLANT-SENSOR', key: 'sensorBoard' }, sound: { name: 'PLANT-SOUND', key: 'soundBoard' } };
  const BOARD_IDS = ['sensor', 'sound'];
  const LEGACY_NAME = 'SPR-PERIPHERAL';
  const SERVICE_UUID = 0x3802, CHAR_UUID = 0x4a02;
  const STALE_MS = 6000, MAX_HISTORY = 7200, MAX_RECONNECTS = 10;
  const META = {
    soil_pct: { title: 'soil', unit: '%', digits: 1, color: '--soil' },
    temp_C: { title: 'temp', unit: '°C', digits: 1, color: '--temp' },
    rh_pct: { title: 'hum', unit: '%', digits: 1, color: '--hum' },
    co2_ppm: { title: null, unit: 'ppm', digits: 0, color: '--co2' },
  };
  const MICS = ['micA_dBFS', 'micB_dBFS', 'micC_dBFS', 'micD_dBFS'];
  const SENSOR_KEYS = ['soil_pct', 'soil_V', 'soil_raw', 'temp_C', 'rh_pct', 'co2_ppm'];
  const EXPORT_FIELDS = ['sample', ...SENSOR_KEYS, ...MICS, 'audio', 'insect', 'insect_pct'];
  const $ = (id) => document.getElementById(id);
  const native = typeof window.AndroidBle === 'object' && window.AndroidBle ? window.AndroidBle : null;

  /* ---------- settings ---------- */
  const DEFAULTS = { lang: 'ja', theme: 'auto', design: 'glass' };
  const settings = Object.assign({}, DEFAULTS);
  try { Object.assign(settings, JSON.parse(localStorage.getItem('plantSettings') || '{}')); } catch (e) { /* storage may be unavailable */ }
  if (!['ja', 'en'].includes(settings.lang)) settings.lang = 'ja';
  if (!['auto', 'light', 'dark'].includes(settings.theme)) settings.theme = 'auto';
  if (!['glass', 'a', 'b', 'c'].includes(settings.design)) settings.design = 'glass';
  const darkQuery = window.matchMedia ? window.matchMedia('(prefers-color-scheme: dark)') : null;
  function saveSettings() { try { localStorage.setItem('plantSettings', JSON.stringify(settings)); } catch (e) { /* ignore */ } }
  function applySettings() {
    I18N.lang = settings.lang;
    document.documentElement.lang = settings.lang;
    const dark = settings.theme === 'dark' || (settings.theme === 'auto' && (!darkQuery || darkQuery.matches));
    document.body.className = 'design-' + settings.design + ' theme-' + (dark ? 'dark' : 'light') + (document.hidden ? ' paused' : '');
    const meta = document.querySelector('meta[name=theme-color]');
    if (meta) meta.content = dark ? '#0b1a14' : '#e8f2eb';
    document.querySelectorAll('[data-t]').forEach((el) => { el.textContent = t(el.dataset.t); });
    document.querySelectorAll('[data-t-aria]').forEach((el) => el.setAttribute('aria-label', t(el.dataset.tAria)));
    document.title = t('title');
    document.querySelectorAll('[data-setting]').forEach((group) => {
      group.querySelectorAll('button').forEach((b) => b.classList.toggle('on', b.dataset.v === settings[group.dataset.setting]));
    });
    $('helpText').textContent = native ? t('helpApp') : t('helpWeb');
    $('demo').textContent = state.demo ? t('demoStop') : t('demo');
    buildTiles();
    lastRecentKey = '';
    if (speech.on && speech.lang !== settings.lang) stopSpeech();
    renderSpeech();
    resetButtons();
    render();
  }
  if (darkQuery && darkQuery.addEventListener) darkQuery.addEventListener('change', () => { if (settings.theme === 'auto') applySettings(); });

  /* ---------- read aloud: the phone's own voice (app) or the browser's ---------- */
  const speech = { on: false, talking: false, lang: null, utter: null };
  const SPEECH_HELP = { muted: 'ttsMuted', noVoice: 'ttsNoVoice', noEngine: 'ttsNoEngine', failed: 'ttsFailed' };
  function speechText() {
    const a = sensorSample(), b = soundSample();
    const part = (id, s) => ({ on: state.demo || links[id].mode === 'live' || (!!s && s.role === 'legacy' && mode() === 'live'), fresh: isFresh(s), s });
    return buildSpeech({ demo: state.demo, sensor: part('sensor', a), sound: part('sound', b) });
  }
  function toggleSpeech() {
    if (speech.on) { stopSpeech(); return; }
    const text = speechText(), synth = window.speechSynthesis;
    if (noticeKey && noticeKey.startsWith('tts')) setNotice(null);
    if (native ? typeof native.speak !== 'function' : !synth) { setNotice(native ? 'ttsNoEngine' : 'ttsWeb'); return; }
    speech.on = true; speech.talking = false; speech.lang = settings.lang;
    renderSpeech();
    if (native) { native.speak(text, settings.lang); return; }
    synth.cancel();
    const u = new SpeechSynthesisUtterance(text);
    u.lang = settings.lang === 'ja' ? 'ja-JP' : 'en-US';
    speech.utter = u;
    u.onstart = () => { if (speech.utter === u) onSpeech('start'); };
    u.onend = () => { if (speech.utter === u) onSpeech('done'); };
    u.onerror = (e) => { if (speech.utter === u) onSpeech('error', e.error === 'language-unavailable' || e.error === 'voice-unavailable' ? 'noVoice' : 'failed'); };
    synth.speak(u);
  }
  function stopSpeech() {
    speech.on = speech.talking = false; speech.utter = null;
    if (native) { if (typeof native.stopSpeaking === 'function') native.stopSpeaking(); } else if (window.speechSynthesis) window.speechSynthesis.cancel();
    renderSpeech();
  }
  function onSpeech(what, code) {
    if (what === 'start') speech.talking = speech.on;
    else { speech.on = speech.talking = false; speech.utter = null; }
    if (what === 'error') setNotice(SPEECH_HELP[code] || 'ttsFailed');
    renderSpeech();
  }
  function renderSpeech() {
    const b = $('speak'), label = t(speech.on ? 'speakStop' : 'speak');
    b.classList.toggle('on', speech.on); b.classList.toggle('talking', speech.talking);
    b.setAttribute('aria-pressed', String(speech.on)); b.setAttribute('aria-label', label);
    $('speakLabel').textContent = label;
  }

  /* ---------- state ---------- */
  const state = {
    history: [], latest: null, selected: 'soil_pct', userDisconnect: false,
    demo: false, demoTimer: null, demoSample: 0, connectedSince: null, events: [], lastExport: null,
    recent: [],              // [{time, code}] newest first (sound board results)
    insectCode: null, insectSince: null,
  };
  const links = {};
  for (const id of BOARD_IDS) {
    links[id] = { id, mode: 'idle', reconnects: 0, rssi: null, name: null, address: null, userClosed: false, msgKey: 'notConnected', msgVars: null,
      device: null, characteristic: null, latest: null, readings: 0, expected: 0, received: 0, lastSample: null, lastUp: null, decoder: null };
    links[id].decoder = new SnapshotDecoder((s) => onSample(id, s), (v) => onLive(id, v));
  }
  const textDecoder = new TextDecoder('utf-8');

  /* ---------- helpers ---------- */
  const fmt = (v, d) => (v === null || v === undefined || !Number.isFinite(v) ? '—' : (d === 0 ? Math.round(v).toLocaleString('en-US') : v.toFixed(d)));
  const hhmm = (ms) => { const d = new Date(ms); return String(d.getHours()).padStart(2, '0') + ':' + String(d.getMinutes()).padStart(2, '0'); };
  const timeStr = (ms) => new Date(ms).toLocaleTimeString(settings.lang === 'ja' ? 'ja-JP' : 'en-GB', { hour: '2-digit', minute: '2-digit', second: '2-digit' });
  let noticeKey = null, noticeVars = null;
  function setNotice(key, vars) { noticeKey = key; noticeVars = vars; $('notice').textContent = key ? t(key, vars) : ''; }
  function svgEl(name, attrs) { const el = document.createElementNS('http://www.w3.org/2000/svg', name); for (const k in attrs) el.setAttribute(k, attrs[k]); return el; }
  const css = (v) => getComputedStyle(document.body).getPropertyValue(v).trim();
  function mode() {
    if (state.demo) return 'demo';
    if (BOARD_IDS.some((b) => links[b].mode === 'live')) return 'live';
    if (BOARD_IDS.some((b) => links[b].mode === 'connecting')) return 'connecting';
    return 'idle';
  }
  function sensorSample() {
    const a = links.sensor.latest, b = links.sound.latest, legacy = b && b.role === 'legacy' ? b : null;
    if (a && legacy) return legacy.time > a.time ? legacy : a;
    return a || legacy;
  }
  function soundSample() {
    const a = links.sound.latest, b = links.sensor.latest, legacy = b && b.role === 'legacy' ? b : null;
    if (a && legacy) return legacy.time > a.time ? legacy : a;
    return a || legacy;
  }
  const isFresh = (s) => !!s && (mode() === 'live' || mode() === 'demo') && Date.now() - Math.max(s.time, s.liveAt || 0) <= STALE_MS;
  const boardName = (id) => t(BOARDS[id].key);

  /* ---------- incoming data ---------- */
  function onSample(board, sample) {
    const link = links[board];
    // Browser: a board picked without a known name is placed by its role= line.
    if (!native && sample.role && sample.role !== 'legacy' && sample.role !== board && links[sample.role].mode === 'idle') {
      relink(board, sample.role);
      return onSample(sample.role, sample);
    }
    if (native && sample.role && sample.role !== 'legacy' && sample.role !== board) {
      const other = sample.role, addr = link.address;
      link.decoder.reset();
      if (link.swapping) return;
      link.swapping = true;
      native.disconnectBoard(board);
      link.mode = 'idle'; link.rssi = null; link.msgKey = 'notConnected'; link.latest = null;
      if (addr && links[other].mode !== 'live') {
        links[other].mode = 'connecting'; links[other].msgKey = 'connecting'; links[other].userClosed = false;
        native.connectBoard(other, addr);
      }
      setNotice('swapped', { b: boardName(other) });
      setTimeout(() => { link.swapping = false; }, 1500);
      resetButtons(); renderLinks();
      return;
    }
    trackSample(link, sample);
    link.latest = sample;
    checkClock(link, sample);
    if (sample.role === 'sound' || sample.role === 'legacy') noteInsect(sample);
    if (sample.role === 'sensor' || sample.role === 'legacy') {
      const snd = soundSample();
      const point = { time: sample.time, sample: sample.sample };
      for (const k of SENSOR_KEYS) point[k] = sample[k];
      for (const k of MICS) point[k] = snd ? snd[k] : null;
      point.audio = snd ? snd.audio : null; point.insect = snd ? snd.insect : null; point.insect_pct = snd ? snd.insect_pct : null;
      state.history.push(point);
      if (state.history.length > MAX_HISTORY) state.history.splice(0, state.history.length - MAX_HISTORY);
    }
    render();
  }
  // The board reports its own clock. When it is more than 3 s off, send it the phone's time.
  const CLOCK_LIMIT_S = 3, CLOCK_RETRY_MS = 10000;
  function clockOff(s) {          // seconds the board is ahead of this phone, null = not known
    const m = /^(\d\d)(\d\d)(\d\d)(\d\d)(\d\d)(\d\d)$/.exec(s.clk || '');
    return m ? Math.round((new Date(2000 + +m[1], m[2] - 1, +m[3], +m[4], +m[5], +m[6]).getTime() - s.clkAt) / 1000) : null;
  }
  function checkClock(link, s) {
    const off = clockOff(s);
    if (off === null || state.demo) return;
    if (Math.abs(off) <= CLOCK_LIMIT_S) { link.clockTries = 0; return; }
    if (s.time - (link.clockSentAt || 0) < CLOCK_RETRY_MS) return;
    link.clockSentAt = s.time; link.clockTries = (link.clockTries || 0) + 1;
    if (native) { if (typeof native.setClock === 'function') native.setClock(link.id); return; }
    const ch = link.characteristic;
    if (!ch || typeof ch.writeValueWithoutResponse !== 'function') return;
    setTimeout(() => {              // on a whole second
      const d = new Date(), p = (n) => String(n).padStart(2, '0');
      const text = 't=' + d.getFullYear() + p(d.getMonth() + 1) + p(d.getDate()) + p(d.getHours()) + p(d.getMinutes()) + p(d.getSeconds());
      ch.writeValueWithoutResponse(new TextEncoder().encode(text)).catch(() => { /* tried again in 10 s */ });
    }, 1005 - (Date.now() % 1000));
  }
  // Fast lines between two full readings: mic levels (about 12 per second), a new insect
  // result, soil and CO2 / temperature / humidity the moment the board has them.
  let liveFrame = 0;
  function onLive(board, v) {
    const s = links[board].latest;
    if (!s || links[board].mode !== 'live') return;     // wait for the first full reading
    Object.assign(s, v); s.liveAt = Date.now();
    if ('insect' in v) { noteInsect(Object.assign({}, s, { time: s.liveAt })); renderInsect(); return; }
    if ('soil_pct' in v || 'co2_ppm' in v) { renderValues(sensorSample()); renderBanner(); return; }
    if (!liveFrame) liveFrame = requestAnimationFrame(() => { liveFrame = 0; renderMics(soundSample()); });
  }
  // Recently heard: a named sound (insect or other) is added when it changes, or after a minute.
  function noteInsect(s) {
    const c = s.insect;
    if (c !== state.insectCode) { state.insectCode = c; state.insectSince = s.time; }
    if (!c || c === 'BG' || c === 'off' || c === 'wait' || c === 'maybe' || !I18N.hasName(c)) return;
    const last = state.recent[0];
    if (last && last.code === c && s.time - last.time < 60000) return;
    state.recent.unshift({ time: s.time, code: c });
    state.recent.length = Math.min(state.recent.length, 20);
  }
  function relink(from, to) {     // move a browser connection to the other board's slot
    const a = links[from], b = links[to];
    for (const k of ['mode', 'reconnects', 'rssi', 'name', 'device', 'characteristic', 'msgKey', 'msgVars']) { const v = a[k]; a[k] = b[k]; b[k] = v; }
    if (b.device) b.device.__board = to;
    a.decoder.reset();
  }

  /* ---------- Android app bridge ---------- */
  const ERROR_HELP = { notFound: 'notFoundWhy', pairing: 'pairWhy', scanFailed: 'scanFailWhy', noService: 'wrongSketchWhy' };
  function onNativeEvent(ev) {
    if (!ev) return;
    const link = links[ev.board];
    if (ev.type === 'rssi') { if (link) link.rssi = Number.isFinite(ev.value) ? ev.value : null; renderStatus(); renderLinks(); return; }
    if (ev.type === 'data') { if (link && link.mode === 'live' && typeof ev.text === 'string') link.decoder.feed(ev.text); return; }
    if (ev.type === 'speech') { onSpeech(ev.state, ev.code); return; }
    if (ev.type === 'found') { pickerFound(ev); return; }
    if (ev.type === 'scanDone') { pickerDone(ev.code); return; }
    if (!link) {
      if (ev.state === 'permission') setNotice('allowNearby');
      else if (ev.state === 'error') {
        for (const b of BOARD_IDS) { links[b].mode = 'idle'; links[b].rssi = null; links[b].msgKey = 'notConnected'; }
        resetButtons(); noticeKey = null; $('notice').textContent = ev.message || '';
      }
      renderLinks(); return;
    }
    switch (ev.state) {
      case 'scanning':
        link.mode = 'connecting';
        if (ev.code === 'scanWait') { link.msgKey = 'scanWait'; link.msgVars = { s: ev.message }; setNotice('scanWaitWhy', { s: ev.message }); }
        else { link.msgKey = 'searching'; setNotice('searchingBoth'); }
        break;
      case 'connecting': link.mode = 'connecting'; link.msgKey = 'connecting'; break;
      case 'connected': if (ev.address) link.address = ev.address; onConnected(link, ev.name || BOARDS[link.id].name); break;
      case 'disconnected': onLinkLost(link); break;
      case 'error':
        link.mode = 'idle'; link.rssi = null; link.reconnects = 0; link.decoder.reset();
        link.msgKey = ev.code === 'pairing' ? 'pairShort' : ev.code === 'scanFailed' ? 'scanFailShort' : ev.code === 'noService' ? 'wrongSketch' : 'notFound';
        if (ERROR_HELP[ev.code]) { setNotice(ERROR_HELP[ev.code], { b: boardName(link.id) }); addEvent(t(ERROR_HELP[ev.code], { b: boardName(link.id) }), 'warn'); }
        else addEvent(ev.message || t('notFound'), 'warn');
        break;
    }
    resetButtons();      // every state change updates that board's button
    renderLinks();
  }
  window.__nativeBle = onNativeEvent;

  /* ---------- Bluetooth ---------- */
  function bluetoothProblem() {
    if (native) return null;
    if (!window.isSecureContext) return 'httpsOnly';
    if (!navigator.bluetooth) return 'noWebBt';
    return null;
  }
  function boardOfName(name) {
    if (name === BOARDS.sensor.name) return 'sensor';
    if (name === BOARDS.sound.name || name === LEGACY_NAME) return 'sound';
    return null;
  }
  // "Connect both": the app uses the boards picked before (or searches); the browser adds one board per tap.
  async function connect() {
    const problem = bluetoothProblem();
    if (problem) { setNotice(problem); return; }
    stopDemo();
    state.userDisconnect = false;
    if (native) {
      for (const b of BOARD_IDS) if (links[b].mode === 'idle') { links[b].reconnects = 0; links[b].userClosed = false; links[b].mode = 'connecting'; links[b].msgKey = 'starting'; }
      renderLinks(); resetButtons(); native.connect(); return;
    }
    const missing = BOARD_IDS.find((b) => links[b].mode === 'idle');
    if (missing) connectOne(missing);
  }
  // One board: the app opens the list of nearby boards; the browser opens its device chooser.
  async function connectOne(board) {
    const problem = bluetoothProblem();
    if (problem) { setNotice(problem); return; }
    stopDemo();
    state.userDisconnect = false;
    links[board].userClosed = false;
    if (native) { openPicker(board); return; }
    try {
      const device = await navigator.bluetooth.requestDevice({
        filters: [{ name: BOARDS.sensor.name }, { name: BOARDS.sound.name }, { name: LEGACY_NAME }, { services: [SERVICE_UUID] }],
        optionalServices: [SERVICE_UUID],
      });
      const named = boardOfName(device.name);
      const slot = named && links[named].mode === 'idle' ? named : board;
      const link = links[slot];
      device.__board = slot;
      link.device = device;
      device.addEventListener('gattserverdisconnected', () => onGattDisconnected(links[device.__board]));
      link.reconnects = 0;
      await openGatt(link);
    } catch (err) {
      if (err && err.name === 'NotFoundError') setNotice('noDevice');
      else setNotice('cantConnect', { e: err && err.message ? err.message : String(err) });
      renderLinks(); resetButtons();
    }
  }
  function disconnectOne(board) {
    const link = links[board];
    link.userClosed = true;
    if (native) native.disconnectBoard(board);
    else if (link.device && link.device.gatt.connected) link.device.gatt.disconnect();
    link.mode = 'idle'; link.rssi = null; link.msgKey = 'notConnected';
    if (mode() === 'idle') state.connectedSince = null;
    resetButtons(); renderLinks();
  }
  function boardButton(board) {
    const m = links[board].mode;
    if (m === 'live' || m === 'connecting') disconnectOne(board); else connectOne(board);
  }

  /* ---------- board picker (app) ---------- */
  let pickerBoard = null, pickerItems = [];
  function openPicker(board) {
    pickerBoard = board; pickerItems = [];
    $('pickerTitle').textContent = t('pickTitle', { b: boardName(board) });
    $('pickerHint').textContent = t('pickSearching'); $('pickerHint').classList.add('busy');
    $('pickerList').textContent = '';
    $('picker').hidden = false; $('sheetBackdrop').hidden = false;
    native.scanBoards();
  }
  function closePicker() {
    if (!$('picker').hidden && native) native.stopScanBoards();
    $('picker').hidden = true; if ($('settings').hidden) $('sheetBackdrop').hidden = true;
    pickerBoard = null;
  }
  // Which board an address / name looks like: name first, then the fixed address (20 = sound, 21 = sensor).
  function guessBoard(name, addr) {
    const n = boardOfName(name || '');
    if (n) return n;
    const A = (addr || '').toUpperCase();
    if (/^21:84:06:14:AB:CD$|^CD:AB:14:06:84:21$/.test(A)) return 'sensor';
    if (/^20:84:06:14:AB:CD$|^CD:AB:14:06:84:20$/.test(A)) return 'sound';
    return null;
  }
  function pickerFound(ev) {
    if (!pickerBoard || !ev.address) return;
    const old = pickerItems.find((d) => d.address === ev.address);
    if (old) { if (Number.isFinite(ev.rssi)) { old.rssi = ev.rssi; old.held = false; } if (ev.name) old.name = ev.name; }
    else pickerItems.push({ address: ev.address, name: ev.name || null, rssi: ev.rssi, held: !!ev.held });
    drawPicker();
  }
  function pickerDone(code) {
    if (!pickerBoard) return;
    if (code && code.startsWith('scanWait:')) { $('pickerHint').textContent = t('scanWaitWhy', { s: code.slice(9) }); return; }   // still busy
    $('pickerHint').classList.remove('busy');
    $('pickerHint').textContent = pickerItems.length ? t('pickFound', { n: pickerItems.length, b: boardName(pickerBoard) }) : t(code === 'scanFailed' ? 'scanFailWhy' : 'pickNone');
  }
  function drawPicker() {
    const ul = $('pickerList'), board = pickerBoard;
    const items = pickerItems.slice().sort((x, y) => (guessBoard(y.name, y.address) === board) - (guessBoard(x.name, x.address) === board) || (y.rssi || -100) - (x.rssi || -100));
    ul.textContent = '';
    for (const d of items) {
      const guess = guessBoard(d.name, d.address);
      const usedBy = BOARD_IDS.find((b) => b !== board && links[b].mode === 'live' && links[b].address === d.address);
      const li = document.createElement('li'), btn = document.createElement('button');
      btn.className = guess === board ? 'rec' : '';
      btn.disabled = !!usedBy;
      const sig = signal(d.rssi);
      btn.innerHTML = '<span class="pn"><b></b><small></small></span><span class="bars"><i style="height:4px"></i><i style="height:6px"></i><i style="height:9px"></i><i style="height:11px"></i></span>';
      btn.querySelector('b').textContent = d.name || t('noName');
      btn.querySelector('small').textContent = d.address + (Number.isFinite(d.rssi) ? ' · ' + d.rssi + ' dBm' : d.held ? ' · ' + t('heldByPhone') : '');
      btn.querySelectorAll('.bars i').forEach((el, i) => el.classList.toggle('on', !!sig && i < sig[0]));
      if (usedBy || guess === board) {
        const tag = document.createElement('span'); tag.className = 'tag' + (usedBy ? ' use' : '');
        tag.textContent = usedBy ? t('inUse', { b: boardName(usedBy) }) : t('recommended');
        btn.insertBefore(tag, btn.querySelector('.bars'));
      }
      btn.addEventListener('click', () => pick(d.address));
      li.appendChild(btn); ul.appendChild(li);
    }
  }
  function pick(address) {
    const board = pickerBoard, link = links[board];
    closePicker();
    link.mode = 'connecting'; link.msgKey = 'connecting'; link.reconnects = 0; link.userClosed = false; link.address = address;
    native.connectBoard(board, address);
    resetButtons(); renderLinks();
  }

  async function openGatt(link) {
    link.mode = 'connecting'; link.msgKey = 'connecting'; renderLinks();
    const device = link.device;
    const server = await device.gatt.connect();
    const service = await server.getPrimaryService(SERVICE_UUID);
    const ch = await service.getCharacteristic(CHAR_UUID);
    ch.addEventListener('characteristicvaluechanged', (event) => {
      const dv = event.target.value;
      links[device.__board].decoder.feed(textDecoder.decode(new Uint8Array(dv.buffer, dv.byteOffset, dv.byteLength)));
    });
    link.decoder.reset();
    await ch.startNotifications();
    link.characteristic = ch;
    onConnected(link, device.name || BOARDS[link.id].name);
  }
  function onConnected(link, name) {
    if (!state.connectedSince) state.connectedSince = Date.now();
    link.decoder.reset();
    link.mode = 'live'; link.name = name; link.reconnects = 0; link.msgKey = 'waitingFirst';
    $('connect').disabled = false;
    resetButtons();
    setNotice('connected', { n: name + (name === LEGACY_NAME ? t('legacy') : '') });
    renderLinks();
  }
  function onGattDisconnected(link) { link.characteristic = null; onLinkLost(link); }
  function retryLink(link) {
    if (state.userDisconnect || state.demo || link.userClosed) return;
    if (native) native.reconnectBoard(link.id);
    else openGatt(link).catch(() => onGattDisconnected(link));
  }
  function onLinkLost(link) {
    link.decoder.reset(); link.rssi = null;
    if (state.userDisconnect || state.demo || link.userClosed) { link.mode = 'idle'; renderLinks(); return resetButtons(); }
    if (link.mode === 'idle') return;
    if (link.reconnects < MAX_RECONNECTS) {
      link.reconnects++;
      link.mode = 'connecting'; link.msgKey = 'lostRetry'; link.msgVars = { n: link.reconnects, m: MAX_RECONNECTS };
      const tryNo = link.reconnects;
      setTimeout(() => { if (link.mode === 'connecting' && link.reconnects === tryNo) retryLink(link); }, Math.min(1500 * tryNo, 5000));
    } else {
      link.mode = 'idle'; link.msgKey = 'lostGiveUp';
      addEvent(t('aLost', { b: boardName(link.id), t: timeStr(Date.now()) }), 'bad');
      if (mode() === 'idle') { if (native) native.disconnect(); setNotice('lostAll'); }
      resetButtons();
    }
    renderLinks();
  }
  function disconnect() {
    state.userDisconnect = true; state.connectedSince = null;
    if (native) native.disconnect();
    for (const b of BOARD_IDS) {
      const link = links[b];
      link.userClosed = true;
      if (!native && link.device && link.device.gatt.connected) link.device.gatt.disconnect();
      link.mode = 'idle'; link.rssi = null; link.msgKey = 'notConnected';
    }
    resetButtons(); setNotice('disconnected'); renderLinks();
  }
  function resetButtons() {
    for (const b of BOARD_IDS) {
      const m = links[b].mode, btn = $(b === 'sensor' ? 'btnSensor' : 'btnSound');
      btn.textContent = m === 'live' ? t('btnDisconnect') : m === 'connecting' ? t('btnCancel') : t('btnConnect');
      btn.classList.toggle('off', m !== 'idle');
    }
    const anyIdle = BOARD_IDS.some((b) => links[b].mode === 'idle');
    const anyUp = BOARD_IDS.some((b) => links[b].mode !== 'idle');
    $('connect').hidden = !(anyIdle && BOARD_IDS.every((b) => links[b].mode === 'idle'));
    $('disconnect').hidden = !(BOARD_IDS.every((b) => links[b].mode !== 'idle'));
    $('connect').disabled = false;
    void anyUp;
  }

  /* ---------- demo ---------- */
  function startDemo() {
    if (state.demo) return stopDemo(true);
    if (mode() === 'live' || mode() === 'connecting') disconnect();
    state.demo = true; state.connectedSince = Date.now();
    $('demo').textContent = t('demoStop');
    closeSettings();
    const codes = ['KO', 'KO', 'TK', 'HV', 'SZ', 'BG', 'maybe'];
    const tick = () => {
      const s = Date.now() / 1000, n = ++state.demoSample;
      const listening = Math.floor(s / 30) % 4 !== 3;
      const code = codes[Math.floor(s / 9) % codes.length];
      links.sensor.decoder.feed(['sample=' + n, 'role=sensor', 'soil_pct=' + (52 + 9 * Math.sin(s / 40)).toFixed(1), 'soil_V=' + (2.1 + 0.2 * Math.sin(s / 40)).toFixed(3),
        'soil_raw=' + Math.round(400 + 20 * Math.sin(s / 40)), 'temp_C=' + (24 + 1.5 * Math.sin(s / 60)).toFixed(1), 'rh_pct=' + (52 + 6 * Math.cos(s / 50)).toFixed(1),
        'co2_ppm=' + Math.round(700 + 160 * Math.sin(s / 30)), 'scd=ok', 'sd=log.csv', 'rtc=rx8130', 'up=' + Math.floor(performance.now() / 1000 + 5400), 'audio=none'].join('\n') + '\n');
      links.sound.decoder.feed(['sample=' + n, 'role=sound', ...MICS.map((m, i) => m + '=' + (listening ? (-55 + 15 * Math.random() + i * 3).toFixed(1) : 'NA')),
        'sd=sounds5.csv', 'rtc=rx8130', 'up=' + Math.floor(performance.now() / 1000 + 5300),
        'insect=' + (listening ? code : 'off'), 'insect_pct=' + (listening ? 80 + Math.round(15 * Math.random()) : 'NA'), 'maybe=' + (code === 'maybe' ? 'TK,TO' : '-'),
        'buzz=' + (listening ? 'none' : 'off'), 'audio=' + (listening ? 'listening' : 'off')].join('\n') + '\n');
    };
    tick(); state.demoTimer = setInterval(tick, 1200);
    renderLinks();
  }
  function stopDemo(announce) {
    if (state.demoTimer) clearInterval(state.demoTimer);
    state.demoTimer = null;
    $('demo').textContent = t('demo');
    if (state.demo) {
      state.demo = false; state.history = []; state.recent = []; state.insectCode = null;
      resetSessionStats();
      for (const b of BOARD_IDS) links[b].latest = null;
      if (announce) setNotice('demoStopped');
      render(); renderLinks();
    }
  }

  /* ---------- export ---------- */
  function exportCsv() {
    if (!state.history.length) { setNotice('nothingToExport'); closeSettings(); return; }
    const rows = [['time', ...EXPORT_FIELDS].join(',')];
    for (const s of state.history) rows.push([new Date(s.time).toISOString(), ...EXPORT_FIELDS.map((k) => (s[k] === null || s[k] === undefined ? 'NA' : s[k]))].join(','));
    const csv = rows.join('\n') + '\n';
    const filename = 'spresense_readings_' + new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-') + (state.demo ? '_DEMO' : '') + '.csv';
    state.lastExport = Date.now();
    closeSettings();
    if (native && typeof native.saveCsv === 'function') { noticeKey = null; $('notice').textContent = native.saveCsv(filename, csv); return; }
    const blob = new Blob([csv], { type: 'text/csv' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob); a.download = filename;
    document.body.appendChild(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(a.href), 1000);
  }

  /* ---------- status panel ---------- */
  const SCD_TEXT = { ok: ['ok', 'sMeasuring'], warm: ['warn', 'sWarm'], start: ['warn', 'sStart'], stale: ['warn', 'sStale'], none: ['bad', 'sNone'] };
  const RTC_TEXT = { rx8130: ['ok', 'sRx'], board: ['warn', 'sBoardClock'], none: ['bad', 'sNoClock'] };
  const AUDIO_TEXT = { listening: ['ok', 'sListen'], recording: ['ok', 'sRec'], off: ['off', 'sMicOff'], fault: ['bad', 'sFault'] };
  const TILES = [['soil', 'tSoil'], ['scd', 'tScd'], ['mics', 'tMics'], ['sd_sensor', 'tSdSensor'], ['rtc_sensor', 'tRtcSensor'], ['link_sensor', 'tLinkSensor'],
    ['sd_sound', 'tSdSound'], ['rtc_sound', 'tRtcSound'], ['link_sound', 'tLinkSound']];
  const tileEls = {}; const bars = {};
  function buildTiles() {
    const box = $('health'); box.textContent = '';
    for (const [id, key] of TILES) {
      const el = document.createElement('div');
      el.className = 'tile'; el.dataset.tile = id; el.dataset.level = 'off';
      el.innerHTML = '<span class="dot light"></span><div><b></b><small>—</small></div>';
      el.querySelector('b').textContent = t(key);
      box.appendChild(el);
      tileEls[id] = { el, title: el.querySelector('b'), text: el.querySelector('small'), light: el.querySelector('.light') };
    }
    for (const b of BOARD_IDS) {
      const el = document.createElement('span'); el.className = 'bars';
      el.innerHTML = '<i style="height:4px"></i><i style="height:6px"></i><i style="height:9px"></i><i style="height:11px"></i>';
      tileEls['link_' + b].title.appendChild(el); bars[b] = el;
    }
  }
  function setTile(id, level, text) {
    tileEls[id].el.dataset.level = level; tileEls[id].text.textContent = text;
    tileEls[id].light.className = 'dot light' + (level === 'off' ? '' : ' ' + level);
  }
  function resetSessionStats() { for (const b of BOARD_IDS) Object.assign(links[b], { readings: 0, expected: 0, received: 0, lastSample: null, lastUp: null }); state.events = []; }
  function addEvent(text, level) { state.events.unshift({ time: Date.now(), text, level }); state.events.length = Math.min(state.events.length, 5); }
  function trackSample(link, s) {
    link.readings++;
    const restarted = link.lastSample !== null && (s.sample <= link.lastSample || (Number.isFinite(s.up) && Number.isFinite(link.lastUp) && s.up < link.lastUp));
    if (restarted) { if (mode() === 'live') addEvent(t('aRestart', { b: boardName(link.id), t: timeStr(Date.now()) }), 'bad'); link.expected += 1; }
    else if (link.lastSample === null) link.expected += 1;
    else link.expected += s.sample - link.lastSample;
    link.received += 1; link.lastSample = s.sample; link.lastUp = Number.isFinite(s.up) ? s.up : null;
  }
  const duration = (sec) => {
    if (!Number.isFinite(sec) || sec < 0) return '—';
    const ja = settings.lang === 'ja';
    if (sec < 60) return Math.floor(sec) + (ja ? '秒' : ' s');
    if (sec < 3600) return Math.floor(sec / 60) + (ja ? '分' : ' min');
    return Math.floor(sec / 3600) + (ja ? '時間' : ' h ') + String(Math.floor((sec % 3600) / 60)).padStart(2, '0') + (ja ? '分' : ' m');
  };
  function signal(rssi) {
    if (!Number.isFinite(rssi)) return null;
    if (rssi >= -60) return [4, 'ok']; if (rssi >= -70) return [3, 'ok']; if (rssi >= -80) return [2, 'warn']; return [1, 'warn'];
  }
  // One board's link as [level, text, signal].
  function linkStatus(link) {
    const s = link.latest, fresh = isFresh(s), sig = signal(link.rssi);
    if (state.demo) return ['warn', t('demoMode'), null];
    if (link.mode === 'live' && s && !fresh) return ['warn', t('noData'), sig];
    if (link.mode === 'live' && !s) return ['warn', t('waitingFirst'), sig];
    if (link.mode === 'live') return [sig ? sig[1] : 'ok', Number.isFinite(link.rssi) ? t('liveRssi', { r: link.rssi }) : t('live'), sig];
    if (link.mode === 'connecting') return ['warn', t(link.msgKey, link.msgVars), null];
    if (BOARD_IDS.some((b) => links[b].mode === 'live')) return ['warn', t(link.msgKey, link.msgVars), null];
    return ['off', t(link.msgKey, link.msgVars), null];
  }
  function renderLinks() {
    for (const b of BOARD_IDS) {
      const [level, text] = linkStatus(links[b]);
      const cls = 'dot' + (level === 'off' ? '' : ' ' + level);
      $(b === 'sensor' ? 'linkSensor' : 'linkSound').textContent = text;
      $(b === 'sensor' ? 'dotSensor' : 'dotSound').className = cls;
      document.querySelector('#' + (b === 'sensor' ? 'chipSensor' : 'chipSound') + ' .dot').className = cls;
    }
    if (statusReady) { renderStatus(); renderBanner(); }
  }
  let statusReady = false;

  function renderStatus() {
    const a = sensorSample(), b = soundSample(), freshA = isFresh(a), freshB = isFresh(b);
    const alerts = [];
    for (const id of BOARD_IDS) {
      const [level, text, sig] = linkStatus(links[id]);
      bars[id].querySelectorAll('i').forEach((el, i) => el.classList.toggle('on', !!sig && i < sig[0]));
      setTile('link_' + id, level, text);
      if (links[id].mode === 'live' && sig && sig[0] <= 1) alerts.push(['warn', t('aWeak', { b: boardName(id), r: links[id].rssi })]);
    }
    if (!a) for (const id of ['soil', 'scd', 'sd_sensor', 'rtc_sensor']) setTile(id, 'off', '—');
    else {
      const old = freshA ? '' : t('sOld');
      if (!Number.isFinite(a.soil_pct)) setTile('soil', 'bad', t('sNoData'));
      else if (a.soil_pct <= 0 || a.soil_pct >= 100) setTile('soil', 'warn', t('sLimit', { e: t(a.soil_pct <= 0 ? 'sDryEnd' : 'sWetEnd'), a: a.soil_raw }) + old);
      else setTile('soil', freshA ? 'ok' : 'warn', t('sReading', { a: a.soil_raw }) + old);
      const scd = a.scd ? SCD_TEXT[a.scd] : Number.isFinite(a.co2_ppm) ? ['ok', 'sMeasuring'] : ['bad', 'sNoData'];
      setTile('scd', freshA ? scd[0] : 'warn', t(scd[1]) + old);
      sdTile('sd_sensor', a, freshA); rtcTile('rtc_sensor', a, freshA);
      if (!freshA) dim(['soil', 'scd', 'sd_sensor', 'rtc_sensor']);
    }
    if (!b) for (const id of ['mics', 'sd_sound', 'rtc_sound']) setTile(id, 'off', '—');
    else {
      const old = freshB ? '' : t('sOld');
      const au = AUDIO_TEXT[b.audio] || AUDIO_TEXT.off;
      setTile('mics', au[0], t(au[1]) + old);
      sdTile('sd_sound', b, freshB); rtcTile('rtc_sound', b, freshB);
      if (!freshB) dim(['mics', 'sd_sound', 'rtc_sound']);
    }
    const active = mode() === 'live' || mode() === 'demo';
    $('statConnected').textContent = state.connectedSince && active ? duration((Date.now() - state.connectedSince) / 1000) : '—';
    $('statReadings').textContent = String(links.sensor.readings + links.sound.readings);
    const exp = links.sensor.expected + links.sound.expected, rec = links.sensor.received + links.sound.received;
    const pct = exp ? Math.round((100 * rec) / exp) : null;
    $('statReceived').textContent = pct === null ? '—' : pct + '%';
    if (pct !== null && pct < 90 && exp >= 20) alerts.push(['warn', t('aDrop', { p: pct })]);
    const upOf = (s) => (s && Number.isFinite(s.up) ? duration(s.up + (isFresh(s) ? (Date.now() - s.time) / 1000 : 0)) : '—');
    $('statUptime').textContent = !a && !b ? '—' : upOf(a) + ' · ' + upOf(b);
    const levels = TILES.map(([id]) => tileEls[id].el.dataset.level);
    const bad = levels.filter((l) => l === 'bad').length, warn = levels.filter((l) => l === 'warn').length;
    $('statusSummary').textContent = !a && !b && !active ? t('sumWait') : bad ? t('sumProb', { n: bad }) : warn ? t('sumWarn', { n: warn }) : t('sumOk');
    const list = $('alerts'); list.textContent = '';
    const items = alerts.concat(state.events.map((e) => [e.level, e.text]));
    if (!items.length && freshA && freshB && !bad && !warn) items.push(['ok', t('aOk')]);
    if (state.lastExport) items.push(['info', t('aExport', { t: timeStr(state.lastExport) })]);
    for (const [level, text] of items) { const li = document.createElement('li'); li.className = level; li.textContent = text; list.appendChild(li); }
  }
  function dim(ids) { for (const id of ids) if (tileEls[id].el.dataset.level === 'ok') setTile(id, 'warn', tileEls[id].text.textContent); }
  function sdTile(id, s, fresh) {
    const old = fresh ? '' : t('sOld');
    if (s.sd === undefined) setTile(id, 'off', t('sUnknown'));
    else if (s.sd === 'off') setTile(id, 'bad', t('sSdOff') + old);
    else if (s.sd === 'wait') setTile(id, 'warn', t('sSdWait') + old);
    else setTile(id, 'ok', t('sLogging', { f: s.sd }) + old);
  }
  function rtcTile(id, s, fresh) {
    if (s.rtc === undefined) setTile(id, 'off', t('sUnknown'));
    else {
      const link = links[id === 'rtc_sensor' ? 'sensor' : 'sound'], off = clockOff(s);
      let [level, key] = RTC_TEXT[s.rtc], text = t(key);
      if (off !== null) {
        const at = { t: s.clk.slice(6, 8) + ':' + s.clk.slice(8, 10) };
        if (Math.abs(off) <= CLOCK_LIMIT_S) text += ' · ' + t('sClock', at);
        else if ((link.clockTries || 0) <= 3) { level = 'warn'; text = t('sClockSet'); }
        else { level = 'bad'; text = t('sClockBad', at); }
      }
      setTile(id, level, text + (fresh ? '' : t('sOld')));
    }
  }

  /* ---------- banner: the one thing to know, in plain words ---------- */
  function renderBanner() {
    const a = sensorSample(), b = soundSample(), m = mode();
    let items = [];
    if (m === 'demo') items.push(['warn', 'bDemoTitle', null, 'bDemoText', null]);
    else if (m === 'idle' || m === 'connecting' && !a && !b) items.push(['off', 'bConnTitle', null, 'bConnText', null]);
    else {
      if (m === 'live') for (const id of BOARD_IDS) {
        if (links[id].mode === 'idle') items.push(['warn', 'boardMissing', { b: boardName(id) }, 'boardMissingWhy', { b: boardName(id) }]);
        else if (links[id].mode === 'connecting') items.push(['warn', 'boardSearching', { b: boardName(id) }, 'boardSearchingWhy', null]);
      }
      if (a && isFresh(a)) {
        if (a.scd === 'none') items.push(['bad', 'noScd', null, 'noScdWhy', null]);
        const c = a.co2_ppm, tc = a.temp_C, h = a.rh_pct, so = a.soil_pct;
        if (Number.isFinite(c)) {
          if (c >= 2000) items.push(['bad', 'co2Now', null, 'co2Why', { v: fmt(c, 0) }]);
          else if (c >= 1200) items.push(['bad', 'co2Vent', null, 'co2Why', { v: fmt(c, 0) }]);
          else if (c >= 800) items.push(['warn', 'co2Soon', null, 'co2Why', { v: fmt(c, 0) }]);
        }
        if (Number.isFinite(tc)) { if (tc > 28) items.push(['bad', 'hot', null, 'tempWhy', { v: fmt(tc, 1) }]); else if (tc < 18) items.push(['warn', 'cold', null, 'tempWhy', { v: fmt(tc, 1) }]); }
        if (Number.isFinite(h)) { if (h < 30) items.push(['warn', 'dryAir', null, 'humWhy', { v: fmt(h, 1) }]); else if (h > 65) items.push(['warn', 'humid', null, 'humWhy', { v: fmt(h, 1) }]); }
        if (Number.isFinite(so)) { if (so < 30) items.push(['warn', 'drySoil', null, 'soilWhy', { v: fmt(so, 1) }]); else if (so > 70) items.push(['warn', 'wetSoil', null, 'soilWhy', { v: fmt(so, 1) }]); }
        if (a.sd === 'off') items.push(['bad', 'noSd', null, 'noSdWhy', { b: boardName('sensor') }]);
      }
      if (b && isFresh(b)) {
        if (b.audio === 'fault') items.push(['bad', 'micFault', null, 'micFaultWhy', null]);
        if (b.sd === 'off') items.push(['bad', 'noSd', null, 'noSdWhy', { b: boardName('sound') }]);
      }
      if (!items.length && m === 'live' && !(isFresh(a) || isFresh(b))) items.push(['warn', 'bStaleTitle', null, 'bStaleText', null]);
      // bad first, then warnings
      items.sort((x, y) => (x[0] === 'bad' ? 0 : 1) - (y[0] === 'bad' ? 0 : 1));
    }
    const el = $('banner');
    if (!items.length) { el.dataset.level = 'ok'; $('bannerIcon').textContent = '✓'; $('bannerTitle').textContent = t('bOkTitle'); $('bannerText').textContent = t('bOkText'); return; }
    const [level, k, kv, wk, wv] = items[0];
    el.dataset.level = level;
    $('bannerIcon').textContent = level === 'off' ? '…' : level === 'ok' ? '✓' : '!';
    $('bannerTitle').textContent = t(k, kv) + (items.length > 1 ? t('more', { n: items.length - 1 }) : '');
    $('bannerText').textContent = t(wk, wv);
  }

  /* ---------- cards: pills + count-up ---------- */
  function pill(key, s) {
    const v = s ? s[key] : null;
    if (key !== 'soil_pct' && s && s.scd === 'none') return ['off', 'pNoSensor'];
    if (!Number.isFinite(v)) return null;
    switch (key) {
      case 'soil_pct': return v < 30 ? ['warn', 'pDry'] : v > 70 ? ['warn', 'pWet'] : ['ok', 'pJust'];
      case 'temp_C': return v < 18 ? ['warn', 'pCold'] : v > 28 ? ['bad', 'pHot'] : ['ok', 'pComfy'];
      case 'rh_pct': return v < 30 ? ['warn', 'pDryAir'] : v > 65 ? ['warn', 'pHumid'] : ['ok', 'pComfy'];
      default: return v < 800 ? ['ok', 'pGood'] : v < 1200 ? ['warn', 'pBitHigh'] : v < 2000 ? ['bad', 'pHigh'] : ['bad', 'pVeryHigh'];
    }
  }
  const shown = {};     // number now on screen per card
  const reduceMotion = window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  function countTo(key, target) {
    const el = $('v_' + key), d = META[key].digits;
    if (!Number.isFinite(target)) { shown[key] = null; el.textContent = '—'; return; }
    const from = shown[key];
    shown[key] = target;
    if (!Number.isFinite(from) || reduceMotion || from === target) { el.textContent = fmt(target, d); return; }
    const t0 = performance.now(), dur = 120;
    const step = (now) => {
      if (shown[key] !== target) return;                 // a newer value took over
      const p = Math.min(1, (now - t0) / dur), e = 1 - Math.pow(1 - p, 3);
      el.textContent = fmt(from + (target - from) * e, d);
      if (p < 1) requestAnimationFrame(step);
    };
    requestAnimationFrame(step);
  }

  /* ---------- sparkline + chart ---------- */
  function smoothPath(pts) {      // Catmull-Rom through the points, as cubic Béziers
    if (pts.length < 2) return '';
    let d = 'M' + pts[0][0].toFixed(1) + ' ' + pts[0][1].toFixed(1);
    for (let i = 0; i < pts.length - 1; i++) {
      const p0 = pts[i - 1] || pts[i], p1 = pts[i], p2 = pts[i + 1], p3 = pts[i + 2] || p2;
      const c1 = [p1[0] + (p2[0] - p0[0]) / 6, p1[1] + (p2[1] - p0[1]) / 6], c2 = [p2[0] - (p3[0] - p1[0]) / 6, p2[1] - (p3[1] - p1[1]) / 6];
      d += 'C' + c1[0].toFixed(1) + ' ' + c1[1].toFixed(1) + ' ' + c2[0].toFixed(1) + ' ' + c2[1].toFixed(1) + ' ' + p2[0].toFixed(1) + ' ' + p2[1].toFixed(1);
    }
    return d;
  }
  function series(key, since) {
    const out = [];
    for (const p of state.history) if (p.time >= since && Number.isFinite(p[key])) out.push(p);
    return out;
  }
  function renderSparks() {
    for (const key in META) {
      const svg = document.querySelector('svg[data-spark="' + key + '"]');
      svg.textContent = '';
      const pts = state.history.slice(-40).filter((p) => Number.isFinite(p[key]));
      if (pts.length < 2) continue;
      let lo = Math.min(...pts.map((p) => p[key])), hi = Math.max(...pts.map((p) => p[key]));
      if (hi - lo < 1e-6) { lo -= 1; hi += 1; }
      const xy = pts.map((p, i) => [3 + (i / (pts.length - 1)) * 64, 22 - ((p[key] - lo) / (hi - lo)) * 18]);
      svg.appendChild(svgEl('path', { d: smoothPath(xy), fill: 'none', stroke: 'var(' + META[key].color + ')', 'stroke-width': 2.4, 'stroke-linecap': 'round' }));
      const last = xy[xy.length - 1];
      svg.appendChild(svgEl('circle', { cx: last[0], cy: last[1], r: 2.6, fill: 'var(' + META[key].color + ')' }));
    }
  }
  function renderChart() {
    const key = state.selected, meta = META[key];
    const svg = $('chart'); svg.textContent = '';
    document.querySelector('.chart-card').style.setProperty('--sel', 'var(' + meta.color + ')');
    document.querySelectorAll('.tab').forEach((b) => b.classList.toggle('on', b.dataset.key === key));
    const pts = series(key, Date.now() - Number($('range').value) * 1000);
    $('emptyChart').hidden = pts.length >= 2;
    if (pts.length < 2) { $('minimum').textContent = '—'; $('maximum').textContent = '—'; return; }
    const W = 600, H = 190, top = 14, bottom = 22;
    let lo = Math.min(...pts.map((p) => p[key])), hi = Math.max(...pts.map((p) => p[key]));
    const mn = lo, mx = hi;
    if (hi - lo < 1e-6) { lo -= 1; hi += 1; }
    const pad = (hi - lo) * 0.12; lo -= pad; hi += pad;
    const t0 = pts[0].time, t1 = pts[pts.length - 1].time || t0 + 1;
    const xy = pts.map((p) => [((p.time - t0) / Math.max(1, t1 - t0)) * W, top + (1 - (p[key] - lo) / (hi - lo)) * (H - top - bottom)]);
    const color = 'var(' + meta.color + ')';
    const gid = 'grad_' + key;
    const defs = svgEl('defs', {}), lg = svgEl('linearGradient', { id: gid, x1: 0, x2: 0, y1: 0, y2: 1 });
    lg.appendChild(svgEl('stop', { offset: 0, 'stop-color': css(meta.color), 'stop-opacity': 0.38 }));
    lg.appendChild(svgEl('stop', { offset: 1, 'stop-color': css(meta.color), 'stop-opacity': 0 }));
    defs.appendChild(lg); svg.appendChild(defs);
    for (let k = 1; k <= 3; k++) svg.appendChild(svgEl('line', { class: 'grid', x1: 0, x2: W, y1: top + k * (H - top - bottom) / 4, y2: top + k * (H - top - bottom) / 4 }));
    const line = smoothPath(xy);
    svg.appendChild(svgEl('path', { d: line + 'L' + W + ' ' + (H - bottom) + 'L0 ' + (H - bottom) + 'Z', fill: 'url(#' + gid + ')' }));
    svg.appendChild(svgEl('path', { class: 'line', d: line, stroke: color }));
    const last = xy[xy.length - 1];
    svg.appendChild(svgEl('circle', { cx: last[0], cy: last[1], r: 4.5, fill: color }));
    const tl = svgEl('text', { x: 2, y: H - 5 }); tl.textContent = hhmm(t0); svg.appendChild(tl);
    const tr = svgEl('text', { x: W - 2, y: H - 5, 'text-anchor': 'end' }); tr.textContent = hhmm(t1); svg.appendChild(tr);
    $('minimum').textContent = t('min', { v: fmt(mn, meta.digits) + ' ' + meta.unit });
    $('maximum').textContent = t('max', { v: fmt(mx, meta.digits) + ' ' + meta.unit });
  }

  /* ---------- insect card ---------- */
  let lastInsectText = '', lastRecentKey = '';
  function renderInsect() {
    const s = soundSample(), card = document.querySelector('.insect');
    let name = '—', detail = '', conf = 0, color = 'var(--muted)', small = false, level = 'off';
    if (!s) { name = '—'; detail = ''; }
    else if (!('insect' in s)) { name = t('micOff'); }
    else if (s.buzz === 'MQ' || s.buzz === 'HF') { name = t(s.buzz === 'MQ' ? 'mqTest' : 'hfTest'); color = 'var(--warn)'; level = 'warn'; small = true; }
    else if (s.insect === 'off') { name = t('micOff'); detail = t('micOffWhy'); }
    else if (s.insect === 'wait' || s.insect === null) { name = t('warmup'); detail = t('warmupWhy'); color = 'var(--warn)'; }
    else if (s.insect === 'maybe') {
      const L = (s.maybe || []).filter((c) => I18N.hasName(c)).map((c) => I18N.name(c));
      name = t('maybe', { n: L.join(settings.lang === 'ja' ? '・' : ' / ') }); detail = t('maybeWhy'); color = 'var(--warn)'; small = true; level = 'warn';
    } else if (!I18N.hasName(s.insect)) { name = t('unknownCode', { c: s.insect }); small = true; }
    else if (s.insect === 'BG') { name = t('listening'); detail = t('listeningWhy'); color = 'var(--muted)'; level = 'off'; }
    else {
      name = I18N.name(s.insect); conf = s.insect_pct || 0; level = 'ok';
      if (I18N.isInsect(s.insect)) { detail = t('sure', { p: conf }); color = s.insect === 'HA' ? 'var(--warn)' : 'var(--soil)'; }
      else { detail = t('notInsect') + (conf ? ' · ' + t('sure', { p: conf }) : ''); color = 'var(--text)'; }
      if (name.length > 9) small = true;
    }
    const el = $('insectName');
    if (name !== lastInsectText) {     // fade to the new name
      lastInsectText = name;
      el.classList.add('fade');
      setTimeout(() => { el.textContent = name; el.classList.remove('fade'); }, reduceMotion ? 0 : 60);
    }
    el.style.color = color; el.classList.toggle('small', small);
    card.style.setProperty('--insect', level === 'ok' ? 'var(--ok)' : level === 'warn' ? 'var(--warn)' : 'var(--off)');
    $('confBar').style.width = (s && s.insect !== 'maybe' && s.insect !== 'BG' && conf ? conf : 0) + '%';
    $('insectDetail').textContent = detail;
    $('insectSince').textContent = state.insectSince && s && s.insect && s.insect !== 'off' ? t('since', { t: hhmm(state.insectSince) }) : '';
    // recent list (only rebuilt when it changed, so new rows slide in)
    const key = state.recent.slice(0, 3).map((r) => r.time + r.code).join('|') + settings.lang;
    if (key !== lastRecentKey) {
      const ul = $('recentList'); ul.textContent = '';
      if (!state.recent.length) { const li = document.createElement('li'); li.className = 'none'; li.textContent = t('noneYet'); ul.appendChild(li); }
      state.recent.slice(0, 3).forEach((r, i) => {
        const li = document.createElement('li');
        if (i > 0 || lastRecentKey === '') li.style.animation = 'none';
        li.innerHTML = '<em></em><span></span>';
        li.querySelector('em').textContent = hhmm(r.time); li.querySelector('span').textContent = I18N.name(r.code);
        ul.appendChild(li);
      });
      lastRecentKey = key;
    }
    renderMics(s);
  }
  function renderMics(s) {
    const live = s && s.audio && s.audio !== 'off' && s.audio !== 'fault';
    document.querySelectorAll('#meters i').forEach((m, i) => {
      const v = s ? s[MICS[i]] : null;
      m.style.setProperty('--h', (Number.isFinite(v) ? Math.max(4, Math.min(100, ((v + 90) / 90) * 100)) : 0) + '%');
    });
    const ms = $('micState');
    ms.textContent = !s ? '' : s.audio === 'fault' ? t('micFaultShort') : s.audio === 'recording' ? t('recording') : live ? t('micOn') : t('micStopped');
    ms.style.color = !s ? '' : s.audio === 'fault' ? 'var(--bad)' : live ? 'var(--ok)' : 'var(--muted)';
  }

  /* ---------- render ---------- */
  function renderValues(a) {
    for (const key in META) {
      countTo(key, a ? a[key] : null);
      const p = pill(key, a), el = $('p_' + key), card = document.querySelector('.card[data-key="' + key + '"]');
      el.textContent = p ? t(p[1]) : ''; el.dataset.level = p ? p[0] : 'off';
      card.dataset.level = p ? p[0] : 'off';
    }
  }
  function render() {
    renderValues(sensorSample());
    renderSparks(); renderChart(); renderInsect(); renderBanner(); updateClock(); renderStatus();
    if (noticeKey) $('notice').textContent = t(noticeKey, noticeVars);
  }
  function updateClock() { $('clock').textContent = hhmm(Date.now()); }

  /* ---------- settings sheet ---------- */
  function openSettings() { $('settings').hidden = false; $('sheetBackdrop').hidden = false; }
  function closeSettings() { $('settings').hidden = true; if ($('picker').hidden) $('sheetBackdrop').hidden = true; }
  document.querySelectorAll('[data-setting]').forEach((group) => {
    group.addEventListener('click', (e) => {
      const b = e.target.closest('button'); if (!b) return;
      settings[group.dataset.setting] = b.dataset.v; saveSettings(); applySettings();
    });
  });

  /* ---------- wiring ---------- */
  document.querySelectorAll('.card').forEach((card) => card.addEventListener('click', () => {
    state.selected = card.dataset.key;
    document.querySelectorAll('.card').forEach((c) => c.classList.toggle('selected', c === card));
    renderChart();
  }));
  document.querySelectorAll('.tab').forEach((tab) => tab.addEventListener('click', () => {
    state.selected = tab.dataset.key;
    document.querySelectorAll('.card').forEach((c) => c.classList.toggle('selected', c.dataset.key === state.selected));
    renderChart();
  }));
  $('range').addEventListener('change', renderChart);
  $('connect').addEventListener('click', connect);
  $('btnSensor').addEventListener('click', () => boardButton('sensor'));
  $('btnSound').addEventListener('click', () => boardButton('sound'));
  $('closePicker').addEventListener('click', closePicker);
  $('pickerRescan').addEventListener('click', () => { if (pickerBoard) openPicker(pickerBoard); });
  $('disconnect').addEventListener('click', disconnect);
  $('demo').addEventListener('click', startDemo);
  $('export').addEventListener('click', exportCsv);
  $('speak').addEventListener('click', toggleSpeech);
  $('openSettings').addEventListener('click', openSettings);
  $('closeSettings').addEventListener('click', closeSettings);
  $('sheetBackdrop').addEventListener('click', () => { closeSettings(); closePicker(); });
  document.addEventListener('visibilitychange', () => document.body.classList.toggle('paused', document.hidden));   // saves battery
  window.addEventListener('beforeunload', (e) => { if (state.history.length && mode() === 'live') { e.preventDefault(); e.returnValue = ''; } });
  setInterval(() => { updateClock(); renderStatus(); renderBanner(); renderLinks(); }, 1000);

  $('version').textContent = 'Plant Monitor 2.6';
  statusReady = true;
  applySettings();
  const problem = bluetoothProblem();
  if (problem) setNotice(problem);
  renderLinks();

  // exposed for testing only
  window.__plantDashboard = { state, links, settings, sensorSample, soundSample, mode, applySettings };
})();
