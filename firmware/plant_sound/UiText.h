#pragma once
/*
  UiText.h - English / Japanese text for the TFT.

  TR("English", "日本語") picks the text for the current language.
  uiText() draws it: plain ASCII uses the display's built-in font (exactly as
  before), anything with Japanese uses the bitmap font in JPFont.h. Japanese
  text is composed offscreen and sent as one block, so it never flickers.

  JPFont.h only contains the characters this sketch uses. If you add new
  Japanese text, the font has to be regenerated (missing characters show as a
  small box).
*/
#include "JPFont.h"

#ifndef UI_MISSING_GLYPH
#define UI_MISSING_GLYPH()   // test builds count missing characters here
#endif
#ifndef UI_TEXT_OVERFLOW
#define UI_TEXT_OVERFLOW(s)  // test builds report text that doesn't fit
#endif

enum UiLang : uint8_t { LANG_EN = 0, LANG_JA = 1 };
static UiLang uiLang = LANG_JA;            // starts in Japanese at every power-on
#ifdef TR
#undef TR
#endif
#define TR(en, ja) (uiLang == LANG_JA ? (ja) : (en))

enum { ALIGN_LEFT = 0, ALIGN_CENTER = 1, ALIGN_RIGHT = 2 };

static bool uiIsAscii(const char* s) {
  for (; *s; s++) if ((uint8_t)*s >= 0x80) return false;
  return true;
}

// Next Unicode code point (BMP only) from a UTF-8 string.
static uint16_t uiNextCode(const char*& p) {
  uint8_t c = (uint8_t)*p++;
  if (c < 0x80) return c;
  if ((c & 0xE0) == 0xC0 && *p) {
    uint16_t v = (uint16_t)((c & 0x1F) << 6) | ((uint8_t)*p++ & 0x3F);
    return v;
  }
  if ((c & 0xF0) == 0xE0 && p[0] && p[1]) {
    uint16_t v = (uint16_t)((c & 0x0F) << 12) | (uint16_t)(((uint8_t)p[0] & 0x3F) << 6) | ((uint8_t)p[1] & 0x3F);
    p += 2;
    return v;
  }
  while (((uint8_t)*p & 0xC0) == 0x80) p++;   // skip anything longer
  return '?';
}

// Text sizes (chosen for easy reading):
//   size 2 = 16 px English / 20 px Japanese  (smallest text anywhere)
//   size 3 = 24 px,  size 4 = 32 px,  size 6 = 48 px (big numbers, English only)
static const JPFont& uiFontFor(uint8_t size) {
  return size <= 2 ? JP20 : (size == 3 ? JP24 : JP32);
}

static const JPGlyph* uiGlyph(const JPFont& f, uint16_t code) {
  int lo = 0, hi = (int)f.count - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    uint16_t c = f.glyphs[mid].code;
    if (c == code) return &f.glyphs[mid];
    if (c < code) lo = mid + 1; else hi = mid - 1;
  }
  return nullptr;
}

// JP32 only carries the characters drawn at size 4 (℃) to save memory; any
// other character falls back to the next smaller font, on the same baseline.
static const JPGlyph* uiFindGlyph(const JPFont& f, uint16_t code, const JPFont*& src) {
  src = &f;
  const JPGlyph* g = uiGlyph(f, code);
  if (!g && &f == &JP48) { src = &JP32; g = uiGlyph(JP32, code); }
  if (!g && (&f == &JP32 || src == &JP32)) { src = &JP24; g = uiGlyph(JP24, code); }
  if (!g && &f != &JP20) { src = &JP20; g = uiGlyph(JP20, code); }
  return g;
}

static int uiFontTextWidth(const char* s, const JPFont& f) {
  int w = 0;
  const JPFont* src;
  while (*s) {
    const JPGlyph* g = uiFindGlyph(f, uiNextCode(s), src);
    w += g ? g->adv : f.px / 2 + 1;
  }
  return w;
}

static int uiTextWidth(const char* s, uint8_t size) {
  if (uiIsAscii(s)) return (int)strlen(s) * 6 * size;
  return uiFontTextWidth(s, uiFontFor(size));
}

static int uiTextHeight(const char* s, uint8_t size) {
  return uiIsAscii(s) ? 8 * size : uiFontFor(size).px;
}

// Draw a UTF-8 string with the bitmap font into any GFX target (canvas or TFT).
static void uiDrawGlyphs(Adafruit_GFX& g, int x, int y, const char* s, const JPFont& f, uint16_t color) {
  while (*s) {
    uint16_t code = uiNextCode(s);
    const JPFont* src;
    const JPGlyph* gl = uiFindGlyph(f, code, src);
    if (!gl) {                                  // character not in the font
      UI_MISSING_GLYPH();
      g.drawRect(x + 1, y + f.baseline - f.px / 2, f.px / 2 - 1, f.px / 2, color);
      x += f.px / 2 + 1;
      continue;
    }
    const uint8_t* bits = src->bitmap + gl->off;
    const int stride = (gl->w + 7) / 8;
    for (int r = 0; r < gl->h; r++) {
      for (int c = 0; c < gl->w; c++) {
        if (bits[r * stride + (c >> 3)] & (0x80 >> (c & 7)))
          g.drawPixel(x + gl->xo + c, y + f.baseline + gl->yo + r, color);
      }
    }
    x += gl->adv;
  }
}

static GFXcanvas16 uiCanvas(SCREEN_W, 48);   // scratch region: Japanese text and every animation frame (45 KB)

// Draw text at (x, y) = top of the text box. Returns the width drawn.
// Japanese text gets an opaque background (bg); ASCII is drawn as before.
static int uiText(const char* s, int x, int y, uint8_t size, uint16_t color,
                  uint8_t align = ALIGN_LEFT, uint16_t bg = COL_BG) {
  int w = uiTextWidth(s, size);
  if (align == ALIGN_CENTER) x -= w / 2;
  else if (align == ALIGN_RIGHT) x -= w;
  if (uiIsAscii(s)) {
    tft.setFont(NULL);
    tft.setTextSize(size);
    tft.setTextColor(color);
    tft.setCursor(x, y);
    tft.print(s);
    return w;
  }
  const JPFont& f = uiFontFor(size);
  if (x < 0) { w += x; x = 0; }
  if (x + w > SCREEN_W) w = SCREEN_W - x;
  if (w <= 0) return 0;
  uiCanvas.fillRect(0, 0, w, f.px, bg);
  uiDrawGlyphs(uiCanvas, 0, 0, s, f, color);
  tft.drawRGBBitmapStride(x, y, uiCanvas.getBuffer(), w, f.px, SCREEN_W);
  return w;
}

static int uiText(const String& s, int x, int y, uint8_t size, uint16_t color,
                  uint8_t align = ALIGN_LEFT, uint16_t bg = COL_BG) {
  return uiText(s.c_str(), x, y, size, color, align, bg);
}

// Largest size from `size` down to 2 that fits in maxW pixels. Long English
// lines step down one size instead of running off the screen.
static uint8_t uiFitSize(const char* s, uint8_t size, int maxW) {
  while (size > 2 && uiTextWidth(s, size) > maxW) size--;
  if (uiTextWidth(s, size) > maxW) UI_TEXT_OVERFLOW(s);
  return size;
}

// Like uiText, but shrinks (never below size 2) to fit maxW. The text is
// vertically centred in the height of the requested size, so rows stay put.
static int uiTextFit(const String& str, int x, int y, uint8_t size, uint16_t color,
                     uint8_t align, int maxW, uint16_t bg = COL_BG) {
  const char* s = str.c_str();
  uint8_t used = uiFitSize(s, size, maxW);
  int dy = (uiTextHeight(s, size) - uiTextHeight(s, used)) / 2;
  return uiText(s, x, y + dy, used, color, align, bg);
}

// Globe button in the top bar (every screen). Tap it to switch language.
#define GLOBE_CX   296
#define GLOBE_CY    20
#define GLOBE_R     11
#define GLOBE_X0   (GLOBE_CX - 18)      // tap area includes the JP/EN label
#define GLOBE_X1   (GLOBE_CX + 58)

static void drawGlobe() {
  const uint16_t c = COL_CYAN_SOFT;
  tft.fillRect(GLOBE_X0, 4, GLOBE_X1 - GLOBE_X0 - 4, HOME_TOP - 6, COL_BG);
  tft.drawCircle(GLOBE_CX, GLOBE_CY, GLOBE_R, c);
  tft.drawFastVLine(GLOBE_CX, GLOBE_CY - GLOBE_R, 2 * GLOBE_R + 1, c);
  tft.drawFastHLine(GLOBE_CX - GLOBE_R, GLOBE_CY, 2 * GLOBE_R + 1, c);
  // latitude lines and the curved meridians
  const int lat = GLOBE_R / 2;
  const int half = (int)lroundf(sqrtf((float)(GLOBE_R * GLOBE_R - lat * lat)));
  tft.drawFastHLine(GLOBE_CX - half, GLOBE_CY - lat, 2 * half + 1, c);
  tft.drawFastHLine(GLOBE_CX - half, GLOBE_CY + lat, 2 * half + 1, c);
  for (int a = 0; a < 360; a += 6) {
    float t = a * 0.0174533f;
    tft.drawPixel(GLOBE_CX + (int)lroundf(GLOBE_R * 0.5f * cosf(t)), GLOBE_CY + (int)lroundf(GLOBE_R * sinf(t)), c);
  }
  // which language is showing now (size 2, next to the globe)
  uiText(uiLang == LANG_JA ? "JP" : "EN", GLOBE_CX + GLOBE_R + 6, GLOBE_CY - 8, 2, c);
}

static bool globeHit(int x, int y) {
  return x >= GLOBE_X0 && x < GLOBE_X1 && y < HOME_TOP;
}
