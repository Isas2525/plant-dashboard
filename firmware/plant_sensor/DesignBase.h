#pragma once
// DesignBase.h - colours, off-screen drawing helpers, the top bar and buttons
// shared by the design A screens (DesignA.h).
// Original header of DesignA.h:
// DesignA.h - "soft cards" screens for both boards, the small animations, and
// the screen-speed self-test.
//
// All shapes and letters have soft edges (SmoothCanvas.h).
// The ILI9488 takes 3 bytes per pixel over SPI, so a whole screen is 460 KB
// (~0.46 s at 8 MHz). Animations therefore only ever redraw small regions:
// each frame is composed off-screen in uiCanvas (480 x 48) and sent as one
// block, so nothing flickers and a frame costs 10-60 KB.

// COL_BG, COL_CARD, COL_GRID and COL_EDGE are "key" colours: the display driver shows
// the colour clouds of uiBackdrop() there, mixed with a little white (see-through glass).
#define COL_CARD   0x2227
#define COL_EDGE   0x5C4F   // thin light line around a card
#define COL_SHINE  0x8DD5   // its brighter top edge, like light on glass
#define COL_DARK   0x0903   // text on coloured pills
#define COL_PRESS  0x3A4B   // card while a finger is on it
#define COL_REC    0xE987   // the red dot on the record button

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
// Same colours as the glass design of the phone app, a little deeper for this panel.
static void uiBackdrop() {
  static const uint16_t keys[5] = {COL_BG, COL_CARD, COL_GRID, COL_EDGE, COL_SHINE};
  static const uint8_t white[5] = {0, 20, 52, 74, 128};         // of 256
  static const uint8_t base[3] = {8, 30, 26};
#if HAS_SOUND
  static const TFT_ILI9488::Cloud clouds[] = {{60, 20, 300, 10, 82, 94}, {470, 60, 260, 62, 44, 138},
                                              {150, 340, 260, 10, 84, 54}, {480, 330, 190, 116, 46, 48}};
#else
  static const TFT_ILI9488::Cloud clouds[] = {{30, 10, 300, 8, 88, 48}, {470, 60, 270, 8, 70, 112},
                                              {210, 350, 250, 66, 46, 138}, {490, 330, 180, 108, 64, 14}};
#endif
  tft.setBackdrop(keys, white, base, clouds, 4);
}
// Rounded box on a page, or directly on the display (up to 48 px tall) over colour `under`.
static void uiRound(int x, int y, int w, int h, int r, uint16_t color, uint16_t under) {
  if (tft.composing()) { tft.page.roundRect(x, y, w, h, r, color); return; }
  if (h > 48) { tft.fillRect(x, y, w, h, color); return; }
  canvasClear(w, h, under);
  uiCanvas.roundRect(0, 0, w, h, r, color);
  canvasPush(x, y, w, h);
}
// A see-through card with a thin light edge.
static void uiCard(int x, int y, int w, int h, int r, uint16_t fill = COL_CARD) {
  if (tft.composing()) {
    tft.page.roundRect(x, y, w, h, r, fill);
    tft.page.outline(x, y, w, h, r, COL_EDGE, COL_SHINE);
  } else if (h <= 48) {
    canvasClear(w, h, COL_BG);
    uiCanvas.roundRect(0, 0, w, h, r, fill);
    uiCanvas.outline(0, 0, w, h, r, COL_EDGE, COL_SHINE);
    canvasPush(x, y, w, h);
  } else tft.fillRect(x, y, w, h, fill);
}
static uint16_t blend565(uint16_t a, uint16_t b, float t) {   // t = 0 -> a, 1 -> b
  if (t <= 0) return a;
  if (t >= 1) return b;
  int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
  int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
  return (uint16_t)(((int)(ar + (br - ar) * t) << 11) | ((int)(ag + (bg - ag) * t) << 5) | (int)(ab + (bb - ab) * t));
}
static float easeOut(float t) { if (t >= 1) return 1; t = 1 - t; return 1 - t * t * t; }

// Text in the canvas: 20 / 24 / 48 px (32 is drawn as 24).
static const JPFont& uiJpFont(int px) { return px >= 48 ? JP48 : px >= 24 ? JP24 : JP20; }
static int canvasTextWidth(const char* s, int px) { return uiFontTextWidth(s, uiJpFont(px)); }
// y is the top of a px-tall line box.
static void canvasText(const char* s, int x, int y, int px, uint16_t color) {
  const JPFont& f = uiJpFont(px);
  uiDrawGlyphs(uiCanvas, x, y + (px - f.px) / 2, s, f, color);
}
// Big number, baseline at y. Returns the width.
static int canvasNumber(const char* s, int x, int baseline, uint16_t color) {
  uiDrawGlyphs(uiCanvas, x, baseline - JP48.baseline, s, JP48, color);
  return uiFontTextWidth(s, JP48);
}

// ---------------------------------------------------------------------------
// Top bar: title, language pill, status icons (clock, SD, Bluetooth), date, time
// ---------------------------------------------------------------------------
#define TB_LANG_X   196
#define TB_LANG_Y   7
#define TB_LANG_W   44
#define TB_LANG_H   26
#define TB_ICON_X   250            // clock, SD, BT icons, 22 px apart
#define TB_DATE_R   408            // date right edge
#define TB_TIME_R   473            // time right edge
static uint16_t tbIconDrawn[3] = {1, 1, 1};
static char tbTimeDrawn[16] = "";

static uint16_t tbClockColor() { return !rtcClockOk ? COL_BAD : rtcUsingBoard || rtcGuess || rtcBattery == BAT_LOW ? COL_WARN : COL_OK; }
static uint16_t tbSdColor() {
  if (!sdReady) return COL_BAD;
  if (HAS_SENSORS && !recordStarted) return COL_LABEL;
  return COL_OK;
}
uint8_t phoneLinkState();
static uint16_t tbBtColor() { uint8_t p = phoneLinkState(); return p == 2 ? COL_OK : p == 1 ? COL_LABEL : COL_BAD; }

static void iconClock(SmoothCanvas& g, uint16_t c) {
  g.ring(10, 11, 7.6f, 1.8f, c);
  g.line(10, 6.8f, 10, 11, 1.8f, c); g.line(10, 11, 13, 12.6f, 1.8f, c);
}
static void iconSd(SmoothCanvas& g, uint16_t c) {
  static const float p[][2] = {{7.6f, 2.8f}, {15, 2.8f}, {15, 19.2f}, {4, 19.2f}, {4, 6.4f}, {7.6f, 2.8f}};
  for (int k = 0; k < 5; ++k) g.line(p[k][0], p[k][1], p[k + 1][0], p[k + 1][1], 1.7f, c);
  for (int k = 0; k < 3; ++k) g.line(8 + 2.2f * k, 6, 8 + 2.2f * k, 8.6f, 1.3f, c);
}
static void iconBt(SmoothCanvas& g, uint16_t c) {
  static const float p[][2] = {{5, 7}, {14.4f, 15.2f}, {10, 19.4f}, {10, 2.6f}, {14.4f, 6.8f}, {5, 15}};
  for (int k = 0; k < 5; ++k) g.line(p[k][0], p[k][1], p[k + 1][0], p[k + 1][1], 1.7f, c);
}
static void drawTopIcon(int k, uint16_t c) {
  canvasClear(20, 22, COL_BG);
  if (k == 0) iconClock(uiCanvas, c); else if (k == 1) iconSd(uiCanvas, c); else iconBt(uiCanvas, c);
  canvasPush(TB_ICON_X + k * 22, 9, 20, 22);
  tbIconDrawn[k] = c;
}
static const char* weekdayJa(int w) { static const char* d[] = {"日", "月", "火", "水", "木", "金", "土"}; return d[w % 7]; }
static const char* weekdayEn(int w) { static const char* d[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"}; return d[w % 7]; }
static int weekdayOf(int y, int m, int d) {           // 0 = Sunday (Sakamoto)
  static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (m < 3) y -= 1;
  return (y + y / 4 - y / 100 + y / 400 + t[(m - 1) % 12] + d) % 7;
}
void drawTopTime(bool force) {
  char key[16];
  if (rtcClockOk) snprintf(key, sizeof key, "%02u:%02u/%u/%u", rtcH, rtcM, rtcMon, rtcDay);
  else strcpy(key, "--");
  if (!force && strcmp(key, tbTimeDrawn) == 0) return;
  strcpy(tbTimeDrawn, key);
  const int x0 = TB_ICON_X + 3 * 22, w = SCREEN_W - x0 - 4;
  canvasClear(w, 30, COL_BG);
  char t[8] = "--:--";
  if (rtcClockOk) snprintf(t, sizeof t, "%02u:%02u", rtcH, rtcM);
  const int tx = TB_TIME_R - x0 - canvasTextWidth(t, 24);
  canvasText(t, tx, 2, 24, COL_TEXT);
  if (rtcClockOk && rtcYear >= 2000) {
    char d[24];
    const int wd = weekdayOf(rtcYear, rtcMon, rtcDay);
    if (uiLang == LANG_JA) snprintf(d, sizeof d, "%u/%u(%s)", rtcMon, rtcDay, weekdayJa(wd));
    else snprintf(d, sizeof d, "%u/%u", rtcMon, rtcDay);
    (void)weekdayEn;
    const int dw = canvasTextWidth(d, 20);
    canvasText(d, tx - 8 - dw, 5, 20, COL_LABEL);
  }
  canvasPush(x0, 5, w, 30);
}
static void drawLangPill() {
  uiCard(TB_LANG_X, TB_LANG_Y, TB_LANG_W, TB_LANG_H, 13);
  uiText(uiLang == LANG_JA ? "EN" : "JP", TB_LANG_X + TB_LANG_W / 2, TB_LANG_Y + 3, 2, COL_TEXT, ALIGN_CENTER, COL_CARD);
}
static bool langHit(int x, int y) { return x >= TB_LANG_X - 6 && x < TB_LANG_X + TB_LANG_W + 6 && y < HOME_TOP; }
static void drawTopBar(const char* title) {
  uiText(title, 14, 8, 3, COL_TEXT);
  drawLangPill();
  drawTopIcon(0, tbClockColor()); drawTopIcon(1, tbSdColor()); drawTopIcon(2, tbBtColor());
  drawTopTime(true);
}
// Called often: redraws only an icon whose state changed, the SD pulse, the time.
static void updateTopBar() {
  const uint16_t want[3] = {tbClockColor(), tbSdColor(), tbBtColor()};
  for (int k = 0; k < 3; ++k) {
    uint16_t c = want[k];
    if (k == 1 && uiLogPulseAt) {                          // saved to SD: bright, then back
      const uint32_t age = millis() - uiLogPulseAt;
      if (age < 900) c = blend565(COL_TEXT, want[1], easeOut(age / 900.0f));
      else uiLogPulseAt = 0;
    }
    if (c != tbIconDrawn[k]) drawTopIcon(k, c);
  }
  drawTopTime(false);
}

// Back button on the detail screens.
static void drawBackPill(uint16_t fill) {
  const char* t = TR("‹ Back", "‹ 戻る");
  canvasClear(BACK_W, BACK_H - 2, COL_BG);
  uiCanvas.roundRect(0, 0, BACK_W, BACK_H - 2, 15, fill);
  uiCanvas.outline(0, 0, BACK_W, BACK_H - 2, 15, COL_EDGE, COL_SHINE);
  canvasText(t, (BACK_W - canvasTextWidth(t, 20)) / 2, (BACK_H - 2 - 20) / 2, 20, COL_TEXT);
  canvasPush(BACK_X, BACK_Y + 1, BACK_W, BACK_H - 2);
}

// Instant feedback the moment a finger lands: an outline in the card's accent.
static void tapRing(int x, int y, int w, int h, int r, uint16_t c) {
  x -= 2; y -= 2; w += 4; h += 4; r += 2;
  tft.fillRect(x + r, y, w - 2 * r, 2, c); tft.fillRect(x + r, y + h - 2, w - 2 * r, 2, c);
  tft.fillRect(x, y + r, 2, h - 2 * r, c); tft.fillRect(x + w - 2, y + r, 2, h - 2 * r, c);
  for (int j = 0; j < r; ++j) for (int i = 0; i < r; ++i) {
    const float dx = r - i - 0.5f, dy = r - j - 0.5f, d = sqrtf(dx * dx + dy * dy);
    const uint8_t a = SmoothCanvas::level(1.5f - fabsf(d - (r - 1)));
    if (!a) continue;
    tft.dotOver(x + i, y + j, c, a, COL_BG); tft.dotOver(x + w - 1 - i, y + j, c, a, COL_BG);
    tft.dotOver(x + i, y + h - 1 - j, c, a, COL_BG); tft.dotOver(x + w - 1 - i, y + h - 1 - j, c, a, COL_BG);
  }
}

