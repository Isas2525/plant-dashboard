#pragma once
// DesignBase.h - colours, off-screen drawing helpers, the top bar and buttons
// shared by the design A screens (DesignA.h).
// Original header of DesignA.h:
// DesignA.h - "soft cards" screens for both boards, the small animations, and
// the screen-speed self-test.
//
// The ILI9488 takes 3 bytes per pixel over SPI, so a whole screen is 460 KB
// (~0.46 s at 8 MHz). Animations therefore only ever redraw small regions:
// each frame is composed off-screen in uiCanvas (480 x 48) and sent as one
// block, so nothing flickers and a frame costs 10-60 KB.
#include <Fonts/FreeSansBold24pt7b.h>

// COL_BG, COL_CARD, COL_GRID and COL_EDGE are "key" colours: the display driver shows
// the colour clouds of uiBackdrop() there, mixed with a little white (see-through glass).
#define COL_CARD   0x2227
#define COL_EDGE   0x5C4F   // thin light line around a card
#define COL_DARK   0x0903   // text on coloured pills
#define COL_PRESS  0x3A4B   // card while a finger is on it
#define COL_REC    0xE987   // the red dot on the record button

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
// Same colours as the glass design of the phone app, a little deeper for this panel.
static void uiBackdrop() {
  static const uint16_t keys[4] = {COL_BG, COL_CARD, COL_GRID, COL_EDGE};
  static const uint8_t white[4] = {0, 20, 52, 90};              // of 256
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
// A see-through card with a thin light edge.
static void uiCard(int x, int y, int w, int h, int r) {
  tft.fillRoundRect(x, y, w, h, r, COL_CARD);
  tft.drawRoundRect(x, y, w, h, r, COL_EDGE);
}
static uint16_t blend565(uint16_t a, uint16_t b, float t) {   // t = 0 -> a, 1 -> b
  if (t <= 0) return a;
  if (t >= 1) return b;
  int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
  int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
  return (uint16_t)(((int)(ar + (br - ar) * t) << 11) | ((int)(ag + (bg - ag) * t) << 5) | (int)(ab + (bb - ab) * t));
}
static float easeOut(float t) { if (t >= 1) return 1; t = 1 - t; return 1 - t * t * t; }

// Japanese glyphs into any GFX target at a font size: 20 / 24 / 32 / 48 px.
static const JPFont& uiJpFont(int px) { return px >= 48 ? JP48 : px >= 32 ? JP32 : px >= 24 ? JP24 : JP20; }
// Width of text in the "big" style: ASCII uses FreeSansBold24pt, Japanese JP48.
static int bigTextWidth(const char* s, int px) {
  if (uiIsAscii(s)) {
    int16_t x1, y1; uint16_t w, h;
    uiCanvas.setFont(&FreeSansBold24pt7b); uiCanvas.setTextSize(1);
    uiCanvas.getTextBounds(s, 0, 40, &x1, &y1, &w, &h);
    uiCanvas.setFont(NULL);
    return w + x1;
  }
  return uiFontTextWidth(s, uiJpFont(px));
}
// Draws text into the canvas: ASCII -> FreeSansBold24pt (baseline y + 0.83 h),
// Japanese -> JP font of px. y is the top of a px-tall line box.
static void canvasText(const char* s, int x, int y, int px, uint16_t color) {
  GFXcanvas16& c = uiCanvas;
  if (uiIsAscii(s) && px >= 32) {
    c.setFont(&FreeSansBold24pt7b); c.setTextSize(1); c.setTextColor(color);
    c.setCursor(x, y + px * 83 / 100); c.print(s); c.setFont(NULL);
  } else if (uiIsAscii(s)) {
    const int size = px >= 24 ? 3 : 2;
    c.setFont(NULL); c.setTextSize(size); c.setTextColor(color);
    c.setCursor(x, y + (px - 8 * size) / 2); c.print(s);
  } else {
    uiDrawGlyphs(c, x, y, s, uiJpFont(px), color);
  }
}
static int canvasTextWidth(const char* s, int px) {
  if (uiIsAscii(s) && px >= 32) return bigTextWidth(s, px);
  if (uiIsAscii(s)) return (int)strlen(s) * 6 * (px >= 24 ? 3 : 2);
  return uiFontTextWidth(s, uiJpFont(px));
}
// FreeSansBold24pt number into the canvas, baseline at y. Returns the width.
static int canvasNumber(const char* s, int x, int baseline, uint16_t color) {
  GFXcanvas16& c = uiCanvas;
  c.setFont(&FreeSansBold24pt7b); c.setTextSize(1); c.setTextColor(color);
  int16_t x1, y1; uint16_t w, h;
  c.getTextBounds(s, x, baseline, &x1, &y1, &w, &h);
  c.setCursor(x, baseline); c.print(s); c.setFont(NULL);
  return (x1 - x) + w;
}
static void canvasClear(int w, int h, uint16_t bg) { uiCanvas.fillRect(0, 0, w, h, bg); }
static void canvasPush(int x, int y, int w, int h) { tft.drawRGBBitmapStride(x, y, uiCanvas.getBuffer(), w, h, SCREEN_W); }

// ---------------------------------------------------------------------------
// Top bar: title, language pill, status icons (clock, SD, Bluetooth), date, time
// ---------------------------------------------------------------------------
#define TB_LANG_X   196
#define TB_LANG_Y   7
#define TB_LANG_W   44
#define TB_LANG_H   26
#define TB_ICON_X   250            // clock, SD, BT icons, 22 px apart
#define TB_DATE_R   408            // date right edge
#define TB_TIME_R   470            // time right edge
static uint16_t tbIconDrawn[3] = {1, 1, 1};
static char tbTimeDrawn[16] = "";

static uint16_t tbClockColor() { return !rtcClockOk ? COL_BAD : rtcUsingBoard ? COL_WARN : COL_OK; }
static uint16_t tbSdColor() {
  if (!sdReady) return COL_BAD;
  if (HAS_SENSORS && !recordStarted) return COL_LABEL;
  return COL_OK;
}
uint8_t phoneLinkState();
static uint16_t tbBtColor() { uint8_t p = phoneLinkState(); return p == 2 ? COL_OK : p == 1 ? COL_LABEL : COL_BAD; }

static void iconClock(Adafruit_GFX& g, int x, int y, uint16_t c) {
  g.drawCircle(x + 8, y + 9, 8, c); g.drawCircle(x + 8, y + 9, 7, c);
  g.drawFastVLine(x + 8, y + 4, 6, c); g.drawFastHLine(x + 8, y + 9, 5, c);
}
static void iconSd(Adafruit_GFX& g, int x, int y, uint16_t c) {
  g.drawLine(x + 1, y + 4, x + 4, y + 1, c); g.drawFastHLine(x + 4, y + 1, 9, c);
  g.drawFastVLine(x + 13, y + 1, 17, c); g.drawFastHLine(x + 1, y + 18, 13, c); g.drawFastVLine(x + 1, y + 4, 15, c);
  g.drawLine(x + 2, y + 4, x + 4, y + 2, c); g.drawFastVLine(x + 2, y + 4, 14, c); g.drawFastVLine(x + 12, y + 2, 16, c);
  for (int k = 0; k < 3; ++k) g.drawFastVLine(x + 6 + 2 * k, y + 3, 4, c);
}
static void iconBt(Adafruit_GFX& g, int x, int y, uint16_t c) {
  for (int d = 0; d < 2; ++d) {
    g.drawLine(x + 2 + d, y + 5, x + 11 + d, y + 13, c); g.drawLine(x + 11 + d, y + 13, x + 7 + d, y + 17, c);
    g.drawFastVLine(x + 7 + d, y + 1, 17, c); g.drawLine(x + 7 + d, y + 1, x + 11 + d, y + 5, c);
    g.drawLine(x + 11 + d, y + 5, x + 2 + d, y + 13, c);
  }
}
static void drawTopIcon(int k, uint16_t c) {
  canvasClear(20, 22, COL_BG);
  if (k == 0) iconClock(uiCanvas, 1, 1, c); else if (k == 1) iconSd(uiCanvas, 3, 1, c); else iconBt(uiCanvas, 3, 1, c);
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
  uiCanvas.setFont(&FreeSansBold12pt7b); uiCanvas.setTextSize(1); uiCanvas.setTextColor(COL_TEXT);
  int16_t x1, y1; uint16_t bw, bh;
  uiCanvas.getTextBounds(t, 0, 23, &x1, &y1, &bw, &bh);
  const int tx = (TB_TIME_R - x0) - (x1 + (int)bw);
  uiCanvas.setCursor(tx, 23); uiCanvas.print(t); uiCanvas.setFont(NULL);
  if (rtcClockOk && rtcYear >= 2000) {
    char d[24];
    const int wd = weekdayOf(rtcYear, rtcMon, rtcDay);
    if (uiLang == LANG_JA) snprintf(d, sizeof d, "%u/%u(%s)", rtcMon, rtcDay, weekdayJa(wd));
    else snprintf(d, sizeof d, "%u/%u", rtcMon, rtcDay);
    (void)weekdayEn;
    const int dw = canvasTextWidth(d, 20);
    canvasText(d, tx - 10 - dw, 5, 20, COL_LABEL);
  }
  canvasPush(x0, 5, w, 30);
}
static void drawLangPill() {
  uiCard(TB_LANG_X, TB_LANG_Y, TB_LANG_W, TB_LANG_H, 13);
  uiText(uiLang == LANG_JA ? "EN" : "JP", TB_LANG_X + TB_LANG_W / 2, TB_LANG_Y + 5, 2, COL_TEXT, ALIGN_CENTER, COL_CARD);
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
  tft.fillRoundRect(BACK_X, BACK_Y + 1, BACK_W, BACK_H - 2, 15, fill);
  uiText(TR("< BACK", "‹ 戻る"), BACK_X + BACK_W / 2, BACK_Y + 6, 2, COL_TEXT, ALIGN_CENTER, fill);
}

// Instant feedback the moment a finger lands: an outline in the card's accent.
static void tapRing(int x, int y, int w, int h, int r, uint16_t c) {
  tft.drawRoundRect(x - 2, y - 2, w + 4, h + 4, r + 2, c);
  tft.drawRoundRect(x - 1, y - 1, w + 2, h + 2, r + 1, c);
}

