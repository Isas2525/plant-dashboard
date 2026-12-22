#pragma once
/*
  UiText.h - English / Japanese text for the TFT.

  TR("English", "日本語") picks the text for the current language.
  uiText() draws it with the smooth font in JPFont.h, composed off-screen and
  sent as one block, so it never flickers.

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

// Text sizes: size 2 = 20 px, size 3 and up = 24 px bold. The big names and numbers
// use JP48 directly (canvasText). English and Japanese share the same smooth font.
static const JPFont& uiFontFor(uint8_t size) { return size <= 2 ? JP20 : JP24; }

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

// JP48 only has English, numbers and the insect names; anything else falls back to the
// next smaller font on the same baseline.
static const JPGlyph* uiFindGlyph(const JPFont& f, uint16_t code, const JPFont*& src) {
  src = &f;
  const JPGlyph* g = uiGlyph(f, code);
  if (!g && &f == &JP48) { src = &JP24; g = uiGlyph(JP24, code); }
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

static int uiTextWidth(const char* s, uint8_t size) { return uiFontTextWidth(s, uiFontFor(size)); }
static int uiTextHeight(const char*, uint8_t size) { return uiFontFor(size).px; }

// Draws a UTF-8 string. y = top of the text line.
static void uiDrawGlyphs(SmoothCanvas& g, int x, int y, const char* s, const JPFont& f, uint16_t color) {
  while (*s) {
    const uint16_t code = uiNextCode(s);
    const JPFont* src;
    const JPGlyph* gl = uiFindGlyph(f, code, src);
    if (!gl) {                                  // character not in the font
      UI_MISSING_GLYPH();
      g.outline(x + 1, y + f.baseline - f.px / 2, f.px / 2 - 1, f.px / 2, 0, color, color);
      x += f.px / 2 + 1;
      continue;
    }
    g.glyph(x + gl->xo, y + f.baseline + gl->yo, *gl, *src, color);
    x += gl->adv;
  }
}

// Scratch strip for text and every animation frame (480 x 48, 23 KB).
static uint8_t uiCanvasPixels[SCREEN_W * 48];
static SmoothCanvas uiCanvas;
static void canvasClear(int w, int h, uint16_t bg) {
  uiCanvas.px = uiCanvasPixels; uiCanvas.W = SCREEN_W; uiCanvas.H = 48;
  uiCanvas.reset();
  uiCanvas.fillRect(0, 0, w, h, bg);
}
static void canvasPush(int x, int y, int w, int h) { tft.push(uiCanvas, 0, 0, w, h, x, y); }

// Draw text at (x, y) = top of the text line. Returns the width drawn. While a page is
// being composed the text goes on top of what is there; otherwise it brings its own
// background (bg).
static int uiText(const char* s, int x, int y, uint8_t size, uint16_t color,
                  uint8_t align = ALIGN_LEFT, uint16_t bg = COL_BG) {
  int w = uiTextWidth(s, size);
  if (align == ALIGN_CENTER) x -= w / 2;
  else if (align == ALIGN_RIGHT) x -= w;
  const JPFont& f = uiFontFor(size);
  if (tft.composing()) { uiDrawGlyphs(tft.page, x, y, s, f, color); return w; }
  if (x < 0) { w += x; x = 0; }
  if (x + w > SCREEN_W) w = SCREEN_W - x;
  if (w <= 0) return 0;
  const int h = f.px + f.px / 5;                // room for the tails of g, p, y
  canvasClear(w, h, bg);
  uiDrawGlyphs(uiCanvas, 0, 0, s, f, color);
  canvasPush(x, y, w, h);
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

