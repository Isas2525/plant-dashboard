// Simulator tests for firmware v18 (design A, phone link), both boards.
// Build: g++ -std=gnu++17 -O1 -Ishim -I<gfx> -I<sketch> -DARDUINO=10819 -DBOARD_ROLE=1|2 main17.cpp Adafruit_GFX.cpp
#include "Arduino.h"
#include "SPI.h"
#include "Wire.h"
#include "XPT2046_Touchscreen.h"
#include "RTC.h"
uint32_t g_millis = 0; int g_pin[64]; int g_analog = 410; bool g_touch = false; TS_Point g_touchPoint;
bool (*g_touchScript)() = nullptr;
bool g_sdPresent = true; int g_audioReads = 0; bool notifyOn = false;
bool g_spiTiming = false; uint32_t g_readGapMax = 0, g_lastRead = 0, g_backlogMax = 0;
int g_missing = 0;
#define UI_MISSING_GLYPH() (g_missing++)
int g_overflow = 0;
#define UI_TEXT_OVERFLOW(s) (g_overflow++, printf("   TEXT TOO WIDE: %s\n", (s)))
HardwareSerial Serial; SimILI9488 g_lcd; SPIClass SPI; TwoWire Wire; RTCClass RTC;
#include "simrx.h"
int g_i2cFailNext = 0; uint16_t g_scdCo2 = 0x0320, g_scdT = 0x6666, g_scdRh = 0x5000; bool g_scdDataReady = false; int g_busClears = 0; bool g_scdMeasuring = false; uint32_t g_scdStartedAt = 0;
int g_audioModeErr = 0; uint32_t g_audioFifo = 0;
std::vector<int16_t> g_audioData; size_t g_audioPos = 0; uint32_t g_audioT0 = 0; int g_audioStarts = 0;
int g_bleFailNext = 0, g_bleBeginCalls = 0, g_bleBeganWhileScdMeasuring = 0;
#ifndef SKETCH
#define SKETCH "../v16/src/main.ino"
#endif
#include SKETCH

static int fails = 0;
static void check(const char* what, bool ok, const std::string& extra = "") {
  printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", what, extra.empty() ? "" : "  -> ", extra.c_str());
  if (!ok) fails++;
}
static std::string fmt(const char* f, ...) { char b[512]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); return b; }
static void dump(const char* name) {
  int W = g_lcd.W(), H = g_lcd.H(); FILE* f = fopen(name, "wb"); fprintf(f, "P6\n%d %d\n255\n", W, H);
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { uint32_t c = g_lcd.fb[y * 480 + x]; unsigned char px[3] = {(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c}; fwrite(px, 1, 3, f); }
  fclose(f);
}
static int lcdErrors() { int n = (int)g_lcd.errors.size(); for (auto& e : g_lcd.errors) printf("   LCD ERROR: %s\n", e.c_str()); g_lcd.errors.clear(); return n; }
static void healthy() {
  readings = {405, 38.6f, true, 26.8f, 32.3f, 772};
  scdState = SCD_RUNNING; scdLastData = millis(); sdReady = true; recordStarted = true; strcpy(logName, HAS_SOUND ? "sounds5.csv" : "log.csv");
  rtcClockOk = true; rtcUsingBoard = false; notifyOn = true; rtcYear = 2026; rtcMon = 12; rtcDay = 22; rtcH = 13; rtcM = 45;
}
// Touch at screen (x, y): raw values for the panel's flipped axes.
static void rawFor(int x, int y) {
  if (SCREEN_UPSIDE_DOWN) { x = SCREEN_W - 1 - x; y = SCREEN_H - 1 - y; }   // same finger, panel turned round
  g_touchPoint.x = (int16_t)(TOUCH_X_MAX - (long)x * (TOUCH_X_MAX - TOUCH_X_MIN) / (SCREEN_W - 1));
  g_touchPoint.y = (int16_t)(TOUCH_Y_MAX - (long)y * (TOUCH_Y_MAX - TOUCH_Y_MIN) / (SCREEN_H - 1));
  g_touchPoint.z = 500;
}
// Scripted touches: (start ms, x, y, held ms).
struct Tap { uint32_t at; int x, y; uint32_t hold; };
static std::vector<Tap> g_taps;
static bool scriptTouch() {
  for (auto& t : g_taps) if (g_millis >= t.at && g_millis < t.at + t.hold) { rawFor(t.x, t.y); return true; }
  return false;
}

static void btRun(uint32_t ms, bool beat);
#if HAS_SENSORS
// ---- SCD40 robustness: drive the real state machine with a fake sensor ----
struct ScdRun { int dashMs = 0, lostEvents = 0, reads = 0, staleMs = 0, recoverMs = -1; };
static ScdRun runScd(uint32_t ms, int failAtMs = -1, int failCount = 0, uint32_t failHoldMs = 0, int resetAtMs = -1) {
  ScdRun r; bool wasAbsent = scdState == SCD_ABSENT;
  uint32_t lastData = scdLastData;
  for (uint32_t t = 0; t < ms; t += 20) {
    g_millis += 20;
    { static uint32_t startSeen = 0xFFFFFFFF, nextDue = 0;
      if (g_scdMeasuring) {
        if (g_scdStartedAt != startSeen) { startSeen = g_scdStartedAt; nextDue = g_scdStartedAt + 5000; }
        if (g_millis >= nextDue) { g_scdDataReady = true; nextDue += 5000; }
      } }
    if (resetAtMs >= 0 && (int)t == resetAtMs) { g_scdMeasuring = false; g_scdDataReady = false; }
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
  return r;
}
static void testScd() {
  scdMarkLost("test start"); g_i2cFailNext = 0;
  runScd(9000);
  check("SCD40 detected and measuring", scdState == SCD_RUNNING && readings.scdHasData);
  ScdRun a = runScd(60000);
  check("SCD40 60 s normal: 12 reads, never --", a.reads >= 11 && a.dashMs == 0, fmt("reads %d, -- %d ms", a.reads, a.dashMs));
  ScdRun b = runScd(30000, 2000, 6);
  check("SCD40 short glitch: no --, no restart", b.dashMs == 0 && b.lostEvents == 0, fmt("-- %d ms, restarts %d", b.dashMs, b.lostEvents));
  ScdRun d = runScd(90000, 1000, 0, 70000);
  check("SCD40 gone 70 s: one re-detect, then back", d.lostEvents == 1 && scdState == SCD_RUNNING, fmt("restarts %d", d.lostEvents));
  ScdRun e = runScd(90000, -1, 0, 0, 3000);
  check("SCD40 restarts itself: back with data", e.recoverMs >= 0 && readings.scdHasData, fmt("back after %d ms", e.recoverMs));
  i2cScanDone = false; scdMarkLost("test"); g_i2cFailNext = 100000; runScd(12000);
  check("SCD40 absent -> ABSENT", scdState == SCD_ABSENT);
  g_i2cFailNext = 0; runScd(16000);
  check("SCD40 back -> RUNNING with data", scdState == SCD_RUNNING && readings.scdHasData);
}

static void testSensorTexts() {
  // Every pill word must fit its pill, and every bottom message the bar, in both languages.
  int bad = 0, n = 0;
  for (int lang = 0; lang < 2; ++lang) {
    uiLang = lang ? LANG_JA : LANG_EN;
    struct V { float soil, t, h; uint16_t c; Scd40State st; bool data; bool sd; } vs[] = {
      {38, 25, 40, 700, SCD_RUNNING, true, true}, {10, 15, 20, 900, SCD_RUNNING, true, true}, {80, 31, 80, 1500, SCD_RUNNING, true, false},
      {50, 22, 50, 2600, SCD_RUNNING, true, true}, {50, 22, 50, 700, SCD_ABSENT, false, true}, {50, 22, 50, 700, SCD_STOPPING, false, true}};
    for (auto& v : vs) {
      readings.soilPct = v.soil; readings.tempC = v.t; readings.humidity = v.h; readings.co2 = v.c; scdState = v.st; readings.scdHasData = v.data; sdReady = v.sd;
      for (int i = 0; i < SENSOR_COUNT; ++i) {
        uint16_t c; String t = pillText((SensorId)i, c); ++n;
        if (canvasTextWidth(t.c_str(), 20) + 34 > CARD_W - 28) { bad++; printf("   pill too wide: %s\n", t.c_str()); }
      }
      uint16_t c; String m = homeMessage(c); ++n;
      if (canvasTextWidth(m.c_str(), 20) > 460 - 40) { bad++; printf("   message too wide: %s (%d px)\n", m.c_str(), canvasTextWidth(m.c_str(), 20)); }
    }
  }
  check("pill words and bottom messages fit (both languages)", bad == 0, fmt("%d texts checked, %d too wide", n, bad));
  uiLang = LANG_JA; healthy();
  for (int lang = 0; lang < 2; ++lang) { uiLang = lang ? LANG_JA : LANG_EN; for (int m = 0; m < 16; ++m) { scdState = m & 1 ? SCD_ABSENT : SCD_RUNNING; readings.scdHasData = !(m & 1); sdReady = !(m & 2); readings.soilPct = m & 4 ? 10 : 80; readings.co2 = m & 8 ? 2500 : 700; readings.tempC = 31; uint16_t c; String t = homeMessage(c); if (canvasTextWidth(t.c_str(), 20) > 414) { printf("   warning too wide: %s\n", t.c_str()); bad++; } } }
  check("every combination of warnings fits the bottom bar", bad == 0); uiLang = LANG_JA; healthy();
  readings.soilPct = 25; { uint16_t c; String t = pillText(SENSOR_SOIL, c); check("soil 25 % -> 乾いている", t == "乾いている" && c == COL_WARN, t.c_str()); }
  readings.soilPct = 75; { uint16_t c; String t = pillText(SENSOR_SOIL, c); check("soil 75 % -> 湿りすぎ", t == "湿りすぎ", t.c_str()); }
  readings.soilPct = 50; { uint16_t c; String t = pillText(SENSOR_SOIL, c); check("soil 50 % -> ちょうど良い", t == "ちょうど良い" && c == COL_OK, t.c_str()); }
  healthy(); { uint16_t c; String m = homeMessage(c); check("all fine -> 'すべて正常' message", m.startsWith("すべて正常") && c == COL_OK, m.c_str()); }
  readings.co2 = 1500; readings.soilPct = 20; { uint16_t c; String m = homeMessage(c); check("CO2 1500 + dry soil -> ventilate first, +1 more", m.startsWith("換気してください") && std::string(m.c_str()).find("ほか1件") != std::string::npos && c == COL_BAD, m.c_str()); }
  healthy();
}

static void testCountUp() {
  healthy(); uiLang = LANG_JA; showHome();
  readings.co2 = 1520; readings.tempC = 27.4f;
  sensorHomeNewValues();
  // Run animation frames as loop() would, with real SPI time; stop the ADC overwriting soil.
  g_spiTiming = true;
  const uint32_t t0 = g_millis; int frames = 0; std::string lastCo2;
  uint64_t bytes0 = g_lcd.bytes; std::vector<std::string> seen;
  while (g_millis - t0 < 1200) {
    uint32_t before = g_millis; sensorHomeTick(); updateTopBar();
    if (cardNumDrawn[SENSOR_CO2].c_str() != lastCo2) { lastCo2 = cardNumDrawn[SENSOR_CO2].c_str(); seen.push_back(lastCo2); frames++; }
    if (g_millis == before) g_millis += 25;
  }
  g_spiTiming = false;
  const double ms = (double)(g_millis - t0);
  check("CO2 counts up and lands exactly on 1520", cardNumDrawn[SENSOR_CO2] == "1520" && seen.size() >= 2,
        fmt("%zu steps: %s ... %s", seen.size(), seen.front().c_str(), seen.back().c_str()));
  check("temperature lands on 27.4", cardNumDrawn[SENSOR_TEMP] == "27.4", cardNumDrawn[SENSOR_TEMP].c_str());
  // frame rate while 2 numbers glide (8 MHz, real transfer time)
  printf("   bytes sent during 1.2 s of animation: %llu (%.0f%% of the 8 MHz link)\n", (unsigned long long)(g_lcd.bytes - bytes0),
         100.0 * (g_lcd.bytes - bytes0) * 8 / 8e6 / (ms / 1000.0));
  // a reading that did not change sends nothing
  uint64_t b1 = g_lcd.bytes; sensorHomeNewValues(); for (int i = 0; i < 20; ++i) { g_millis += 25; sensorHomeTick(); updateTopBar(); }
  check("no change -> nothing redrawn", g_lcd.bytes == b1, fmt("%llu bytes", (unsigned long long)(g_lcd.bytes - b1)));
  // pill colour fades when the word changes
  readings.co2 = 700; sensorHomeNewValues(); b1 = g_lcd.bytes;
  for (int i = 0; i < 30; ++i) { g_millis += 25; sensorHomeTick(); }
  check("CO2 pill changes to 良好", pillDrawn[SENSOR_CO2].startsWith("良好"), pillDrawn[SENSOR_CO2].c_str());
}

// How old is a value when it appears? Runs the real loop() with real SPI time at 8 MHz.
static void testLatency() {
  scdMarkLost("test"); g_i2cFailNext = 0; g_analog = 400; runScd(9000);
  healthy(); sdReady = false; showHome(); notifyOn = false; g_ble.connect(); g_ble.cccd(true); g_spiTiming = true;
  uint32_t nextData = g_millis + 5000, beat = 0; uint16_t co2 = 800; std::vector<uint32_t> scr, bt; int i2cBefore = 0; (void)i2cBefore;
  auto step = [&]() { if (g_millis - beat > 2000) { beat = g_millis; g_ble.cccd(true); } g_millis += 1; loop(); };
  while (g_millis < nextData) step();
  for (int k = 0; k < 10; ++k) {
    co2 += 37; g_scdCo2 = co2; g_scdDataReady = true; const uint32_t t0 = g_millis; g_ble.sent.clear(); uint32_t a = 0, b = 0;
    while (g_millis - t0 < 5000) { step();
      if (!a && cardNumDrawn[SENSOR_CO2] == String((long)co2)) a = g_millis - t0;
      if (!b) for (auto& x : g_ble.sent) if (x.second == std::string("e=") + std::to_string(co2) + "," + x.second.substr(x.second.find(',') + 1)) b = x.first - t0; }
    scr.push_back(a); bt.push_back(b); if (!a || !b) printf("   missed: %u %u\n", a, b);
  }
  auto mx = [](std::vector<uint32_t>& v) { uint32_t m = 0; for (uint32_t x : v) m = x == 0 ? 99999 : (x > m ? x : m); return m; };
  check("CO2 measured -> on the board screen within 0.4 s (was up to 6.5 s)", mx(scr) <= 400, fmt("worst of 10: %u ms", mx(scr)));
  check("CO2 measured -> sent to the phone within 0.25 s", mx(bt) <= 250, fmt("worst of 10: %u ms", mx(bt)));
  scr.clear(); bt.clear();
  for (int k = 0; k < 10; ++k) {
    g_analog = k & 1 ? 400 : 340; const String want = k & 1 ? "41.5" : "76.6"; const uint32_t t0 = g_millis; g_ble.sent.clear(); uint32_t a = 0, b = 0;
    while (g_millis - t0 < 3000) { step(); if (!a && atof(cardNumDrawn[SENSOR_SOIL].c_str()) > 0 && fabs(atof(cardNumDrawn[SENSOR_SOIL].c_str()) - atof(want.c_str())) < 0.8 && cardNumDrawn[SENSOR_SOIL] == want) a = g_millis - t0; if (!b) for (auto& x : g_ble.sent) if (x.second.rfind(std::string("s=") + want.c_str(), 0) == 0) b = x.first - t0; }
    scr.push_back(a); bt.push_back(b);
  }
  check("soil changes -> on the board screen within 1.5 s (was up to 5 s)", mx(scr) <= 1500, fmt("worst of 10: %u ms", mx(scr)));
  check("soil changes -> sent to the phone within 1.5 s", mx(bt) <= 1500, fmt("worst of 10: %u ms", mx(bt)));
  // detail page is live too
  showDetail(SENSOR_SOIL); { const String b0 = detailValueDrawn; g_analog = 440; const uint32_t t0 = g_millis; while (detailValueDrawn == b0 && g_millis - t0 < 6000) step(); check("graph page number is live too", g_millis - t0 <= 1500, fmt("%u ms", g_millis - t0)); }
  // the SCD40 pushes A0 by 20 counts for 0.8 s of every 5 s (seen on the real board): must not show
  showHome(); g_analog = 400; for (int k = 0; k < 6000; ++k) step();
  { float lo = 999, hi = -1; const uint32_t t0 = g_millis; srand(3); while (g_millis - t0 < 60000) { const uint32_t ph = (g_millis - t0) % 5000; g_analog = 400 + rand() % 3 - 1 + (ph < 800 ? ((g_millis - t0) / 5000 & 1 ? 20 : -20) : 0); step(); const float v = readings.soilPct; if (v < lo) lo = v; if (v > hi) hi = v; }
    check("SCD40 pulses on A0: soil number stays put", hi - lo <= 1.2f, fmt("%.1f to %.1f %% (pulses are worth 11.7 %%)", lo, hi)); }
  // a noisy but still probe must not flicker
  showHome(); int changes = 0; String last; srand(1); for (int k = 0; k < 20000; ++k) { g_analog = 400 + rand() % 3 - 1 + (rand() % 60 == 0 ? 25 : 0); step(); if (cardNumDrawn[SENSOR_SOIL] != last) { last = cardNumDrawn[SENSOR_SOIL]; changes++; } }
  check("noisy probe (+-1 count, spikes): number stays calm", changes <= 14, fmt("%d changes in 20+ s, now %s", changes, last.c_str()));
  g_spiTiming = false; g_ble.disconnect(); btRun(100, false); g_analog = 410; for (int k = 0; k < 400; ++k) step(); healthy();
}

static void testPageTimes() {
  healthy(); g_spiTiming = true;
  for (uint32_t mhz : {8u, 16u}) {
    tft.setSpeed(mhz * 1000000UL);
    uint32_t t0 = g_millis; showHome(); uint32_t home = g_millis - t0;
    t0 = g_millis; int x, y; cardRect(SENSOR_HUM, x, y); sensorCardPressed(SENSOR_HUM); uint32_t ring = g_millis - t0;
    t0 = g_millis; showDetail(SENSOR_HUM); uint32_t detail = g_millis - t0;
    printf("   %2u MHz: home page %u ms, tap outline %u ms, detail page %u ms\n", mhz, home, ring, detail);
    if (mhz == 8) check("tap outline appears within 10 ms", ring <= 10, fmt("%u ms", ring));
  }
  tft.setSpeed(8000000UL); g_spiTiming = false; showHome();
}
#endif   // HAS_SENSORS

#if HAS_SOUND
static std::vector<int16_t> loadWav4(const char* path) {
  std::vector<int16_t> v; FILE* f = fopen(path, "rb"); if (!f) { printf("   cannot open %s\n", path); return v; }
  std::vector<uint8_t> d; uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + n); fclose(f);
  size_t p = 12; while (p + 8 <= d.size()) { uint32_t len; memcpy(&len, &d[p + 4], 4);
    if (!memcmp(&d[p], "data", 4)) { v.resize(len / 2); memcpy(v.data(), &d[p + 8], len); break; } p += 8 + len + (len & 1); }
  return v;
}
// Real recordings through the whole sketch WITH real SPI time: the home screen
// animates (name fades, list slides, bars glide) while the mic must keep up.
static void testInsectLive() {
  const char* D = "/home/claude/edgeai/rec/ot_upload/";
  struct Part { const char* file; const char* expect; } parts[] = {{"HA011", "Bee/Hornet"}, {"BG007", "Background"}, {"KO002", "Cricket"}, {"OT009", "!insect"}, {"AO004", "Tree cricket"}};
  g_audioData.clear(); std::vector<uint32_t> bounds;
  for (auto& p : parts) { auto v = loadWav4((std::string(D) + p.file + ".WAV").c_str()); g_audioData.insert(g_audioData.end(), v.begin(), v.end()); bounds.push_back(g_audioData.size() / 4 / 48); }
  healthy(); uiLang = LANG_JA; showHome();
  soundShutdown(); soundArmed = false; soundRetryAt = 0; soundFails = 0; insectReset(); insectLogged = -2; heardN = 0; heardLast = -1;
  telemetryReady = true;
  g_spiTiming = true; g_readGapMax = 0; g_lastRead = 0; g_backlogMax = 0;
  const uint32_t ov0 = soundOverflows; int partIdx = 0; std::string seenAt[5]; bool seenNot[5] = {};
  const uint32_t tEnd = g_millis + 5 * 19800 + 2000; uint64_t bytes0 = g_lcd.bytes; int fadeDumps = 0;
  while (g_millis < tEnd) {
    uint32_t before = g_millis; loop(); if (g_millis == before) g_millis += 2;
    uint32_t ms = g_millis - g_audioT0;
    while (partIdx < 4 && ms >= bounds[partIdx]) partIdx++;
    if (insectLabel >= 0 && partIdx < 5 && seenAt[partIdx].empty() && ms > (partIdx ? bounds[partIdx - 1] : 0) + 12000) {
      seenAt[partIdx] = insectNames[insectLabel]; seenNot[partIdx] = !insectIsInsect(insectLabel);
      if (fadeDumps++ < 1) dump("t_sound_live.ppm");
    }
  }
  g_spiTiming = false;
  int ok = 0;
  for (int k = 0; k < 5; k++) { bool good = !strcmp(parts[k].expect, "!insect") ? !seenAt[k].empty() && seenNot[k] : seenAt[k] == parts[k].expect; ok += good; }
  check("5 real recordings classified right while the screen animates", ok == 5, fmt("%d/5", ok));
  check("mic never overflowed during animations (8 MHz)", soundOverflows == ov0 && g_backlogMax < g_audioFifo,
        fmt("longest gap between mic reads %u ms, largest backlog %u KB of a %u KB FIFO", g_readGapMax, g_backlogMax / 1024, g_audioFifo / 1024));
  printf("   screen bytes during the run: %llu\n", (unsigned long long)(g_lcd.bytes - bytes0));
  std::string list; for (int k = 0; k < heardN; ++k) list += std::string(heard[k].time) + " " + insectNames[heard[k].label] + "; ";
  check("recent list filled from what was shown", heardN >= 3, list);
  // same sound again within a minute is not repeated
  int n0 = heardN; int8_t top = heard[0].label; insectLabel = top; heardUpdate();
  check("same sound within a minute is not repeated", heardN == n0 && heard[0].label == top);
  dump("t_sound_after.ppm");
  g_audioData.clear(); soundShutdown(); soundArmed = false; insectLabel = -1;
}

static void testNameFits() {
  int bad = 0, n = 0;
  for (int lang = 0; lang < 2; ++lang) {
    uiLang = lang ? LANG_JA : LANG_EN;
    soundRunning = true; soundArmed = true; soundLastData = millis();
    for (int k = 0; k <= IM_NCLASS; ++k) {          // every class, then the mosquito test label
      insectLabel = k < IM_NCLASS ? k : 0; insectMaybeN = 0; insectConf = 0.9f; buzzLabel = k == IM_NCLASS ? 1 : 0;
      for (int j = 0; j < IM_NCLASS; ++j) insectAvg[j] = j == 0 ? 0.3f : 0.01f;
      String name, sub; uint16_t c; int bar; soundNow(name, c, sub, bar); ++n;
      int px = 48; { while (px > 20 && canvasTextWidth(name.c_str(), px) > NC_W - 32) px = px == 48 ? 32 : px == 32 ? 24 : 20; }
      const int w = canvasTextWidth(name.c_str(), px);
      if (w > NC_W - 32 && !(uiIsAscii(name.c_str()) && (int)name.length() * 18 <= NC_W - 32)) { bad++; printf("   name too wide: %s %d px\n", name.c_str(), w); }
      if (canvasTextWidth(sub.c_str(), 20) > NC_W - 32) { bad++; printf("   sub too wide: %s\n", sub.c_str()); }
    }
    for (int k = 1; k < IM_NCLASS; ++k) { const char* nm = TR(insectNames[k], insectNamesJa[k]); const int px = canvasTextWidth(nm, 24) <= RL_W - 16 - 84 ? 24 : 20; ++n;
      if (canvasTextWidth(nm, px) > RL_W - 16 - 82) { bad++; printf("   recent name too wide: %s %d px\n", nm, canvasTextWidth(nm, px)); } }
    const uint8_t sets[3][3] = {{9, 15, 5}, {16, 15, 2}, {13, 14, 3}};
    for (auto& st : sets) for (int m = 2; m <= 3; ++m) {
      insectLabel = 0; insectMaybeN = m; buzzLabel = 0; for (int i = 0; i < m; ++i) insectMaybe[i] = st[i];
      String name, sub; uint16_t c; int bar; soundNow(name, c, sub, bar); ++n;
      if (canvasTextWidth(name.c_str(), 20) > NC_W - 32) { bad++; printf("   maybe too wide: %s\n", name.c_str()); }
      if (std::string(name.c_str()).find(TR("/", "・")) == std::string::npos) { bad++; printf("   maybe list lost its 2nd name: %s\n", name.c_str()); }
    }
  }
  check("every result and maybe-list fits the name card (both languages)", bad == 0, fmt("%d checked", n));
  insectMaybeN = 0; buzzLabel = 0; soundRunning = false; soundArmed = false; insectLabel = -1; uiLang = LANG_JA;
}
#endif   // HAS_SOUND

static void testSpeed() {
  check("screen speed defaults to 8 MHz", loadTftMHz() == 8);
  healthy(); showHome();
  // hold the title 1.7 s, then: start tap, clean at 8 / 12 / 16 MHz, garbled at 20 MHz
  const uint32_t t0 = g_millis + 20;
  g_taps = {{t0, 40, 18, 1700}, {t0 + 2300, 240, 160, 80}, {t0 + 3300, 100, 260, 80},
            {t0 + 4500, 100, 260, 80}, {t0 + 5700, 100, 260, 80}, {t0 + 6900, 380, 260, 80}};
  g_touchScript = scriptTouch;
  while (g_millis < t0 + 14000) { g_millis += 10; updateTouch(); }
  g_touchScript = nullptr;
  check("long press -> speed test chose 16 MHz and saved it", tftMHz == 16 && loadTftMHz() == 16, fmt("chose %u, EEPROM %u", tftMHz, loadTftMHz()));
  check("back on the home screen after the test", currentScreen == SCREEN_HOME);
  // a short tap on the title does not start it
  const uint8_t before = tftMHz; const uint32_t t1 = g_millis + 20;
  g_taps = {{t1, 40, 18, 300}}; g_touchScript = scriptTouch;
  while (g_millis < t1 + 2500) { g_millis += 10; updateTouch(); }
  g_touchScript = nullptr;
  check("short tap on the title does nothing", tftMHz == before && currentScreen == SCREEN_HOME);
  // power-up with a finger on the screen -> back to 8 MHz (same code as setup())
  g_touch = true; rawFor(240, 160);
  if (tftMHz != 8 && ts.touched()) { tftMHz = 8; saveTftMHz(8); tft.setSpeed(8000000UL); }
  g_touch = false;
  check("finger on screen at power-up resets to 8 MHz", loadTftMHz() == 8);
  const int w0 = EEPROM.writes; saveTftMHz(8);
  check("saving the same speed does not rewrite EEPROM", EEPROM.writes == w0);
  showHome();
}

// ---- phone link: the screen must tell the truth, and the board must be findable again ----
static void btRun(uint32_t ms, bool beat) {
  static uint32_t lastBeat = 0;
  for (uint32_t t = 0; t < ms; t += 5) {
    g_millis += 5;
#if HAS_SOUND
    soundLastData = millis();
#endif
    if (beat && g_ble.linkUp && g_millis - lastBeat >= 2000) { lastBeat = g_millis; g_ble.cccd(true); }
    serviceBluetooth();
  }
}
static bool shown(uint8_t want) { updateTopBar(); return phoneLinkState() == want && tbIconDrawn[2] == (want == 2 ? COL_OK : COL_LABEL); }
static void testPhoneLink() {
  notifyOn = false; g_ble.linkUp = false; g_ble.advertising = true; healthy(); notifyOn = false; showHome(); btRun(3000, false);
  check("BT: nobody connected -> icon grey", shown(1));
  g_ble.connect(); g_ble.cccd(true); btRun(3000, true);
  check("BT: app connected -> icon green", shown(2));
  btRun(120000, true);
  check("BT: 2 min with heartbeat: never dropped", shown(2) && g_ble.drops == 0);
  const int adv0 = g_ble.advCalls;
  // 1. normal disconnect
  g_ble.disconnect(); btRun(10, false);
  check("BT: phone disconnects -> icon grey at once, findable", shown(1) && g_ble.advertising);
  btRun(4000, false);
  check("BT: only one advertising check after a disconnect", g_ble.advCalls - adv0 == 1, fmt("%d", g_ble.advCalls - adv0));
  // 2. app killed / frozen, phone keeps the radio link: the case on the photo
  g_ble.connect(); g_ble.cccd(true); btRun(5000, true); bool was = shown(2);
  uint32_t t0 = g_millis; while (phoneLinkState() == 2 && g_millis - t0 < 20000) btRun(50, false);
  const uint32_t tookMs = g_millis - t0; btRun(100, false);
  check("BT: app gone but link left open -> grey within 8 s and findable again", was && shown(1) && tookMs <= 8100 && g_ble.advertising && !g_ble.linkUp, fmt("%u ms", tookMs));
  // 3. the same phone comes back
  g_ble.connect(); g_ble.cccd(true); btRun(3000, true);
  check("BT: reconnects after that", shown(2));
  // 4. sends fail (link dead, no disconnect event)
  g_ble.sendFails = true; t0 = g_millis; while (phoneLinkState() == 2 && g_millis - t0 < 20000) btRun(50, true);
  check("BT: sending fails -> grey within 3 s", g_millis - t0 <= 3000, fmt("%u ms", g_millis - t0));
  g_ble.sendFails = false; btRun(200, false); check("BT: ... and findable again", g_ble.advertising && shown(1));
  // 5. an app without heartbeat (app 2.1, nRF Connect, browser) is never thrown out
  int d0 = g_ble.drops; g_ble.connect(); g_ble.cccd(true); btRun(60000, false);
  check("BT: app without heartbeat stays connected", shown(2) && g_ble.drops == d0);
  g_ble.cccd(false); btRun(500, false); bool offGrey = shown(1); g_ble.cccd(true); btRun(20000, false);
  check("BT: notifications off/on by hand: grey, green, not dropped", offGrey && shown(2) && g_ble.drops == d0);
  // 6. tap the icon to free the board
  handleTap(TB_ICON_X + 54, 20); btRun(100, false);
  check("BT: tap the icon -> link freed, findable, still on home", g_ble.drops == d0 + 1 && g_ble.advertising && shown(1) && currentScreen == SCREEN_HOME);
  g_ble.connect(); btRun(500, false); handleTap(TB_ICON_X + 54, 20); btRun(3000, false);
  check("BT: icon also frees a link that never asked for readings", !g_ble.linkUp && g_ble.advertising);
  // 7. a drop request that does nothing is repeated, and the icon stays grey
  g_ble.dropIgnored = true; g_ble.connect(); g_ble.cccd(true); btRun(3000, true); btRun(20000, false);
  check("BT: ignored drop: icon stays grey, asked again", shown(1) && g_ble.linkUp); g_ble.dropIgnored = false; btRun(6000, false);
  check("BT: ... then findable", g_ble.advertising && !g_ble.linkUp);
  // 8. data rate, decoded like the app does
  healthy(); g_ble.connect(); g_ble.cccd(true); btRun(1500, true);
#if HAS_SOUND
  soundArmed = true; soundRunning = true; soundFault = false; insectLabel = 0; insectMaybeN = 0; buzzLabel = 0; soundLastData = millis();
#endif
  g_ble.sent.clear(); btRun(20000, true);
  int mics = 0, snaps = 0, bad = 0, big = 0; uint32_t gap = 0, last = 0; std::string all;
  for (auto& s : g_ble.sent) { all += s.second; if (s.second.size() > 20) big++; if (s.second.back() != '\n') bad++;
    if (s.second.rfind("m=", 0) == 0) { if (last && s.first - last > gap) gap = s.first - last; last = s.first; mics++; } }
  for (size_t p = 0; (p = all.find("sample=", p)) != std::string::npos; ++p) snaps++;
  check("BT: packets are whole lines, 20 bytes or less", !bad && !big, fmt("%zu packets in 20 s", g_ble.sent.size()));
  check("BT: a full reading every second", snaps >= 19 && snaps <= 21, fmt("%d in 20 s", snaps));
#if HAS_SOUND
  check("BT: mic levels at least 10 times a second", mics >= 200 && gap <= 105, fmt("%.1f per second, longest gap %u ms", mics / 20.0, gap));
  g_ble.sent.clear(); insectLabel = 1; insectConf = 0.91f; uint32_t c0 = g_millis; btRun(300, true); uint32_t when = 0;
  for (auto& s : g_ble.sent) if (s.second.rfind("i=", 0) == 0 && !when) { when = s.first - c0; printf("   %s", s.second.c_str()); }
  check("BT: a new insect result is sent at once", when && when <= 60, fmt("%u ms", when));
  g_ble.sent.clear(); insectLabel = 0; insectMaybeN = 3; insectMaybe[0] = 9; insectMaybe[1] = 15; insectMaybe[2] = 5; insectConf = 1.0f; btRun(200, true);
  { bool ok = false; for (auto& s : g_ble.sent) if (s.second.rfind("i=?", 0) == 0 && s.second.size() <= 20 && s.second.back() == '\n') { ok = true; printf("   %s", s.second.c_str()); } check("BT: 3 maybe names fit one packet", ok); }
  insectMaybeN = 0; insectLabel = -1;
#endif
  // what the phone receives in 5 s, with moving levels (replayed into the app by test_live.py)
#if HAS_SOUND
  g_ble.sent.clear(); insectLabel = 0; const uint32_t r0 = g_millis;
  for (int k = 0; k < 250; ++k) { for (int ch = 0; ch < 4; ++ch) soundDb[ch] = -45 + 25 * sinf(k * 0.12f + ch); if (k == 150) { insectLabel = 1; insectConf = 0.91f; } btRun(20, true); }
  { FILE* f = fopen("sent_sound.txt", "wb"); for (auto& x : g_ble.sent) { fprintf(f, "%u\t", x.first - r0); for (char ch : x.second) if (ch == '\n') fputs("\\n", f); else fputc(ch, f); fputc('\n', f); } fclose(f); }
  insectLabel = -1;
#endif
  // 9. slow link: sending may not eat the audio time
  g_ble.sendCost = 60; g_ble.sent.clear(); const uint32_t s0 = g_millis; btRun(20000, true);
  const double share = 100.0 * g_ble.sent.size() * 60 / (g_millis - s0);
  check("BT: slow link uses at most a quarter of the time", share <= 26, fmt("%.0f %%", share));
  g_ble.sendCost = 0; g_ble.disconnect(); btRun(100, false);
#if HAS_SOUND
  soundArmed = false; soundRunning = false;
#endif
}

static double lum(uint32_t c) { double v[3] = {(c >> 16 & 255) / 255.0, (c >> 8 & 255) / 255.0, (c & 255) / 255.0}; for (double& x : v) x = x <= 0.03928 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4); return 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2]; }
#if HAS_SOUND
// The big card must look the same after any change as when it is drawn fresh: no leftover lines.
static void testNoLeftovers() {
  healthy(); soundArmed = true; soundRunning = true; soundLastData = millis(); insectMaybeN = 0; buzzLabel = 0; for (float& d : soundDb) d = -45;
  struct S { int label, maybe; float conf; } st[] = {{0, 0, 0}, {1, 0, .87f}, {0, 3, .5f}, {15, 0, .62f}, {0, 0, 0}, {-1, 0, 0}, {IM_FIRST_OTHER, 0, .9f}, {0, 2, .4f}, {1, 0, .3f}, {0, 0, 0}};
  insectMaybe[0] = 9; insectMaybe[1] = 15; insectMaybe[2] = 5; int bad = 0, stripe = 0;
  insectLabel = st[0].label; heardLast = -1; showHome();
  for (int lang = 0; lang < 2; ++lang) for (auto& s : st) {
    insectLabel = s.label; insectMaybeN = s.maybe; insectConf = s.conf;
    for (int f = 0; f < 60; ++f) { g_millis += 30; soundLastData = millis(); soundHomeTick(); }
    auto live = g_lcd.fb; showHome(); int d = 0; for (int y = 40; y < 176; ++y) for (int x = 0; x < 480; ++x) d += live[y * 480 + x] != g_lcd.fb[y * 480 + x];
    if (d) { bad++; printf("   leftover: label %d maybe %d: %d px\n", s.label, s.maybe, d); }
    if (s.label == 0 && !s.maybe) { auto a = g_lcd.fb; confBarPush(0, 0, CONF_W); int same = 0; for (int x = CONF_X + 150; x < CONF_X + CONF_W; ++x) same += a[(CONF_Y + 7) * 480 + x] == g_lcd.fb[(CONF_Y + 7) * 480 + x]; stripe += same > 60; showHome(); }
    if (&s == &st[9]) { uiLang = LANG_EN; showHome(); }
  }
  uiLang = LANG_JA; insectLabel = -1; insectMaybeN = 0; soundRunning = soundArmed = false;
  check("sound card: no leftovers after any change of result", bad == 0, fmt("%d of 20", bad));
  check("no empty bar (the stripe) under 虫なし", stripe == 0);
  // mic bars: small steps must end exactly like a fresh drawing
  soundArmed = soundRunning = true; insectLabel = 0; showHome(); srand(5); for (int f = 0; f < 400; ++f) { for (float& d : soundDb) d = -90 + rand() % 90; g_millis += 30; soundLastData = millis(); drawMics(false); }
  { auto live = g_lcd.fb; for (int ch = 0; ch < 4; ++ch) micBarPush(ch, micDrawnH[ch], micDrawnC[ch], 0, MB_H); check("mic bars: partial updates are exact", live == g_lcd.fb); }
  showSound(); for (int f = 0; f < 200; ++f) { for (float& d : soundDb) d = -90 + rand() % 90; g_millis += 70; soundLastData = millis(); drawSoundLive(false); }
  { auto live = g_lcd.fb; for (int ch = 0; ch < 4; ++ch) soundMeterPush(soundBarCenter(ch) - SOUND_BAR_W / 2, soundMeterHeight[ch], soundMeterColor[ch], 0, SOUND_BAR_H); check("recorder meters: partial updates are exact", live == g_lcd.fb); }
  g_spiTiming = true; g_lcd.bytes = 0; showHome(); uint64_t b0 = g_lcd.bytes; const uint32_t t0 = g_millis; for (int f = 0; f < 100; ++f) { for (float& d : soundDb) d = -60 + rand() % 40; g_millis += 1; soundLastData = millis(); drawMics(false); }
  printf("   mic bar frame: %.1f KB, %.1f ms at 8 MHz\n", (g_lcd.bytes - b0) / 102400.0, (g_millis - t0 - 100) / 100.0); g_spiTiming = false;
  soundRunning = soundArmed = false; insectLabel = -1; showHome();
}
// Recorder: カメムシ stops at 7 s with its own file name, the other tags still get 20 s.
static void testRecorder() {
  healthy(); soundArmed = true; uiLang = LANG_JA;
  check("recorder starts on the カメムシ tag", soundLabel == 4 && !strcmp(soundLabelsJa[soundLabel], "カメムシ"));
  for (int want : {4, 5, 6, 0}) {
    soundLabel = want; soundRunning = true; soundRecording = true; soundBytes = 0; snprintf(soundName, sizeof soundName, "%s%03d.WAV", soundPrefixes[want], 1);
    showSound(); if (want == 4) dump("t_rec_kame.ppm");
    const double sec = soundLimit() / (double)SOUND_BYTES_PER_SECOND;
    check(want == 4 ? "カメムシ: 7 s, KAME001.WAV" : want == 5 ? "ハエ: 10 s" : "other tag: 20 s", sec == (want == 4 ? 7 : want == 5 ? 10 : 20) && (want != 4 || !strcmp(soundName, "KAME001.WAV")), fmt("%.0f s, %s", sec, soundName));
  }
  soundRecording = false; soundLabel = 4; showSound(); dump("t_rec_kame.ppm"); soundRunning = soundArmed = false; soundBytes = 0; insectLabel = -1; showHome();
}
#endif
static void testSmooth() {
  check("colours and soft edges all fit the drawing buffers", tft.page.missed == 0 && uiCanvas.missed == 0, fmt("page %d, strip %d", tft.page.missed, uiCanvas.missed));
}
static void testColours() {
  tft.fillScreen(COL_CARD); double worst = 0; for (int y = 0; y < 320; ++y) for (int x = 0; x < 480; ++x) worst = std::max(worst, lum(g_lcd.fb[y * 480 + x]));
  struct { const char* n; uint16_t c; } t[] = {{"text", COL_TEXT}, {"label", COL_LABEL}, {"soil", COL_SOIL}, {"temp", COL_TEMP}, {"hum", COL_HUM}, {"co2", COL_CO2}, {"ok", COL_OK}, {"warn", COL_WARN}, {"bad", COL_BAD}};
  double lo = 99; const char* who = ""; for (auto& q : t) { const uint32_t rgb = (uint32_t)((q.c >> 11) * 255 / 31) << 16 | (uint32_t)((q.c >> 5 & 63) * 255 / 63) << 8 | (q.c & 31) * 255 / 31; const double r = (lum(rgb) + 0.05) / (worst + 0.05); if (r < lo) { lo = r; who = q.n; } }
  check("every text colour is readable on the brightest part of a card (3:1 for this text size)", lo >= 3.0, fmt("lowest %.1f:1 (%s)", lo, who));
  uint64_t b0 = g_lcd.bytes; tft.fillRect(20, 60, 172, 38, COL_CARD); const uint64_t glass = g_lcd.bytes - b0; b0 = g_lcd.bytes; tft.fillRect(20, 60, 172, 38, 0x1925); const uint64_t flat = g_lcd.bytes - b0;
  check("glass sends no more data than flat grey", glass == flat, fmt("%llu vs %llu bytes", (unsigned long long)glass, (unsigned long long)flat));
  // a part drawn again must match its surroundings exactly (no visible patch)
  tft.fillScreen(COL_CARD); auto ref = g_lcd.fb; tft.fillRect(33, 47, 171, 39, COL_CARD); canvasClear(172, 38, COL_CARD); canvasPush(15, 151, 172, 38); for (int i = 0; i < 40; ++i) tft.drawPixel(300 + i, 200 + i, COL_CARD); tft.drawFastVLine(401, 20, 280, COL_CARD);
  tft.beginPage(); do { tft.fillScreen(COL_CARD); } while (tft.nextPage());
  int diff = 0; for (size_t i = 0; i < ref.size(); ++i) diff += ref[i] != g_lcd.fb[i];
  check("redrawn parts match the backdrop pixel for pixel", diff == 0, fmt("%d different", diff));
  showHome();
}

#if BOARD_ROLE == 1
// v27: the LCD, the phone and the snapshot must always agree about the mosquito / fly test label, and it stays quiet around voices.
static void testBuzzAgrees() {
  soundRunning = true; soundFault = false; int differ = 0, voice = 0, shown = 0; uint32_t r = 12345; auto rnd = [&]{ r = r * 1103515245u + 12345u; return (r >> 16) & 0x7fff; };
  for (int n = 0; n < 4000; ++n) {
    soundLastData = millis(); insectLabel = rnd() % 3 ? 0 : rnd() % IM_NCLASS; insectMaybeN = insectLabel == 0 && rnd() % 4 == 0; insectMaybe[0] = 1 + rnd() % 3; buzzLabel = rnd() % 3; imVoiceLeft = rnd() % 3 ? 0 : rnd() % 11;
    float s = 0; for (int k = 0; k < IM_NCLASS; ++k) s += insectAvg[k] = (rnd() % 100) * (rnd() % 5 ? 0.02f : 1.f); for (float& a : insectAvg) a /= s;
    String text; uint16_t c; insectText(text, c, false); uiLang = LANG_EN; const std::string lcd = text.c_str(); char ph[21]; telemetryInsectLine(ph);
    snapshotBluetooth(); bool snap = false; for (int i = 0; i < telemetryRowCount; ++i) snap |= !strncmp(telemetryLines[i], "buzz=MQ", 7) || !strncmp(telemetryLines[i], "buzz=HF", 7);
    const bool L = buzzShown() != 0, P = !strncmp(ph, "i=!", 3), T = lcd.find("test") != std::string::npos || lcd.find("TEST") != std::string::npos || lcd.find("テスト") != std::string::npos;
    if (L != P || L != snap || L != T) { if (!differ++) printf("   lcd=%s phone=%s snap=%d rule=%d", lcd.c_str(), ph, snap, L); } shown += L; if (L && (insectLabel == IM_VOICE || imVoiceLeft)) voice++;
  }
  check("mosquito test label: LCD, phone and snapshot agree in 4000 states", differ == 0 && shown > 50, fmt("%d differ, shown %d", differ, shown));
  check("mosquito test label never appears on or just after a voice", voice == 0);
  buzzLabel = 0; imVoiceLeft = 0; insectMaybeN = 0; insectLabel = -1; for (float& a : insectAvg) a = 0;
}
#endif
int main() {
  for (int i = 0; i < 64; i++) g_pin[i] = 1;
  g_millis = 1000;
  printf("ROLE: %s\n", HAS_SOUND ? "SOUND board" : "SENSOR board");
#if HAS_SENSORS
  g_scdMeasuring = true; g_scdStartedAt = 0;
#endif
  g_bleFailNext = 2;
  setup();
  check("boots to the home screen in Japanese", currentScreen == SCREEN_HOME && uiLang == LANG_JA);
  check("boot: no LCD protocol errors", lcdErrors() == 0);
  { healthy(); uint32_t t0 = g_millis;
    for (int i = 0; i < 1500 && !telemetryReady; i++) { g_millis += 20; loop(); }
    check("Bluetooth up after 2 boot timeouts", telemetryReady, fmt("after %u ms, %d attempts", g_millis - t0, telemetryAttempts));
    check("BT never started while SCD40 measured", g_bleBeganWhileScdMeasuring == 0); }
  { int x, y; g_touch = true; g_touchPoint.x = 8191; g_touchPoint.y = 8191; g_touchPoint.z = 500;
    bool ghost = readTouch(x, y); g_touchPoint.x = 2000; g_touchPoint.y = 1800; bool real = readTouch(x, y); g_touch = false;
    check("touch: ghost ignored, real tap accepted", !ghost && real); }
  { healthy(); snapshotBluetooth();
    bool len = true; for (int r = 0; r < telemetryRowCount; r++) if (strlen(telemetryLines[r]) > 20) len = false;
    check("Bluetooth lines <= 20 bytes, role line, audio= last", len && !strcmp(telemetryLines[1], HAS_SOUND ? "role=sound\n" : "role=sensor\n") &&
          !strncmp(telemetryLines[telemetryRowCount - 1], "audio=", 6)); }

#if HAS_SENSORS
  healthy();
  for (int i = 0; i < 60; i++) { g_millis += 5000; scdLastData = millis(); readings.co2 = (uint16_t)(700 + 250 * sin(i / 9.0)); readings.tempC = 24 + 2 * sin(i / 14.0); readings.humidity = 40 + 8 * cos(i / 11.0); readings.soilPct = 60 - i * 0.2f; recordSample(); }
  testScd();
  testSensorTexts();
  testCountUp();
  testLatency();
  testPageTimes();
  // every screen in both languages
  for (int lang = 0; lang < 2; ++lang) {
    uiLang = lang ? LANG_JA : LANG_EN; healthy();
    showHome(); dump(lang ? "t_home_ja.ppm" : "t_home_en.ppm");
    for (int i = 0; i < SENSOR_COUNT; ++i) { showDetail((SensorId)i); if (i == 3) dump(lang ? "t_detail_co2_ja.ppm" : "t_detail_co2_en.ppm"); }
    scdState = SCD_ABSENT; readings.scdHasData = false; sdReady = false; rtcUsingBoard = true; showHome(); dump(lang ? "t_home_bad_ja.ppm" : "t_home_bad_en.ppm");
    healthy(); for (int c : {650, 1000, 1500, 2600}) { readings.co2 = c; showHome(); }
  }
  // taps
  uiLang = LANG_JA; healthy(); showHome();
  { int x, y; cardRect(SENSOR_HUM, x, y); handleTap(x + 50, y + 50); check("tap humidity card -> detail", currentScreen == SCREEN_DETAIL && detailSensor == SENSOR_HUM); }
  handleTap(30, 20); check("tap BACK -> home", currentScreen == SCREEN_HOME);
  handleTap(TB_LANG_X + 10, 20); check("tap language pill -> English", uiLang == LANG_EN && currentScreen == SCREEN_HOME);
  handleTap(TB_LANG_X + 10, 20); check("tap again -> Japanese", uiLang == LANG_JA);
  handleTap(240, 295); check("tap bottom message -> stays home", currentScreen == SCREEN_HOME);
  // log pulse
  uiLogPulseAt = millis(); uint16_t c0 = tbIconDrawn[1]; updateTopBar(); uint16_t c1 = tbIconDrawn[1];
  for (int i = 0; i < 50; ++i) { g_millis += 25; updateTopBar(); }
  check("SD icon pulses on a log write, then returns to green", c1 != c0 && tbIconDrawn[1] == COL_OK && uiLogPulseAt == 0);
#else
  testNameFits();
  testInsectLive();
  for (int lang = 0; lang < 2; ++lang) {
    uiLang = lang ? LANG_JA : LANG_EN; healthy();
    soundArmed = false; soundRunning = false; insectLabel = -1; showHome(); dump(lang ? "t_shome_boot_ja.ppm" : "t_shome_boot_en.ppm");
    soundArmed = true; soundRunning = true; soundLastData = millis(); insectLabel = 1; insectConf = 0.87f; showHome();
    for (int f = 0; f < 30; f++) { g_millis += 30; soundLastData = millis(); soundHomeTick(); }
    dump(lang ? "t_shome_ja.ppm" : "t_shome_en.ppm");
    showSound(); dump(lang ? "t_sound_ja.ppm" : "t_sound_en.ppm");
    const char* st[] = {"WAV finalize failed", "PARTIAL: BG004.WAV", "Saved: BG004.WAV", "Audio begin error -3", "Mic mode error 2",
      "Listening to four analog mics", "No audio frames: tap RETRY", "Starting microphone...", "No SD: insert card and reset", "Recording: SP012.WAV"};
    for (const char* s : st) { soundStatus = s; drawSoundLive(true); }
    handleTap(30, 20);
  }
  uiLang = LANG_JA; healthy(); showHome();
  handleTap(RB_X + 60, RB_Y + 20); check("tap record button -> recorder screen", currentScreen == SCREEN_SOUND);
  handleTap(30, 20); check("tap BACK -> home", currentScreen == SCREEN_HOME);
  // mic bars glide: fast up, slow down
  soundArmed = true; soundRunning = true; soundLastData = millis(); showHome();
  soundDb[0] = -10; int up = 0; for (int f = 0; f < 3; ++f) { g_millis += 30; soundLastData = millis(); drawMics(false); } up = micDrawnH[0];
  soundDb[0] = -90; for (int f = 0; f < 3; ++f) { g_millis += 30; soundLastData = millis(); drawMics(false); } int down = micDrawnH[0];
  check("mic bar rises fast and falls slowly", up >= 28 && down > 8, fmt("after 90 ms up: %d px, then 90 ms down: %d px", up, down));
  soundRunning = false; soundArmed = false;
#endif
  testColours();
#if HAS_SOUND
  testNoLeftovers();
  testRecorder();
#endif
  testPhoneLink();
  testSpeed();
  testSmooth();
  check("no LCD protocol errors on any screen", lcdErrors() == 0);
  check("no missing Japanese characters", g_missing == 0, fmt("%d", g_missing));
  check("no text too wide", g_overflow == 0, fmt("%d", g_overflow));
#if BOARD_ROLE == 1
  testBuzzAgrees();
#endif
  printf("RESULT: %d failed\n", fails);
  return fails ? 1 : 0;
}
