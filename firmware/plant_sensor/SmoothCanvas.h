#pragma once
/*
  SmoothCanvas.h - off-screen drawing with soft (anti-aliased) edges.

  One byte per pixel, so it needs half the memory of a normal 16-bit canvas:
    0..31    a plain colour
    32..253  a mix of two of those colours in 6 steps (the soft edge)
  The mix is worked out only when the pixels are sent, so an edge blends with the
  real backdrop behind it (TFT_ILI9488.h), not with a flat colour.
*/
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "JPFont.h"

class SmoothCanvas {
 public:
  static const uint8_t SOLIDS = 32, PAIRS = 37, FULL = 7;
  uint8_t* px = nullptr;
  int16_t W = 0, H = 0;
  int16_t oy = 0;                       // first screen row held (half pages)
  uint16_t solid[SOLIDS];
  uint8_t pfg[PAIRS], pbg[PAIRS];
  uint8_t nSolid = 0, nPair = 0;
  uint8_t missed = 0;                   // colours / mixes that did not fit (tests check this)

  void reset() { nSolid = nPair = 0; memset(_pair, 255, sizeof _pair); }

  uint8_t index(uint16_t color) {
    if (_last < nSolid && solid[_last] == color) return _last;
    for (uint8_t i = 0; i < nSolid; ++i) if (solid[i] == color) return _last = i;
    if (nSolid < SOLIDS) { solid[nSolid] = color; return _last = nSolid++; }
    if (missed < 255) missed++;
    uint32_t best = 0xFFFFFFFF; uint8_t pick = 0;
    for (uint8_t i = 0; i < SOLIDS; ++i) {
      const int r = (color >> 11) - (solid[i] >> 11), g = ((color >> 5) & 63) - ((solid[i] >> 5) & 63), b = (color & 31) - (solid[i] & 31);
      const uint32_t d = 4 * r * r + g * g + 4 * b * b;
      if (d < best) { best = d; pick = i; }
    }
    return pick;
  }
  // Colour ci over the pixel value `under`, a = 0..7.
  uint8_t mix(uint8_t under, uint8_t ci, uint8_t a) {
    if (a >= FULL) return ci;
    if (!a) return under;
    if (under >= SOLIDS) {              // already an edge
      const uint8_t p = (under - SOLIDS) / 6, l = (under - SOLIDS) % 6 + 1;
      if (pfg[p] == ci) { if (l > a) return under; under = pbg[p]; }
      else under = l >= 4 ? pfg[p] : pbg[p];
    }
    if (under == ci) return ci;
    uint8_t p = _pair[ci][under];
    if (p == 255) {
      if (nPair >= PAIRS) { if (missed < 255) missed++; return a >= 4 ? ci : under; }
      p = _pair[ci][under] = nPair; pfg[p] = ci; pbg[p] = under; nPair++;
    }
    return SOLIDS + p * 6 + a - 1;
  }
  inline void dot(int x, int y, uint8_t ci, uint8_t a) {
    y -= oy;
    if (!a || x < 0 || y < 0 || x >= W || y >= H) return;
    uint8_t& p = px[y * W + x];
    p = mix(p, ci, a);
  }
  void fillRect(int x, int y, int w, int h, uint16_t color) {
    y -= oy;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > W) w = W - x;
    if (y + h > H) h = H - y;
    if (w <= 0 || h <= 0) return;
    const uint8_t c = index(color);
    for (int r = 0; r < h; ++r) memset(px + (y + r) * W + x, c, w);
  }
  static uint8_t level(float cover) { return cover <= 0 ? 0 : cover >= 1 ? FULL : (uint8_t)(cover * 7 + 0.5f); }

  // Rounded box. Only the corners are calculated.
  void roundRect(int x, int y, int w, int h, int r, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    fillRect(x, y + r, w, h - 2 * r, color);
    fillRect(x + r, y, w - 2 * r, r, color);
    fillRect(x + r, y + h - r, w - 2 * r, r, color);
    const uint8_t c = index(color);
    for (int j = 0; j < r; ++j) for (int i = 0; i < r; ++i) {
      const float dx = r - i - 0.5f, dy = r - j - 0.5f;
      corners(x, y, w, h, i, j, c, level(r - sqrtf(dx * dx + dy * dy) + 0.5f));
    }
  }
  // Thin (1 px) rounded outline; the top line can have its own colour.
  void outline(int x, int y, int w, int h, int r, uint16_t color, uint16_t top) {
    if (r > h / 2) r = h / 2;
    fillRect(x + r, y, w - 2 * r, 1, top);
    fillRect(x + r, y + h - 1, w - 2 * r, 1, color);
    fillRect(x, y + r, 1, h - 2 * r, color);
    fillRect(x + w - 1, y + r, 1, h - 2 * r, color);
    const uint8_t c = index(color);
    for (int j = 0; j < r; ++j) for (int i = 0; i < r; ++i) {
      const float dx = r - i - 0.5f, dy = r - j - 0.5f;
      corners(x, y, w, h, i, j, c, level(1 - fabsf(sqrtf(dx * dx + dy * dy) - (r - 0.5f))));
    }
  }
  void disc(float cx, float cy, float r, uint16_t color) {
    const uint8_t c = index(color);
    for (int y = (int)floorf(cy - r - 1); y <= (int)ceilf(cy + r + 1); ++y)
      for (int x = (int)floorf(cx - r - 1); x <= (int)ceilf(cx + r + 1); ++x)
        dot(x, y, c, level(r + 0.5f - hypotf2(x + 0.5f - cx, y + 0.5f - cy)));
  }
  // Ring with middle radius r and thickness t.
  void ring(float cx, float cy, float r, float t, uint16_t color) {
    const uint8_t c = index(color);
    const float out = r + t / 2 + 1;
    for (int y = (int)floorf(cy - out); y <= (int)ceilf(cy + out); ++y)
      for (int x = (int)floorf(cx - out); x <= (int)ceilf(cx + out); ++x)
        dot(x, y, c, level(t / 2 + 0.5f - fabsf(hypotf2(x + 0.5f - cx, y + 0.5f - cy) - r)));
  }
  // Line with round ends, thickness t.
  void line(float x0, float y0, float x1, float y1, float t, uint16_t color) {
    const uint8_t c = index(color);
    const float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy, m = t / 2 + 1;
    const int ya = (int)floorf(fminf(y0, y1) - m), yb = (int)ceilf(fmaxf(y0, y1) + m);
    const int xa = (int)floorf(fminf(x0, x1) - m), xb = (int)ceilf(fmaxf(x0, x1) + m);
    for (int y = ya; y <= yb; ++y) for (int x = xa; x <= xb; ++x) {
      const float px_ = x + 0.5f - x0, py = y + 0.5f - y0;
      float k = len2 > 0 ? (px_ * dx + py * dy) / len2 : 0;
      k = k < 0 ? 0 : k > 1 ? 1 : k;
      dot(x, y, c, level(t / 2 + 0.5f - hypotf2(px_ - k * dx, py - k * dy)));
    }
  }
  // One letter; (x, y) = its top-left pixel.
  void glyph(int x, int y, const JPGlyph& g, const JPFont& f, uint16_t color) {
    if (!g.w || x >= W || x + g.w <= 0 || y - oy >= H || y - oy + g.h <= 0) return;
    static const uint8_t runs[] = {2, 3, 4, 5, 6, 8, 12, 16, 24, 32};
    const uint8_t c = index(color);
    const uint8_t* in = f.bitmap + g.off;
    uint8_t bit = 0;
    int col = 0, row = 0;
    while (row < g.h) {
      int code = 0, first = 0, idx = 0, len = 0;
      for (;;) {                        // canonical Huffman
        code |= (*in >> (7 - bit)) & 1;
        if (++bit == 8) { bit = 0; ++in; }
        const int n = f.huffCount[++len];
        if (code - first < n) { idx += code - first; break; }
        idx += n; first = (first + n) << 1; code <<= 1;
        if (len >= 15) return;          // cannot happen with a good font file
      }
      const uint8_t s = f.huffSyms[idx];
      uint8_t a = s, n = 1;
      if (s >= 18) { a = FULL; n = runs[s - 18]; } else if (s >= 8) { a = 0; n = runs[s - 8]; }
      if (!a) { col += n; while (col >= g.w) { col -= g.w; ++row; } continue; }
      while (n--) { dot(x + col, y + row, c, a); if (++col >= g.w) { col = 0; ++row; } }
    }
  }

 private:
  uint8_t _pair[SOLIDS][SOLIDS];
  uint8_t _last = 0;
  static float hypotf2(float a, float b) { return sqrtf(a * a + b * b); }
  void corners(int x, int y, int w, int h, int i, int j, uint8_t c, uint8_t a) {
    dot(x + i, y + j, c, a); dot(x + w - 1 - i, y + j, c, a);
    dot(x + i, y + h - 1 - j, c, a); dot(x + w - 1 - i, y + h - 1 - j, c, a);
  }
};
