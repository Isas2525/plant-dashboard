#pragma once
// DesignA.h - the two home screens, their animations, and the screen-speed self-test.
#include <EEPROM.h>

#if HAS_SENSORS
// ===========================================================================
// Sensor board home
// ===========================================================================
#define CARD_W 225
#define CARD_H 108
static void cardRect(int i, int& x, int& y) { x = 10 + (i % 2) * 235; y = 44 + (i / 2) * 116; }

// Short word for the pill under each value (thresholds: soil 30/70 %, the rest as the TFT detail screens).
static String pillText(SensorId id, uint16_t& color) {
  if (id != SENSOR_SOIL && !scdAvailable()) {
    color = COL_LABEL;
    return scdState == SCD_ABSENT ? TR("No sensor", "センサーなし") : TR("Waiting", "待機中");
  }
  switch (id) {
    case SENSOR_SOIL:
      if (readings.soilPct < 30) { color = COL_WARN; return TR("Dry", "乾いている"); }
      if (readings.soilPct > 70) { color = COL_WARN; return TR("Too wet", "湿りすぎ"); }
      color = COL_OK; return TR("Just right", "ちょうど良い");
    case SENSOR_TEMP:
      if (readings.tempC < 18) { color = COL_WARN; return TR("Cold", "寒い"); }
      if (readings.tempC > 28) { color = COL_BAD; return TR("Hot", "暑い"); }
      color = COL_OK; return TR("Comfortable", "快適");
    case SENSOR_HUM:
      if (readings.humidity < 30) { color = COL_WARN; return TR("Dry air", "乾燥"); }
      if (readings.humidity > 65) { color = COL_WARN; return TR("Humid", "多湿"); }
      color = COL_OK; return TR("Comfortable", "快適");
    default:
      if (readings.co2 < 800) { color = COL_OK; return TR("Good", "良好"); }
      if (readings.co2 < 1200) { color = COL_WARN; return TR("A bit high", "やや高め"); }
      if (readings.co2 < 2000) { color = COL_BAD; return TR("High", "高い"); }
      color = COL_BAD; return TR("Very high", "非常に高い");
  }
}

// Bottom line: the most important thing to do, in plain words.
static String homeMessage(uint16_t& color) {
  String first; uint16_t fc = COL_OK; int n = 0;
  auto add = [&](const char* en, const char* ja, uint16_t c) { if (!n) { first = TR(en, ja); fc = c; } ++n; };
  if (scdState == SCD_ABSENT) add("CO2 sensor missing - check wires", "CO2センサーが見つかりません・配線を確認", COL_BAD);
  if (scdAvailable()) {
    if (readings.co2 >= 2000) add("Open a window now", "すぐに換気してください", COL_BAD);
    else if (readings.co2 >= 1200) add("Please open a window", "換気してください", COL_BAD);
    else if (readings.co2 >= 800) add("Open a window soon", "そろそろ換気を", COL_WARN);
    if (readings.tempC > 28) add("Too hot for the plant", "暑すぎます", COL_BAD);
    else if (readings.tempC < 18) add("Too cold for the plant", "寒すぎます", COL_WARN);
    if (readings.humidity < 30) add("The air is dry", "空気が乾燥しています", COL_WARN);
    else if (readings.humidity > 65) add("Humidity is high", "湿度が高めです", COL_WARN);
  }
  if (readings.soilPct < 30) add("Soil is dry - water the plant", "土が乾いています・水やりを", COL_WARN);
  else if (readings.soilPct > 70) add("Soil is very wet - water less", "水のやりすぎに注意", COL_WARN);
  if (!sdReady) add("No SD card - nothing is saved", "SDカードがありません・記録されません", COL_BAD);
  color = fc;
  if (!n) return TR("All good - no need to water", "すべて正常 ・ 水やりは不要です");
  if (n > 1) {                                                 // "+2 more", when there is room
    const String more = first + String(TR("  (+", "（ほか")) + String(n - 1) + TR(")", "件）");
    if (canvasTextWidth(more.c_str(), 20) <= 414) first = more;
  }
  return first;
}

// ---- animated parts of a card ----
struct NumAnim { float from, to, shown; uint32_t t0; bool active, valid; };
static NumAnim numAnim[SENSOR_COUNT];
static String cardNumDrawn[SENSOR_COUNT];
static String pillDrawn[SENSOR_COUNT];
struct PillAnim { uint32_t t0; uint16_t from, to; String text; bool active; };
static PillAnim pillAnim[SENSOR_COUNT];
static uint32_t sparkVersion[SENSOR_COUNT];
static String msgDrawn; static uint32_t msgAt = 0; static uint16_t msgColor = COL_OK;
static const uint16_t NUM_ANIM_MS = 120, PILL_ANIM_MS = 120, MSG_ANIM_MS = 120;

static float sensorValue(SensorId id, bool& valid) {
  valid = id == SENSOR_SOIL || scdAvailable();
  switch (id) {
    case SENSOR_SOIL: return readings.soilPct;
    case SENSOR_TEMP: return readings.tempC;
    case SENSOR_HUM:  return readings.humidity;
    default:          return readings.co2;
  }
}
static String numberText(SensorId id, float v, bool valid) {
  if (!valid) return "--";
  if (id == SENSOR_CO2) return String((long)lroundf(v));
  return formatTenths(v);
}
// The value row of card i (200 x 48 region), from the number and its unit.
static void drawCardNumber(int i, const String& txt, bool force) {
  if (!force && txt == cardNumDrawn[i]) return;
  cardNumDrawn[i] = txt;
  int x, y; cardRect(i, x, y);
  // Only the digits + unit area (172 x 38 = 19 KB a frame), so a glide stays smooth at 8 MHz.
  const int rx = x + 14, ry = y + 32, rw = 172, rh = 38;
  canvasClear(rw, rh, COL_CARD);
  const int w = canvasNumber(txt.c_str(), 4, 36, COL_TEXT);
  if (txt != "--") canvasText(SENSOR_UNIT(i), 4 + w + 5, 17, 20, COL_LABEL);
  canvasPush(rx, ry, rw, rh);
}
static void drawPill(int i, const String& text, uint16_t color) {
  int x, y; cardRect(i, x, y);
  const int rx = x + 14, ry = y + 76, rw = CARD_W - 28, rh = 28;
  canvasClear(rw, rh, COL_CARD);
  const int tw = canvasTextWidth(text.c_str(), 20);
  const int pw = tw + 34 > rw ? rw : tw + 34;
  uiCanvas.roundRect(2, 1, pw, 26, 13, color);
  uiCanvas.disc(15.5f, 14, 4, COL_DARK);
  canvasText(text.c_str(), 25, 4, 20, COL_DARK);
  canvasPush(rx, ry, rw, rh);
}
// Last ~12 graph points as a tiny line in the top-right corner of the card.
static void drawSpark(int i) {
  int x, y; cardRect(i, x, y);
  const int rx = x + 144, ry = y + 8, rw = 70, rh = 20;
  canvasClear(rw, rh, COL_CARD);
  const History& h = history[i];
  float pts[12]; int n = 0;
  for (int k = historyLen - 1; k >= 0 && n < 12; --k) if (h.count[k]) pts[n++] = h.avg[k];
  if (n >= 2) {
    float lo = pts[0], hi = pts[0];
    for (int k = 1; k < n; ++k) { if (pts[k] < lo) lo = pts[k]; if (pts[k] > hi) hi = pts[k]; }
    const float span = hi - lo < GRAPH_MIN_SPAN[i] / 4 ? GRAPH_MIN_SPAN[i] / 4 : hi - lo;
    const float mid = (hi + lo) / 2;
    float px = 0, py = 0;
    for (int k = n - 1, j = 0; k >= 0; --k, ++j) {
      const float sx = 3 + j * (rw - 9) / (float)(n - 1);
      const float sy = rh - 5 - (pts[k] - (mid - span / 2)) / span * (rh - 10);
      if (j) uiCanvas.line(px, py, sx, sy, 2.2f, SENSOR_COLORS[i]);
      px = sx; py = sy;
    }
    uiCanvas.disc(px, py, 3.4f, SENSOR_COLORS[i]);
  }
  canvasPush(rx, ry, rw, rh);
  sparkVersion[i] = historyVersion;
}
static void drawHomeMessage(const String& text, uint16_t color, float fade) {
  const int rx = 10, ry = 278, rw = 460, rh = 34;
  canvasClear(rw, rh, COL_BG);
  uiCanvas.roundRect(0, 0, rw, rh, 17, COL_CARD);
  uiCanvas.outline(0, 0, rw, rh, 17, COL_EDGE, COL_SHINE);
  const uint16_t tc = blend565(COL_CARD, COL_TEXT, fade), dc = blend565(COL_CARD, color, fade);
  uiCanvas.disc(20, 17, 6, dc);
  const int room = rw - 50;
  (void)room;
  canvasText(text.c_str(), 34, 7, 20, tc);
  canvasPush(rx, ry, rw, rh);
}

static void drawSensorCard(int i) {
  int x, y; cardRect(i, x, y);
  uiCard(x, y, CARD_W, CARD_H, 14);
  uiRound(x + 5, y + 16, 5, CARD_H - 32, 2, SENSOR_COLORS[i], COL_CARD);
  uiText(SENSOR_TAG(i), x + 18, y + 6, 2, SENSOR_COLORS[i], ALIGN_LEFT, COL_CARD);
  bool valid; float v = sensorValue((SensorId)i, valid);
  numAnim[i] = {v, v, v, 0, false, valid};
  drawCardNumber(i, numberText((SensorId)i, v, valid), true);
  uint16_t pc; String pt = pillText((SensorId)i, pc);
  pillDrawn[i] = pt + "/" + String(pc); pillAnim[i].active = false; pillAnim[i].to = pc; pillAnim[i].text = pt;
  drawPill(i, pt, pc);
  drawSpark(i);
}

void drawSensorHome() {
  tft.beginPage(); do {
  tft.fillScreen(COL_BG);
  drawTopBar(TR("Plants", "植物モニター"));
  for (int i = 0; i < SENSOR_COUNT; ++i) drawSensorCard(i);
  uint16_t mc; msgDrawn = homeMessage(mc); msgColor = mc; msgAt = 0;
  drawHomeMessage(msgDrawn, mc, 1);
  } while (tft.nextPage());
}

// Called 20 times a second. Soil follows the probe directly; the SCD40 values
// (new every 5 s) glide for 0.12 s. Pills / the message fade when their words change.
void sensorHomeNewValues() {
  const uint32_t now = millis();
  for (int i = 0; i < SENSOR_COUNT; ++i) {
    bool valid; float v = sensorValue((SensorId)i, valid);
    NumAnim& a = numAnim[i];
    if (!valid || !a.valid || i == SENSOR_SOIL) {              // soil, or to / from "--": no glide
      a = {v, v, v, 0, false, valid};
      drawCardNumber(i, numberText((SensorId)i, v, valid), false);
    } else if (numberText((SensorId)i, v, true) != numberText((SensorId)i, a.to, true)) {
      a.from = a.active ? a.shown : a.to; a.to = v; a.t0 = now; a.active = true;
    }
    uint16_t pc; String pt = pillText((SensorId)i, pc);
    String key = pt + "/" + String(pc);
    if (key != pillDrawn[i]) {
      pillDrawn[i] = key;
      pillAnim[i] = {now, pillAnim[i].to, pc, pt, true};
    }
  }
  uint16_t mc; String m = homeMessage(mc);
  if (m != msgDrawn || mc != msgColor) { msgDrawn = m; msgColor = mc; msgAt = now; }
}

// One animation frame (called from loop). Each region is sent only when it changed.
void sensorHomeTick() {
  const uint32_t now = millis();
  for (int i = 0; i < SENSOR_COUNT; ++i) {
    NumAnim& a = numAnim[i];
    if (a.active && (int32_t)(now - a.t0) >= 0) {
      const float t = (now - a.t0) / (float)NUM_ANIM_MS;
      a.shown = a.from + (a.to - a.from) * easeOut(t);
      if (t >= 1) { a.shown = a.to; a.active = false; }
      drawCardNumber(i, numberText((SensorId)i, a.shown, true), false);
    }
    PillAnim& p = pillAnim[i];
    if (p.active) {
      const float t = (now - p.t0) / (float)PILL_ANIM_MS;
      drawPill(i, p.text, blend565(COL_CARD, p.to, t < 0.25f ? 0.25f : t));
      if (t >= 1) { p.active = false; drawPill(i, p.text, p.to); }
    }
    if (sparkVersion[i] != historyVersion) drawSpark(i);
  }
  if (msgAt) {
    const float t = (now - msgAt) / (float)MSG_ANIM_MS;
    drawHomeMessage(msgDrawn, msgColor, t > 1 ? 1 : t);
    if (t >= 1) msgAt = 0;
  }
}
bool sensorCardHit(int x, int y, int& which) {
  for (int i = 0; i < SENSOR_COUNT; ++i) {
    int cx, cy; cardRect(i, cx, cy);
    if (x >= cx && x < cx + CARD_W && y >= cy && y < cy + CARD_H) { which = i; return true; }
  }
  return false;
}
void sensorCardPressed(int i) { int x, y; cardRect(i, x, y); tapRing(x, y, CARD_W, CARD_H, 12, SENSOR_COLORS[i]); }
#endif   // HAS_SENSORS

#if HAS_SOUND
// ===========================================================================
// Sound board home
// ===========================================================================
#define NC_X 10
#define NC_Y 44
#define NC_W 460
#define NC_H 128
#define RL_X 10
#define RL_Y 180
#define RL_W 280
#define RL_H 132
#define MC_X 298
#define MC_Y 180
#define MC_W 172
#define MC_H 82
#define RB_X 298
#define RB_Y 270
#define RB_W 172
#define RB_H 42
#define CONF_X (NC_X + 16)
#define CONF_Y (NC_Y + 98)
#define CONF_W 300
#define CONF_H 14

// Recently heard (newest first).
struct Heard { char time[6]; int8_t label; };
static Heard heard[3];
static int heardN = 0;
static int8_t heardLast = -1; static uint32_t heardLastAt = 0;
static uint32_t heardSlideAt = 0;               // slide-in of the newest row

static String nameDrawn; static uint32_t nameFadeAt = 0; static String nameText; static uint16_t nameColor = COL_LABEL;
static int confShown = 0, confTarget = 0; static String confTextDrawn;
static float micShown[4]; static int micDrawnH[4]; static uint16_t micDrawnC[4];
static String micWordDrawn;
static const uint16_t NAME_FADE_MS = 100, SLIDE_MS = 320;

// What the big card says right now: name, colour, line under it, bar (0..100 or -1).
static void soundNow(String& name, uint16_t& color, String& sub, int& bar) {
  String t; uint16_t c;
  insectText(t, c, false, (NC_W - 40) * 20 / 24);   // maybe-lists sized for 24 px
  if (t.startsWith("音: ")) t = t.substring(strlen("音: "));
  name = t; color = c == COL_LABEL ? COL_LABEL : c; bar = -1;
  if (!soundRunning) { sub = soundArmed ? soundStatusShown() : String(TR("Mic starts after Bluetooth", "Bluetoothの後にマイク起動")); return; }
  if (insectLabel < 0) { sub = TR("Collecting the first second of sound", "最初の1秒を集めています"); return; }
  if (t.startsWith("Mosquito") || t.startsWith("Housefly")) { sub = TR("Wing-beat detector (test)", "羽音の検出（テスト中）"); return; }
  if (insectLabel == 0 && insectMaybeN) {
    for (int n = insectMaybeN; n >= 1; --n) {
      String m;
      for (int i = 0; i < n; ++i) { if (i) m += TR("/", "・"); m += TR(insectNames[insectMaybe[i]], insectNamesJa[insectMaybe[i]]); }
      if (n < insectMaybeN) m += TR("+", "他");
      m += TR("?", " かも");
      name = m;
      if (canvasTextWidth(m.c_str(), 20) <= NC_W - 32) break;   // drawn at 32 / 24 / 20 px, whichever fits
    }
    color = COL_WARN;
    sub = TR("Not sure yet - these sound alike", "まだ確定できません（よく似た音の候補）");
    return;
  }
  if (insectLabel == 0) { sub = TR("Listening", "聞いています"); return; }     // no bar: an empty one looked like a stripe
  bar = (int)(insectConf * 100 + 0.5f);
  sub = insectIsInsect(insectLabel) ? "" : TR("Not an insect", "虫ではない音");
}

static void drawNameRow(const String& name, uint16_t color, float fade) {
  const int rx = NC_X + 10, ry = NC_Y + 38, rw = NC_W - 20, rh = 48;
  canvasClear(rw, rh, COL_CARD);
  int px = 48;
  { while (px > 20 && canvasTextWidth(name.c_str(), px) > rw - 12) px = px == 48 ? 32 : px == 32 ? 24 : 20; }
  canvasText(name.c_str(), 6, (rh - px) / 2 - (px == 48 && uiIsAscii(name.c_str()) ? 5 : 0), px, blend565(COL_CARD, color, fade));
  canvasPush(rx, ry, rw, rh);
}
static void drawConfText(int pct, const String& sub, int bar) {
  String t = bar >= 0 && sub.length() == 0 ? String(TR("Sure ", "確信度 ")) + String(pct) + "%" : sub;
  if (t == confTextDrawn) return;
  confTextDrawn = t;
  const bool withBar = bar >= 0;
  const int rx = withBar ? CONF_X + CONF_W + 8 : CONF_X, ry = NC_Y + 90, rw = NC_X + NC_W - 10 - rx, rh = 28;
  canvasClear(rw, rh, COL_CARD);
  int px = withBar ? 24 : 20;
  if (canvasTextWidth(t.c_str(), px) > rw - 4) px = 20;
  canvasText(t.c_str(), withBar ? rw - 4 - canvasTextWidth(t.c_str(), px) : 0, (rh - px) / 2, px, withBar && sub.length() == 0 ? COL_TEXT : COL_LABEL);
  canvasPush(rx, ry, rw, rh);
}
static int confDrawnW = -1;
// Fill w of CONF_W; only columns from..to are sent.
static void confBarPush(int w, int from, int to) {
  if (from < 0) from = 0;
  if (to > CONF_W) to = CONF_W;
  if (to <= from) return;
  canvasClear(CONF_W, CONF_H, COL_CARD);
  uiCanvas.roundRect(0, 0, CONF_W, CONF_H, CONF_H / 2, COL_GRID);
  if (w > 0) uiCanvas.roundRect(0, 0, w < CONF_H ? CONF_H : w, CONF_H, CONF_H / 2, COL_OK);
  tft.push(uiCanvas, from, 0, to - from, CONF_H, CONF_X + from, CONF_Y);
}
static void confRowClear() {                 // bar <-> text: the whole row, so nothing is left over
  tft.fillRect(CONF_X, NC_Y + 90, NC_X + NC_W - 10 - CONF_X, 28, COL_CARD);
  confTextDrawn = "~";
}
static void drawConfBar(int bar) {          // eased fill; bar < 0 = no bar
  if (bar < 0) {
    if (confDrawnW != -1) { confRowClear(); confDrawnW = -1; }
    return;
  }
  if (confDrawnW < 0) { confRowClear(); confDrawnW = 0; confBarPush(0, 0, CONF_W); }
  const int target = bar * (CONF_W - 4) / 100;
  int w = confDrawnW + (target - confDrawnW) / 3;
  if (w == confDrawnW && w != target) w += target > w ? 1 : -1;
  if (w != confDrawnW) confBarPush(w, (w < confDrawnW ? w : confDrawnW) - CONF_H, (w > confDrawnW ? w : confDrawnW) + CONF_H);
  confDrawnW = w;
}

static void drawHeardRow(int k, int dx, float fade) {
  const int rx = RL_X + 8, ry = RL_Y + 34 + k * 31, rw = RL_W - 16, rh = 30;
  canvasClear(rw, rh, COL_CARD);
  if (k < heardN) {
    const Heard& h = heard[k];
    const uint16_t kind = insectIsInsect(h.label) ? COL_LIME : COL_TEMP;      // insect / other sound
    const uint16_t tc = blend565(COL_CARD, COL_HUM, fade);
    const uint16_t nc = blend565(COL_CARD, COL_TEXT, fade);
    uiCanvas.disc(71.5f + dx, 15.5f, 4.5f, blend565(COL_CARD, kind, fade));
    canvasText(h.time, 6 + dx, 5, 20, tc);
    const char* nm = TR(insectNames[h.label], insectNamesJa[h.label]);
    const int px = canvasTextWidth(nm, 24) <= rw - 84 ? 24 : 20;      // long names one size smaller
    canvasText(nm, 82 + dx, (rh - px) / 2, px, nc);
  } else if (k == 0) {
    canvasText(TR("Nothing yet", "まだありません"), 6, 5, 20, COL_LABEL);
  }
  canvasPush(rx, ry, rw, rh);
}
static void heardPush(int label) {
  for (int k = 2; k > 0; --k) heard[k] = heard[k - 1];
  if (rtcClockOk) snprintf(heard[0].time, 6, "%02u:%02u", rtcH, rtcM); else strcpy(heard[0].time, "--:--");
  heard[0].label = (int8_t)label;
  if (heardN < 3) ++heardN;
  heardLast = label; heardLastAt = millis();
}
// A result counts as "heard" once it has been shown; the same sound again
// within a minute is not repeated.
static void heardUpdate() {
  if (!soundRunning || insectLabel <= 0) return;
  if (insectLabel == heardLast && millis() - heardLastAt < 60000UL) return;
  heardPush(insectLabel);
  if (currentScreen == SCREEN_HOME) {
    for (int k = 1; k < 3; ++k) drawHeardRow(k, 0, 1);      // older rows move down at once
    heardSlideAt = millis();                                  // the new one slides in
  }
}

static void micWord(String& w, uint16_t& c) {
  if (soundFault) { w = TR("Fault", "異常"); c = COL_BAD; }
  else if (soundRunning && millis() - soundLastData < 1000) { w = TR("On", "動作中"); c = COL_OK; }
  else if (soundStartPending || soundRetryAt || !soundArmed) { w = TR("Starting", "起動中"); c = COL_WARN; }
  else { w = TR("Off", "停止"); c = COL_BAD; }
}
#define MB_Y (MC_Y + 34)
#define MB_H 38
static const uint16_t MIC_COLORS[4] = {COL_CYAN, COL_LIME, COL_AMBER, COL_MAGENTA};   // as on the recorder screen
#define MB_W 32
// Rows from..to of one level bar (soft track with a rounded coloured fill).
static void micBarPush(int ch, int h, uint16_t c, int from, int to) {
  if (from < 0) from = 0;
  if (to > MB_H) to = MB_H;
  if (to <= from) return;
  canvasClear(MB_W, MB_H, COL_CARD);
  uiCanvas.roundRect(0, 0, MB_W, MB_H, 7, COL_GRID);
  if (h > 0) uiCanvas.roundRect(0, MB_H - h, MB_W, h, 7, c);
  tft.push(uiCanvas, 0, from, MB_W, to - from, MC_X + 12 + ch * 39, MB_Y + from);
}
static void drawMics(bool force) {
  const bool live = soundRunning && !soundFault && millis() - soundLastData < 1000;
  const uint32_t now = millis();
  for (int ch = 0; ch < 4; ++ch) {
    if (force) { micDrawnH[ch] = 0; micDrawnC[ch] = MIC_COLORS[ch]; micShown[ch] = 0; }
    const float target = live ? constrain((soundDb[ch] + 90) / 90.0f, 0.0f, 1.0f) : 0;
    micShown[ch] += (target - micShown[ch]) * (target > micShown[ch] ? 0.6f : 0.18f);   // fast up, slow down
    const int h = (int)(micShown[ch] * MB_H + 0.5f);
    const bool clipped = live && soundClipUntil[ch] && (int32_t)(soundClipUntil[ch] - now) > 0;
    const uint16_t c = clipped ? COL_BAD : MIC_COLORS[ch];
    const int was = micDrawnH[ch], hi = h > was ? h : was, lo = h < was ? h : was;
    if (force || c != micDrawnC[ch] || (lo < 14 && hi != lo)) micBarPush(ch, h, c, 0, MB_H);
    else if (h != was) micBarPush(ch, h, c, MB_H - hi, MB_H - lo + 7);       // changed rows + the rounded top
    micDrawnH[ch] = h; micDrawnC[ch] = c;
  }
  String w; uint16_t c; micWord(w, c);
  String key = w + "/" + String(c);
  if (force || key != micWordDrawn) {
    micWordDrawn = key;
    canvasClear(84, 24, COL_CARD);
    canvasText(w.c_str(), 84 - canvasTextWidth(w.c_str(), 20), 2, 20, c);
    canvasPush(MC_X + MC_W - 96, MC_Y + 6, 84, 24);
  }
}
static void drawRecordButton(uint16_t fill) {
  const char* t = TR("Record", "録音する");
  const int x = (RB_W - 28 - canvasTextWidth(t, 24)) / 2;
  canvasClear(RB_W, RB_H, COL_BG);
  uiCanvas.roundRect(0, 0, RB_W, RB_H, 21, fill);
  uiCanvas.disc(x + 9, RB_H / 2.0f, 8, COL_REC);
  canvasText(t, x + 28, 9, 24, COL_DARK);
  canvasPush(RB_X, RB_Y, RB_W, RB_H);
}
bool recordButtonHit(int x, int y) { return x >= RB_X - 4 && x < RB_X + RB_W + 4 && y >= RB_Y - 6; }
void recordButtonPressed() { drawRecordButton(COL_TEXT); }

void drawSoundHome() {
  tft.beginPage(); do {
  tft.fillScreen(COL_BG);
  drawTopBar(TR("Insects", "虫の音モニター"));
  uiCard(NC_X, NC_Y, NC_W, NC_H, 14);
  uiText(TR("Hearing now", "いま聞こえる音"), NC_X + 16, NC_Y + 10, 2, COL_HUM, ALIGN_LEFT, COL_CARD);
  String sub; int bar;
  soundNow(nameText, nameColor, sub, bar);
  nameDrawn = nameText + "/" + String(nameColor); nameFadeAt = 0;
  drawNameRow(nameText, nameColor, 1);
  confDrawnW = -1; confTextDrawn = "~";
  drawConfBar(bar); if (bar >= 0) { while (confDrawnW != bar * (CONF_W - 4) / 100) drawConfBar(bar); }
  drawConfText(bar, sub, bar);
  uiCard(RL_X, RL_Y, RL_W, RL_H, 14);
  uiText(TR("Heard recently", "最近聞こえた音"), RL_X + 14, RL_Y + 8, 2, COL_CO2, ALIGN_LEFT, COL_CARD);
  for (int k = 0; k < 3; ++k) drawHeardRow(k, 0, 1);
  heardSlideAt = 0;
  uiCard(MC_X, MC_Y, MC_W, MC_H, 14);
  uiText(TR("Mics", "マイク"), MC_X + 14, MC_Y + 8, 2, COL_TEMP, ALIGN_LEFT, COL_CARD);
  micWordDrawn = "";
  drawMics(true);
  drawRecordButton(COL_HUM);
  } while (tft.nextPage());
}

// One animation frame for the sound home (called about every 30 ms).
void soundHomeTick() {
  heardUpdate();
  if (currentScreen != SCREEN_HOME) return;
  const uint32_t now = millis();
  String name, sub; uint16_t color; int bar;
  soundNow(name, color, sub, bar);
  String key = name + "/" + String(color);
  if (key != nameDrawn) { nameDrawn = key; nameText = name; nameColor = color; nameFadeAt = now; }
  if (nameFadeAt) {                                 // 3 fade steps: 40 %, 70 %, 100 %
    static int stepDrawn = -1;
    const float t = (now - nameFadeAt) / (float)NAME_FADE_MS;
    const int step = t >= 1 ? 2 : t >= 0.5f ? 1 : 0;
    if (step != stepDrawn || t >= 1) { drawNameRow(nameText, nameColor, step == 0 ? 0.4f : step == 1 ? 0.7f : 1.0f); stepDrawn = step; }
    if (t >= 1) { nameFadeAt = 0; stepDrawn = -1; }
  }
  drawConfBar(bar);
  const int pct = confDrawnW < 0 ? 0 : (confDrawnW * 100 + (CONF_W - 4) / 2) / (CONF_W - 4);
  drawConfText(bar >= 0 && confDrawnW >= 0 ? pct : bar, sub, bar);
  if (heardSlideAt) {                               // 8 positions, eased
    static int posDrawn = -1;
    const float t = (now - heardSlideAt) / (float)SLIDE_MS;
    const int pos = t >= 1 ? 8 : (int)(easeOut(t) * 8);
    if (pos != posDrawn) { const float e = pos / 8.0f; drawHeardRow(0, (int)((1 - e) * 70), e); posDrawn = pos; }
    if (t >= 1) { heardSlideAt = 0; posDrawn = -1; }
  }
  drawMics(false);
}
#endif   // HAS_SOUND

// ===========================================================================
// Screen speed (SPI clock) - saved in EEPROM, self-test from a long press on the title
// ===========================================================================
#define TFT_SPEED_ADDR  0       // EEPROM: magic 0xA5, then the MHz value
static const uint8_t TFT_SPEEDS[] = {8, 12, 16, 20, 24};
static uint8_t tftMHz = 8;
static uint8_t loadTftMHz() {
  if (EEPROM.read(TFT_SPEED_ADDR) != 0xA5) return 8;
  uint8_t m = EEPROM.read(TFT_SPEED_ADDR + 1);
  for (uint8_t s : TFT_SPEEDS) if (s == m) return m;
  return 8;
}
static void saveTftMHz(uint8_t m) {
  if (EEPROM.read(TFT_SPEED_ADDR) != 0xA5) EEPROM.write(TFT_SPEED_ADDR, 0xA5);
  if (EEPROM.read(TFT_SPEED_ADDR + 1) != m) EEPROM.write(TFT_SPEED_ADDR + 1, m);
}
void serviceBackground();   // keeps sound / Bluetooth running while a test screen waits

// 0 = left (looks fine), 1 = right (garbled), -1 = no tap within ms.
bool readTouch(int& x, int& y);
static int waitSide(uint32_t ms) {
  const uint32_t t0 = millis();
  bool wasDown = true;   // wait for the finger from the previous tap to lift
  while (millis() - t0 < ms) {
    int x, y;
    const bool down = readTouch(x, y);
    if (down && !wasDown) { while (readTouch(x, y)) { serviceBackground(); delay(5); } return x < SCREEN_W / 2 ? 0 : 1; }
    wasDown = down;
    serviceBackground();
    delay(10);
  }
  return -1;
}
static void drawSpeedPattern(uint8_t mhz) {
  tft.beginPage(); do {
  tft.fillScreen(COL_BG);
  static const uint16_t bars[] = {0xF800, 0x07E0, 0x001F, 0xFFE0, 0x07FF, 0xF81F, 0xFFFF, COL_SOIL};
  for (int k = 0; k < 8; ++k) tft.fillRect(k * 60, 0, 60, 60, bars[k]);
  for (int y = 64; y < 120; y += 2) tft.drawFastHLine(0, y, SCREEN_W, COL_TEXT);    // fine lines garble first
  for (int x = 0; x < SCREEN_W; x += 4) tft.drawFastVLine(x, 120, 30, COL_TEXT);
  uiText(String(mhz) + " MHz", SCREEN_W / 2, 158, 4, COL_TEXT, ALIGN_CENTER);
  uiRound(10, 210, 225, 100, 14, COL_OK, COL_BG);
  uiRound(245, 210, 225, 100, 14, COL_BAD, COL_BG);
  uiText(TR("Looks clean", "きれい"), 122, 245, 3, COL_DARK, ALIGN_CENTER, COL_OK);
  uiText(TR("Garbled", "乱れている"), 357, 245, 3, COL_DARK, ALIGN_CENTER, COL_BAD);
  } while (tft.nextPage());
}
void showHome();
static void runSpeedTest() {
  tft.setSpeed(8000000UL);
  tft.beginPage(); do {
  tft.fillScreen(COL_BG);
  uiText(TR("Screen speed test", "画面速度テスト"), SCREEN_W / 2, 20, 3, COL_TEXT, ALIGN_CENTER);
  const char* lines[] = {
    TR("The screen is drawn faster and faster.", "画面をだんだん速く描きます。"),
    TR("Each time, tap LEFT if it looks clean,", "毎回、きれいなら 左半分 をタップ、"),
    TR("tap RIGHT if it is garbled.", "乱れていたら 右半分 をタップ。"),
    TR("No tap for 10 s = garbled.", "10秒触らないと「乱れ」になります。"),
    TR("Tap anywhere to start.", "どこかをタップして開始。")};
  for (int k = 0; k < 5; ++k) uiText(lines[k], 24, 76 + k * 40, 2, k == 4 ? COL_OK : COL_TEXT);
  } while (tft.nextPage());
  if (waitSide(30000) < 0) { showHome(); return; }
  uint8_t best = 8;
  for (uint8_t s : TFT_SPEEDS) {
    tft.setSpeed((uint32_t)s * 1000000UL);
    drawSpeedPattern(s);
    if (waitSide(10000) != 0) break;
    best = s;
  }
  tftMHz = best;
  tft.setSpeed((uint32_t)best * 1000000UL);
  saveTftMHz(best);
  Serial.print("TFT: speed test chose "); Serial.print(best); Serial.println(" MHz (saved)");
  tft.beginPage(); do {
  tft.fillScreen(COL_BG);
  uiText(TR("Saved", "保存しました"), SCREEN_W / 2, 110, 3, COL_OK, ALIGN_CENTER);
  uiText(String(best) + " MHz", SCREEN_W / 2, 150, 4, COL_TEXT, ALIGN_CENTER);
  uiText(TR("Hold the screen during power-up to go back to 8 MHz", "起動中に画面を押し続けると8MHzに戻ります"), SCREEN_W / 2, 210, 2, COL_LABEL, ALIGN_CENTER);
  } while (tft.nextPage());
  const uint32_t t0 = millis();
  while (millis() - t0 < 2500) { serviceBackground(); delay(10); }
  showHome();
}

// JP48 text (big insect names): every string that can appear in the big name row.
// (make_font.py builds the 48 px font only from lines that contain the word JP48)
static const char* const BIG_NAMES_JP48[] = {"虫なし", "準備中", "マイク起動中", "マイク停止", "かも", "・", "他", "？"};
