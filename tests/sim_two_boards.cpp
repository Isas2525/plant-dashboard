#include "Arduino.h"
#include "SPI.h"
#include "Wire.h"
#include "XPT2046_Touchscreen.h"
#include "RTC.h"
uint32_t g_millis = 0; int g_pin[64]; int g_analog = 410; bool g_touch = false; TS_Point g_touchPoint;
bool g_sdPresent = true; int g_audioReads = 0; bool notifyOn = false;
int g_missing = 0;
#define UI_MISSING_GLYPH() (g_missing++)
int g_overflow = 0;
#define UI_TEXT_OVERFLOW(s) (g_overflow++, printf("   TEXT TOO WIDE: %s\n", (s)))
HardwareSerial Serial; SimILI9488 g_lcd; SPIClass SPI; TwoWire Wire; RTCClass RTC;
int g_i2cFailNext = 0; uint16_t g_scdCo2 = 0x0320, g_scdT = 0x6666, g_scdRh = 0x5000; bool g_scdDataReady = false; int g_busClears = 0; bool g_scdMeasuring = false; uint32_t g_scdStartedAt = 0;
int g_audioModeErr = 0; uint32_t g_audioFifo = 0;
std::vector<int16_t> g_audioData; size_t g_audioPos = 0; uint32_t g_audioT0 = 0; int g_audioStarts = 0;
int g_bleFailNext = 0, g_bleBeginCalls = 0, g_bleBeganWhileScdMeasuring = 0;
#ifndef SKETCH
#define SKETCH "../v16/src/main.ino"
#endif
#include SKETCH

static void dump(const char* name) {
  int W = g_lcd.W(), H = g_lcd.H();
  FILE* f = fopen(name, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H);
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    uint32_t c = g_lcd.fb[y * 480 + x];
    unsigned char px[3] = {(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c};
    fwrite(px, 1, 3, f);
  }
  fclose(f);
}
static int g_totalErrors = 0;
static void report(const char* what) {
  printf("%-38s bytes=%-8llu pixels=%-7llu errors=%zu missing=%d\n", what, (unsigned long long)g_lcd.bytes,
         (unsigned long long)g_lcd.pixels, g_lcd.errors.size(), g_missing);
  for (auto& e : g_lcd.errors) printf("   ERROR: %s\n", e.c_str());
  g_totalErrors += (int)g_lcd.errors.size() + g_missing;
  g_lcd.errors.clear(); g_lcd.bytes = 0; g_lcd.pixels = 0; g_missing = 0;
}
static void healthy() {
  readings = {405, 38.6f, true, 26.8f, 32.3f, 772};
  scdState = SCD_RUNNING; scdLastData = millis(); sdReady = true; recordStarted = true; strcpy(logName, "log1.csv");
  rtcClockOk = true; rtcUsingBoard = false; notifyOn = true;
}
static std::string fn(const char* base, const char* sfx) { return std::string("out_") + base + "_" + sfx + ".ppm"; }


#if HAS_SOUND
static void soundHomeStates(const char* sfx) {
  char t[64];
  struct St { const char* name; bool running, armed, pending; int label; int maybe; int buzz; bool fault; } sts[] = {
    {"boot",     false, false, false, -1, 0, 0, false}, {"starting", false, true, true, -1, 0, 0, false},
    {"warming",  true,  true,  false, -1, 0, 0, false}, {"quiet",    true, true, false, 0, 0, 0, false},
    {"cricket",  true,  true,  false, 1, 0, 0, false},  {"tsuku",    true, true, false, 9, 0, 0, false},
    {"maybe",    true,  true,  false, 0, 3, 0, false},  {"talking",  true, true, false, 20, 0, 0, false},
    {"mosquito", true,  true,  false, 0, 0, 1, false},  {"fault",    false, true, false, -1, 0, 0, true}};
  for (auto& x : sts) {
    soundRunning = x.running; soundArmed = x.armed; soundStartPending = x.pending; soundRetryAt = 0; soundFault = x.fault;
    insectLabel = x.label; insectConf = 0.87f; insectMaybeN = x.maybe; insectMaybe[0] = 9; insectMaybe[1] = 15; insectMaybe[2] = 5;
    buzzLabel = x.buzz; for (int k = 0; k < IM_NCLASS; k++) insectAvg[k] = k == 0 ? 0.3f : 0.01f;
    soundLastData = millis(); soundDb[0] = -30; soundDb[1] = -45; soundDb[2] = -60; soundDb[3] = -20;
    if (x.fault) soundStatus = "Audio read error 7"; else soundStatus = "Starting microphone...";
    healthy(); showHome();
    snprintf(t, sizeof t, "sound home %s [%s]", x.name, sfx); report(t);
    char f[64]; snprintf(f, sizeof f, "sound_home_%s", x.name); dump(fn(f, sfx).c_str());
  }
  // live meter update draws only the change
  soundRunning = true; soundFault = false; insectLabel = 1; insectMaybeN = 0; buzzLabel = 0; showHome();
  g_lcd.bytes = 0; drawHomeBar(false); drawSoundHomeMics(false);
  printf("   sound home redraw with nothing changed: %llu bytes (expect 0)\n", (unsigned long long)g_lcd.bytes);
  soundDb[1] = -10; drawSoundHomeMics(false); printf("   one meter changed: %llu bytes\n", (unsigned long long)g_lcd.bytes);
  report("sound home live");
  soundRunning = false; soundArmed = false; insectLabel = -1; buzzLabel = 0;
}
#endif
#if HAS_SENSORS
static void sensorBarStates(const char* sfx) {
  char t[64];
  healthy();
  for (int c : {650, 1000, 1500, 2600}) { readings.co2 = c; showHome(); }
  readings.co2 = 1500; showHome(); snprintf(t, sizeof t, "air bar poor [%s]", sfx); report(t); dump(fn("home_air_poor", sfx).c_str());
  scdState = SCD_ABSENT; readings.scdHasData = false; drawHomeBar(false); snprintf(t, sizeof t, "air bar no sensor [%s]", sfx); report(t);
  dump(fn("home_air_none", sfx).c_str());
  healthy();
}
#endif
static void testTelemetry(const char* what) {
  snapshotBluetooth();
  bool lenOk = true, roleOk = false, endOk = !strncmp(telemetryLines[telemetryRowCount - 1], "audio=", 6);
  printf("BT snapshot (%s): %d lines:", what, telemetryRowCount);
  for (int r = 0; r < telemetryRowCount; r++) {
    std::string l = telemetryLines[r]; if (l.size() > 20) lenOk = false;
    if (l == (HAS_SOUND ? "role=sound\n" : "role=sensor\n")) roleOk = true;
    l.pop_back(); printf(" [%s]", l.c_str());
  }
  printf("\n   lines <= 20 bytes %s, role line %s, audio= last %s\n", lenOk ? "yes (ok)" : "NO", roleOk ? "yes (ok)" : "NO", endOk ? "yes (ok)" : "NO");
}
static void screens(const char* sfx) {
  char t[64];
  drawBootScreen();
  drawBootStatus(TR("Touch: OK", "タッチ: OK"), 0);
  drawBootStatus(TR("SCD40: not found, retrying", "SCD40: 未検出（10秒ごとに再試行）"), 1);
  sdError = "log.csv-log9.csv all old format";
  drawBootStatus(String("SD: ") + sdErrorShown(), 2);
  drawBootStatus(TR("RTC: board clock", "RTC: 内蔵時計"), 3);
  snprintf(t, sizeof t, "boot [%s]", sfx); report(t); dump(fn("boot", sfx).c_str());

#if HAS_SENSORS
  healthy(); showHome(); snprintf(t, sizeof t, "home healthy [%s]", sfx); report(t); dump(fn("home", sfx).c_str());
  sdReady = false; scdState = SCD_ABSENT; readings.scdHasData = false; rtcUsingBoard = true; notifyOn = false;
  refreshScreenValues(); snprintf(t, sizeof t, "home problems [%s]", sfx); report(t); dump(fn("home_problems", sfx).c_str());
  drawStatusRow(false); printf("   bytes when nothing changed: %llu\n", (unsigned long long)g_lcd.bytes); report("chips no-change");

  // every chip value, to catch overflow / missing glyphs
  scdState = SCD_STOPPING; drawStatusRow(false); scdState = SCD_RUNNING; readings.scdHasData = true; scdLastData = 0; g_millis += 60000;
  drawStatusRow(false); sdReady = true; recordStarted = false; rtcClockOk = false; drawStatusRow(false);
  snprintf(t, sizeof t, "chip variants [%s]", sfx); report(t); dump(fn("home_chips2", sfx).c_str());

  healthy();
  showDetail(SENSOR_CO2); snprintf(t, sizeof t, "detail CO2 [%s]", sfx); report(t); dump(fn("detail_co2", sfx).c_str());
  showDetail(SENSOR_TEMP); snprintf(t, sizeof t, "detail temp [%s]", sfx); report(t); dump(fn("detail_temp", sfx).c_str());
  showDetail(SENSOR_SOIL); snprintf(t, sizeof t, "detail soil [%s]", sfx); report(t); dump(fn("detail_soil", sfx).c_str());
  // all status texts
  for (int c : {700, 1000, 1500, 2500}) { readings.co2 = c; detailSensor = SENSOR_CO2; uint16_t col; statusText(SENSOR_CO2, col); }
  readings.co2 = 1500; showDetail(SENSOR_CO2); snprintf(t, sizeof t, "detail CO2 high [%s]", sfx); report(t); dump(fn("detail_co2_high", sfx).c_str());
  readings.tempC = 31; showDetail(SENSOR_TEMP); readings.humidity = 80; showDetail(SENSOR_HUM);
  snprintf(t, sizeof t, "detail humid [%s]", sfx); report(t); dump(fn("detail_hum", sfx).c_str());

#else
  soundHomeStates(sfx);
#endif
#if HAS_SOUND
  soundRunning = true; soundStatus = "Listening to four analog mics";
  soundDb[0] = -30; soundDb[1] = -45; soundDb[2] = -60; soundDb[3] = -20; soundClipUntil[3] = millis() + 5000;
  soundLastData = millis(); g_audioReads = 0; showSound();
  printf("   audio drained %d times during the SOUND redraw\n", g_audioReads);
  snprintf(t, sizeof t, "sound [%s]", sfx); report(t); dump(fn("sound", sfx).c_str());
  soundRecording = true; soundBytes = SOUND_BYTES_PER_SECOND * 7; strcpy(soundName, "BG004.WAV"); soundStatus = "Recording: BG004.WAV";
  soundLabel = 1; g_millis += 300; soundLastData = millis(); drawSoundLive(false);
  snprintf(t, sizeof t, "sound recording [%s]", sfx); report(t); dump(fn("sound_rec", sfx).c_str());
  // every status string the audio code can produce
  const char* st[] = {"Tap SOUND to enable mic", "WAV finalize failed", "PARTIAL: BG004.WAV", "Saved: BG004.WAV",
    "Audio begin error -3", "Mic mode error 2", "SRC DSP error 5", "Mic start error 1", "Audio read error 7",
    "Listening to four analog mics", "Audio attention code 4", "Invalid PCM frame", "SD write failed / partial WAV",
    "No audio frames: tap RETRY", "Starting microphone...", "No SD: insert card and reset", "Label file slots full",
    "Cannot create WAV", "Cannot write WAV header", "Recording: SP012.WAV"};
  int untranslated = 0;
  for (const char* s : st) {
    soundStatus = s; String shown = soundStatusShown();
    if (uiLang == LANG_JA && uiIsAscii(shown.c_str())) { printf("   untranslated: %s\n", s); untranslated++; }
    drawSoundLive(true);
  }
  soundRecording = false; soundRunning = false; soundStatus = "No audio frames: tap RETRY"; drawSoundLive(true);
  printf("   sound statuses checked: %zu, untranslated: %d\n", sizeof st / sizeof *st, untranslated);
  snprintf(t, sizeof t, "sound statuses [%s]", sfx); report(t); dump(fn("sound_err", sfx).c_str());
  soundLabel = 0;
#endif
}


#if HAS_SENSORS
// ---- SCD40 robustness: drive the real state machine with a fake sensor ----
struct ScdRun { int dashMs = 0, lostEvents = 0, reads = 0, staleMs = 0, recoverMs = -1; };
static ScdRun runScd(uint32_t ms, int failAtMs = -1, int failCount = 0, uint32_t failHoldMs = 0, int resetAtMs = -1) {
  ScdRun r; bool wasAbsent = scdState == SCD_ABSENT; uint32_t t0 = g_millis;
  uint32_t lastData = scdLastData;
  for (uint32_t t = 0; t < ms; t += 20) {
    g_millis += 20;
    { static uint32_t startSeen = 0xFFFFFFFF, nextDue = 0;
      if (g_scdMeasuring) {
        if (g_scdStartedAt != startSeen) { startSeen = g_scdStartedAt; nextDue = g_scdStartedAt + 5000; }
        if (g_millis >= nextDue) { g_scdDataReady = true; nextDue += 5000; }
      } }
    if (resetAtMs >= 0 && (int)t == resetAtMs) { g_scdMeasuring = false; g_scdDataReady = false; }   // power dip: sensor restarts idle
    if (failAtMs >= 0 && (int)t == failAtMs) g_i2cFailNext = failCount;
    if (failHoldMs && t >= (uint32_t)failAtMs && t < (uint32_t)failAtMs + failHoldMs) g_i2cFailNext = 1000;
    if (failHoldMs && t == (uint32_t)failAtMs + failHoldMs) g_i2cFailNext = 0;
    updateScd40();
    if (scdState == SCD_ABSENT && !wasAbsent) r.lostEvents++;
    wasAbsent = scdState == SCD_ABSENT;
    if (scdLastData != lastData) { r.reads++; lastData = scdLastData; }
    if (valueText(SENSOR_CO2) == "--") r.dashMs += 20;
    if (!scdFresh()) r.staleMs += 20;
    if (resetAtMs >= 0 && (int)t > resetAtMs && r.recoverMs < 0 && scdLastData > g_millis - 20) r.recoverMs = (int)t - resetAtMs;
  }
  (void)t0; return r;
}
static void testScd() {
  printf("SCD40 tests (fake sensor, real state machine):\n");
  // bring the sensor up through normal detection
  scdMarkLost("test start"); g_i2cFailNext = 0;
  runScd(9000);
  printf("   detection: state %s, has data %s\n", scdState == SCD_RUNNING ? "RUNNING (ok)" : "WRONG", readings.scdHasData ? "yes (ok)" : "NO");
  ScdRun a = runScd(60000);
  printf("   60 s normal:            reads %2d, '--' %5d ms, stale %5d ms, restarts %d\n", a.reads, a.dashMs, a.staleMs, a.lostEvents);
  ScdRun b = runScd(30000, 2000, 6);
  printf("   short glitch (6 NACKs): reads %2d, '--' %5d ms, stale %5d ms, restarts %d\n", b.reads, b.dashMs, b.staleMs, b.lostEvents);
  ScdRun c = runScd(40000, 1000, 0, 8000);
  printf("   8 s bus glitch:         reads %2d, '--' %5d ms, stale %5d ms, restarts %d\n", c.reads, c.dashMs, c.staleMs, c.lostEvents);
  ScdRun d = runScd(90000, 1000, 0, 70000);
  printf("   sensor gone 70 s:       reads %2d, '--' %5d ms, stale %5d ms, restarts %d  (expected: 1 restart, then back)\n", d.reads, d.dashMs, d.staleMs, d.lostEvents);
  ScdRun e = runScd(90000, -1, 0, 0, 3000);
  printf("   sensor restarts itself: back after %5d ms, '--' %5d ms, full re-detects %d\n", e.recoverMs, e.dashMs, e.lostEvents);
  printf("   after that: state %s\n", scdState == SCD_RUNNING && readings.scdHasData ? "RUNNING with data (ok)" : "WRONG");
}
static void testScdAbsent() {
  printf("SCD40 absent (sensor not answering at all):\n");
  i2cScanDone = false;
  scdMarkLost("test"); g_i2cFailNext = 100000;
  runScd(12000);
  printf("   state %s, last I2C result %d\n", scdState == SCD_ABSENT ? "ABSENT (ok)" : "WRONG", i2cLastResult);
  g_i2cFailNext = 0; runScd(16000);
  printf("   sensor back -> state %s\n", scdState == SCD_RUNNING && readings.scdHasData ? "RUNNING with data (ok)" : "WRONG");
}
#endif
#if HAS_SOUND
static void testLabels() {
  printf("Recorder labels:\n");
  healthy(); soundRunning = true; soundRecording = false; soundStatus = "Listening to four analog mics";
  for (int lang = 0; lang < 2; lang++) {
    uiLang = lang ? LANG_JA : LANG_EN; soundLabel = 0; showSound();
    for (int k = 0; k < SOUND_LABEL_COUNT + 1; k++) {
      if (k == SOUND_LABEL_COUNT) { printf("   wraps back to label %d (%s)\n", soundLabel, soundLabel == 0 ? "ok" : "WRONG"); break; }
      sdReady = true; soundStartFile();
      String row = String(TR("Tag: ", "ラベル: ")) + TR(soundLabels[soundLabel], soundLabelsJa[soundLabel]) + "  12" + TR("/20s", "/20秒");
      printf("   %-14s file %-10s row width %3d px (max %d)\n", TR(soundLabels[soundLabel], soundLabelsJa[soundLabel]), soundName,
             uiTextWidth(row.c_str(), 3), SOUND_ROW_WIDE_W);
      if (soundRecording) { soundFinish(false); }
      char fn[40]; snprintf(fn, sizeof fn, "out_label_%s_%d.ppm", lang ? "ja" : "en", k); drawSoundLive(true); dump(fn);
      handleTap(SOUND_BTN_LEFT_X + 20, SOUND_BTN_Y + 20);
    }
  }
  handleTap(30, 20);
}
static void testMicMemory() {
  printf("Mic out-of-memory test:\n");
  healthy();
  g_audioModeErr = 6; soundRunning = false; uiLang = LANG_JA; showSound(); serviceSound();
  printf("   status: \"%s\" / shown: \"%s\", running %s\n", soundStatus.c_str(), soundStatusShown().c_str(), soundRunning ? "YES" : "no (ok)");
  drawSoundLive(true); dump("out_mic_nomem_ja.ppm");
  g_audioModeErr = 0; handleTap(SOUND_BTN_RIGHT_X + 20, SOUND_BTN_Y + 20); serviceSound();
  printf("   recorder FIFO requested: %u KB\n", g_audioFifo / 1024);
  printf("   after RETRY: running %s, status \"%s\"\n", soundRunning ? "yes (ok)" : "NO", soundStatus.c_str());
  handleTap(30, 20);
}

static std::vector<int16_t> loadWav4(const char* path) {
  std::vector<int16_t> v; FILE* f = fopen(path, "rb"); if (!f) { printf("   cannot open %s\n", path); return v; }
  std::vector<uint8_t> d; uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + n); fclose(f);
  size_t p = 12; while (p + 8 <= d.size()) { uint32_t len; memcpy(&len, &d[p + 4], 4);
    if (!memcmp(&d[p], "data", 4)) { v.resize(len / 2); memcpy(v.data(), &d[p + 8], len); break; } p += 8 + len + (len & 1); }
  return v;
}
static void testInsect() {
  printf("Always-on insect detection (real recordings through the whole sketch):\n");
  const char* D = "/home/claude/edgeai/rec/ot_upload/";
  struct Part { const char* file; const char* expect; } parts[] = {{"HA011", "Bee/Hornet"}, {"BG007", "Background"}, {"KO002", "Cricket"}, {"OT009", "!insect"}, {"AO004", "Tree cricket"}};
  g_audioData.clear(); std::vector<uint32_t> bounds;
  for (auto& p : parts) { auto v = loadWav4((std::string(D) + p.file + ".WAV").c_str()); g_audioData.insert(g_audioData.end(), v.begin(), v.end()); bounds.push_back(g_audioData.size() / 4 / 48); }
  healthy(); uiLang = LANG_JA; showHome();
  soundShutdown(); soundArmed = false; soundRetryAt = 0; soundFails = 0; g_fileText.clear(); insectReset(); insectLogged = -2;
  telemetryReady = true;                                     // Bluetooth up -> mic should arm itself
  int starts0 = g_audioStarts; uint32_t t0 = g_millis + 20; int last = -9; int partIdx = 0;
  std::string seenAt[5]; bool seenNotInsect[5] = {};
  for (int i = 0; i < 5 * 1000 + 200; i++) {
    g_millis += 20; loop();
    if (i == 5) printf("   armed %s, mic running %s (starts %d)\n", soundArmed ? "yes (ok)" : "NO", soundRunning ? "yes (ok)" : "NO", g_audioStarts - starts0);
    uint32_t ms = g_millis - g_audioT0;
    while (partIdx < 4 && ms >= bounds[partIdx]) partIdx++;
    if (insectLabel != last) {
      printf("   t=%5.2f s  [%s playing] -> %s %d%%\n", ms / 1000.0, parts[partIdx].file, insectLabel < 0 ? "(warming up)" : insectNames[insectLabel], (int)(insectConf * 100 + 0.5f));
      last = insectLabel;
    }
    // what is shown ~12 s into each 19.8 s part
    if (insectLabel >= 0 && partIdx < 5 && seenAt[partIdx].empty() && ms > (partIdx ? bounds[partIdx - 1] : 0) + 12000) {
      seenAt[partIdx] = insectNames[insectLabel]; seenNotInsect[partIdx] = !insectIsInsect(insectLabel);
      if (partIdx == 0) { drawHomeBar(true); dump("out_home_insect_ja.ppm"); }
      if (partIdx == 2) { uiLang = LANG_EN; showHome(); dump("out_home_insect_en.ppm"); uiLang = LANG_JA; showHome(); }
      if (partIdx == 4) { showSound(); dump("out_sound_insect_ja.ppm"); handleTap(30, 20); }
    }
  }
  int ok = 0;
  for (int k = 0; k < 5; k++) { bool good = !strcmp(parts[k].expect, "!insect") ? !seenAt[k].empty() && seenNotInsect[k] : seenAt[k] == parts[k].expect; ok += good;
    printf("   %s: shown \"%s\" 12 s in, expected \"%s\" %s\n", parts[k].file, seenAt[k].c_str(), parts[k].expect, good ? "(ok)" : "(WRONG)"); }
  printf("   %d/5 parts correct, CNN runs %u (expect ~%u)\n", ok, insectRuns, (unsigned)(g_audioData.size() / 4 / 48000.0 / 0.48));
  // SD log
  int lines = 0; for (char c : g_fileText) lines += c == '\n';
  printf("   sounds3.csv: %d lines; first lines:\n", lines);
  { size_t p = 0; for (int k = 0; k < 6 && p < g_fileText.size(); k++) { size_t e = g_fileText.find('\n', p); printf("      %s\n", g_fileText.substr(p, e - p).c_str()); p = e + 1; } }
  // leaving the SOUND screen keeps the mic on
  showSound(); handleTap(30, 20);
  printf("   after SOUND -> BACK: mic running %s\n", soundRunning ? "yes (ok)" : "NO (bad)");
  // buffer-overflow warnings (what the real board reported: "attention code 1")
  { int s0 = g_audioStarts; uint32_t ov0 = soundOverflows; int lbl0 = insectLabel;
    ErrorAttentionParam w{}; w.error_code = AS_ATTENTION_CODE_WARNING; w.error_att_sub_code = 6;
    for (int i = 0; i < 300; i++) { if (i % 25 == 0) soundAttention(&w); g_millis += 20; loop(); }
    printf("   12 overflow warnings in 6 s: mic running %s, restarts %d (expect 0), counted %u, still classifying %s\n",
           soundRunning ? "yes (ok)" : "NO (bad)", g_audioStarts - s0, (unsigned)(soundOverflows - ov0), insectLabel >= 0 ? "yes (ok)" : "NO"); (void)lbl0; }
  // a recording with a dropped chunk is marked
  { soundStartFile(); ErrorAttentionParam w{}; w.error_code = AS_ATTENTION_CODE_WARNING; w.error_att_sub_code = 6;
    for (int i = 0; i < 50; i++) { if (i == 10) soundAttention(&w); g_millis += 20; loop(); }
    soundFinish(false); printf("   recording with 1 overflow -> status \"%s\" %s, JA \"%s\"\n", soundStatus.c_str(), soundStatus.startsWith("Saved with gaps") ? "(ok)" : "(WRONG)", soundStatusShown().c_str());
    showSound(); drawSoundLive(true); dump("out_sound_gaps_ja.ppm"); handleTap(30, 20); }
  // long stall (e.g. SD card busy 1.5 s): one CNN per read call, mic buffer emptied first
  { uint32_t r0 = insectRuns; g_millis += 1500; insectDeferred = 0; serviceSound();
    uint32_t inOne = insectRuns - r0;
    for (int i = 0; i < 100; i++) { g_millis += 20; loop(); }
    printf("   after a 1.5 s stall: CNN runs in that one call %u (expect <= 1), deferred %u, classifying again %s\n",
           (unsigned)inOne, (unsigned)insectDeferred, insectRuns - r0 > 2 ? "yes (ok)" : "NO"); }
  // real audio ERROR -> automatic restart
  int s0 = g_audioStarts; { ErrorAttentionParam e{}; e.error_code = AS_ATTENTION_CODE_ERROR; e.error_att_sub_code = 3; e.line_number = 123; soundAttention(&e); }
  for (int i = 0; i < 400; i++) { g_millis += 20; loop(); }
  printf("   after an audio error: restarted %d time(s), running %s\n", g_audioStarts - s0, soundRunning ? "yes (ok)" : "NO (bad)");
  // repeated failure: gives up after 5 tries
  g_audioModeErr = 6; soundFault = true; int s1 = g_audioStarts;
  for (int i = 0; i < 3000; i++) { g_millis += 20; loop(); }
  printf("   mic failing every time: retries stop, running %s, retry pending %s, status \"%s\"\n", soundRunning ? "YES" : "no (ok)", soundRetryAt ? "YES" : "no (ok)", soundStatus.c_str());
  showHome(); dump("out_home_micfail_ja.ppm");
  g_audioModeErr = 0; g_audioData.clear(); soundShutdown(); soundArmed = false;
  // Every home-bar state in both languages must stay at size 3 (big text)
  int small = 0; soundArmed = true;
  for (int lang = 0; lang < 2; lang++) { uiLang = lang ? LANG_JA : LANG_EN;
    const int room = SH_PANEL_W - 16;
    for (int st = -3; st < IM_NCLASS; st++) {
      soundRunning = st >= -1; soundStartPending = st == -3; soundRetryAt = 0; insectLabel = st < -1 ? -1 : st; insectConf = 1.0f;
      String t; uint16_t c; insectText(t, c, false); if (t.startsWith("音: ")) t = t.substring(strlen("音: ")); drawHomeBar(true);
      if (st == 18) dump(lang ? "out_home_talk_ja.ppm" : "out_home_talk_en.ppm");
      if (st == 9) dump(lang ? "out_home_tk_ja.ppm" : "out_home_tk_en.ppm");
      uint8_t sz = uiFitSize(t.c_str(), 4, room); if (sz < 3) small++;
      printf("   [%s] %-26s %3d px of %d  size %d%s\n", lang ? "ja" : "en", t.c_str(), uiTextWidth(t.c_str(), 4), room, sz, sz < 3 ? "  (SHRUNK)" : "");
    } }
  printf("   home bar states shrunk below size 3: %d (expect 0)\n", small);
  // "Maybe" lists (longest names): must stay readable (size >= 2) on the home bar
  { int bad = 0; const uint8_t sets[3][3] = {{9, 12, 2}, {1, 2, 5}, {13, 14, 3}};
    for (int lang = 0; lang < 2; lang++) { uiLang = lang ? LANG_JA : LANG_EN;
      const int room = SH_PANEL_W - 16;
      for (int k = 0; k < 3; k++) for (int n = 2; n <= 3; n++) {
        soundRunning = true; insectLabel = 0; insectMaybeN = n; for (int i = 0; i < n; i++) insectMaybe[i] = sets[k][i];
        String t; uint16_t c; insectText(t, c, false, SH_PANEL_W - 24); if (t.startsWith("音: ")) t = t.substring(strlen("音: ")); drawHomeBar(true);
        if (k == 0 && n == 3) dump(lang ? "out_home_maybe_ja.ppm" : "out_home_maybe_en.ppm");
        uint8_t sz = uiFitSize(t.c_str(), 4, room); if (sz < 2 || uiTextWidth(t.c_str(), sz) > room) bad++;
        printf("   [%s] maybe %-40s size %d%s\n", lang ? "ja" : "en", t.c_str(), sz, (sz < 2 || uiTextWidth(t.c_str(), sz) > room) ? "  (TOO LONG)" : "");
      } }
    insectMaybeN = 0;
    printf("   maybe lists too long for the home bar: %d (expect 0)\n", bad); }
  soundRunning = false; soundArmed = false; insectLabel = -1;
}
#endif
int main() {
  for (int i = 0; i < 64; i++) g_pin[i] = 1;
  g_millis = 1000;
  printf("ROLE: %s\n", HAS_SOUND ? "SOUND board" : "SENSOR board");
#if HAS_SENSORS
  g_scdMeasuring = true; g_scdStartedAt = 0;      // after a reset the SCD40 is still measuring
#endif
  g_bleFailNext = 2;                              // BLE module times out twice
  setup();
  printf("BT at boot: %d attempt(s), ready %s, started while SCD40 measuring: %d time(s)\n",
         g_bleBeginCalls, telemetryReady ? "yes" : "no (retrying)", g_bleBeganWhileScdMeasuring);
  printf("   language at boot: %s, screen %s\n", uiLang == LANG_JA ? "Japanese (ok)" : "WRONG", currentScreen == SCREEN_HOME ? "HOME (ok)" : "WRONG");
  report("setup (boot + home)"); dump(HAS_SOUND ? "out_after_setup_sound.ppm" : "out_after_setup_sensor.ppm");
#if HAS_SENSORS
  healthy();
  for (int i = 0; i < 300; i++) {
    g_millis += 5000; scdLastData = millis();
    readings.co2 = (uint16_t)(700 + 250 * sin(i / 25.0) + (i % 7) * 4);
    readings.tempC = 24 + 2 * sin(i / 40.0); readings.humidity = 40 + 8 * cos(i / 30.0);
    readings.soilPct = 60 - i * 0.05f;
    recordSample();
  }
#endif
  { // Bluetooth retries in loop()
    healthy(); uint32_t t0 = g_millis; int dash = 0; bool dataAfter = false;
    for (int i = 0; i < 1500 && !telemetryReady; i++) { g_millis += 20;
      { static uint32_t ss = 0xFFFFFFFF, nd = 0; if (g_scdMeasuring) { if (g_scdStartedAt != ss) { ss = g_scdStartedAt; nd = ss + 5000; } if (g_millis >= nd) { g_scdDataReady = true; nd += 5000; } } }
      loop(); if (HAS_SENSORS && valueText(SENSOR_CO2) == "--") dash += 20; }
    printf("BT retry: ready %s after %u ms, attempts %d, began while SCD40 measuring %d, '--' %d ms\n",
           telemetryReady ? "yes (ok)" : "NO", (unsigned)(g_millis - t0), telemetryAttempts, g_bleBeganWhileScdMeasuring, dash);
#if HAS_SENSORS
    for (int i = 0; i < 400; i++) { g_millis += 20;
      { static uint32_t ss = 0xFFFFFFFF, nd = 0; if (g_scdMeasuring) { if (g_scdStartedAt != ss) { ss = g_scdStartedAt; nd = ss + 5000; } if (g_millis >= nd) { g_scdDataReady = true; nd += 5000; } } }
      uint32_t before = scdLastData; loop(); if (scdLastData != before) dataAfter = true; }
    printf("   SCD40 after the retry: measuring %s, new data %s\n", g_scdMeasuring ? "yes (ok)" : "NO", dataAfter ? "yes (ok)" : "NO");
#else
    (void)dataAfter;
    printf("   sound board never touched the SCD40: begin calls while measuring %d (expect 0)\n", g_bleBeganWhileScdMeasuring);
#endif
    telemetryReady = false; telemetryAttempts = 1; telemetryRetryAt = 0; g_bleFailNext = 100;
#if HAS_SOUND
    soundShutdown(); soundArmed = true;   // mic off for this part
#endif
    for (int i = 0; i < 2000; i++) { g_millis += 20; loop();
#if HAS_SOUND
      soundShutdown(); soundStartPending = false;
#endif
    }
    printf("   permanent failure: attempts %d (expect 6), ready %s\n", telemetryAttempts, telemetryReady ? "YES" : "no (ok)");
#if HAS_SOUND
    telemetryAttempts = 1; telemetryRetryAt = 0; g_bleFailNext = 0; int calls = g_bleBeginCalls;
    soundRunning = true; for (int i = 0; i < 400; i++) { g_millis += 20; retryBluetooth(); }
    printf("   while the mic runs: BT attempts made %d (expect 0)\n", g_bleBeginCalls - calls);
    soundRunning = false; for (int i = 0; i < 200; i++) { g_millis += 20; retryBluetooth(); }
    printf("   mic stopped: ready %s\n", telemetryReady ? "yes (ok)" : "NO");
    soundArmed = false;
#else
    telemetryAttempts = 1; telemetryRetryAt = 0; g_bleFailNext = 0;
    for (int i = 0; i < 400 && !telemetryReady; i++) { g_millis += 20; loop(); }
    printf("   after the failure clears: ready %s\n", telemetryReady ? "yes (ok)" : "NO");
#endif
  }
#if HAS_SENSORS
  testScd();
  testScdAbsent();
#endif
  { int x, y; g_touch = true; g_touchPoint.x = 8191; g_touchPoint.y = 8191; g_touchPoint.z = 500;
    bool ghost = readTouch(x, y);
    g_touchPoint.x = 2000; g_touchPoint.y = 1800; bool real = readTouch(x, y); g_touch = false;
    printf("Touch: ghost tap (raw 8191) %s, real tap (raw 2000,1800) %s -> x=%d y=%d\n", ghost ? "ACCEPTED (bad)" : "ignored (ok)", real ? "accepted (ok)" : "IGNORED (bad)", x, y); }
#if HAS_SOUND
  printf("FIFO sizing (largest free block -> buffer):\n");
  for (uint32_t kb : {400u, 184u, 150u, 100u, 80u, 72u, 60u, 30u})
    printf("   %3u KB free -> %3u KB%s\n", kb, soundFifoFor(kb * 1024) / 1024, soundFifoFor(kb * 1024) < SOUND_FIFO_MIN ? "  (too small: shows 'not enough memory')" : "");
  testLabels();
  testMicMemory();
  testInsect();
  { healthy(); soundRunning = true; soundArmed = true; soundLastData = millis(); insectLabel = 0; insectMaybeN = 3;
    insectMaybe[0] = 9; insectMaybe[1] = 15; insectMaybe[2] = 5; testTelemetry("sound, maybe-list");
    soundRunning = false; insectMaybeN = 0; testTelemetry("sound, mic off"); }
#else
  healthy(); testTelemetry("sensor, healthy");
  scdState = SCD_ABSENT; readings.scdHasData = false; sdReady = false; testTelemetry("sensor, no SCD40 / no SD"); healthy();
#endif
  report("tests");
  uiLang = LANG_JA; screens("ja");
  uiLang = LANG_EN; screens("en");
#if HAS_SENSORS
  uiLang = LANG_JA; sensorBarStates("ja"); uiLang = LANG_EN; sensorBarStates("en");
#endif

  // Globe and taps
  uiLang = LANG_JA; healthy(); showHome(); report("-");
  handleTap(GLOBE_CX, GLOBE_CY);
  printf("   globe on HOME   -> %s, screen %s\n", uiLang == LANG_EN ? "EN" : "JA", currentScreen == SCREEN_HOME ? "HOME (ok)" : "WRONG");
  report("globe toggle home"); dump(HAS_SOUND ? "out_toggle_home_sound_en.ppm" : "out_toggle_home_sensor_en.ppm");
  handleTap(GLOBE_CX, GLOBE_CY);
  printf("   globe again     -> %s\n", uiLang == LANG_JA ? "JA (ok)" : "WRONG");
  UiLang before = uiLang;
#if HAS_SENSORS
  int bx, by; buttonRect(SENSOR_HUM, bx, by); handleTap(bx + 50, by + 40);
  handleTap(GLOBE_X0 + 2, 36);
  printf("   globe on DETAIL -> %s, screen %s\n", uiLang == LANG_EN ? "EN" : "JA", currentScreen == SCREEN_DETAIL && detailSensor == SENSOR_HUM ? "DETAIL HUMID (ok)" : "WRONG");
  handleTap(30, 20); printf("   tap BACK        -> %s\n", currentScreen == SCREEN_HOME ? "HOME (ok)" : "WRONG");
  handleTap(240, HOME_SOUND_Y + 10); printf("   tap air bar     -> %s\n", currentScreen == SCREEN_HOME ? "stays HOME (ok)" : "WRONG");
  before = uiLang;
#else
  handleTap(240, SH_INSECT_Y + 40); printf("   tap result panel -> %s\n", currentScreen == SCREEN_HOME ? "stays HOME (ok)" : "WRONG");
  handleTap(240, HOME_SOUND_Y + 10); printf("   tap bottom bar  -> %s\n", currentScreen == SCREEN_SOUND ? "SOUND (ok)" : "WRONG");
  soundStartPending = false; soundRunning = true; soundRecording = true; soundBytes = 0;
  handleTap(GLOBE_X1 - 2, 10);
  printf("   globe on SOUND  -> %s, screen %s, still recording %s, mic restart requested %s\n",
         uiLang == LANG_JA ? "JA" : "EN", currentScreen == SCREEN_SOUND ? "SOUND (ok)" : "WRONG",
         soundRecording ? "yes (ok)" : "NO", soundStartPending ? "YES (bad)" : "no (ok)");
  soundRecording = false; soundRunning = false;
  before = uiLang;
  handleTap(30, 20); printf("   tap BACK        -> %s\n", currentScreen == SCREEN_HOME ? "HOME (ok)" : "WRONG");
#endif
  handleTap(GLOBE_X0 - 1, 16); handleTap(GLOBE_X1, 16);
  printf("   taps beside the globe -> %s\n", uiLang == before ? "no toggle (ok)" : "TOGGLED (bad)");
  handleTap(GLOBE_CX, HOME_TOP + 2);
  printf("   tap just below top bar -> %s\n", uiLang == before ? "no toggle (ok)" : "TOGGLED (bad)");
  report("taps");
  printf("TOTAL errors+missing glyphs: %d, text too wide: %d\n", g_totalErrors, g_overflow);
  return 0;
}
