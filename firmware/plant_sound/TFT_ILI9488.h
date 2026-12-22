#pragma once
/*
  TFT_ILI9488.h - driver for the 4.0" 480x320 ILI9488 SPI module (KMRTM40045-SPI)
  on the Spresense, built on the normal Adafruit GFX library (no patched GFX).

  Why a custom driver:
  - Over SPI the ILI9488 only takes 18-bit colour: 3 bytes per pixel. Every
    drawing path here converts the sketch's 16-bit (RGB565) colours to 3 bytes.
  - On the Spresense the display needs SPI mode 3 (same as the old ILI9341).
  - The display's SDO/MISO pin must stay unconnected (it does not release the
    bus, which would break the touch controller), so nothing is ever read back.
  - Long transfers are sent in chunks, and `idle` is called between chunks, so
    audio capture keeps being drained while the bigger screen is drawn.

  If the picture looks wrong, change one setting below and upload again:
    red and blue swapped      -> TFT_SWAP_RED_BLUE 1
    colours look like a negative (black shows white) -> TFT_INVERT_COLORS 1
    picture upside down       -> TFT_ROTATION 3 (instead of 1)
*/
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <stdlib.h>

#ifndef TFT_SWAP_RED_BLUE
#define TFT_SWAP_RED_BLUE 0
#endif
#ifndef TFT_INVERT_COLORS
#define TFT_INVERT_COLORS 0
#endif
#ifndef TFT_ROTATION
#define TFT_ROTATION 1
#endif

class TFT_ILI9488 : public Adafruit_GFX {
 public:
  static const int16_t NATIVE_W = 320;
  static const int16_t NATIVE_H = 480;

  // Called between chunks of long transfers (set it to serviceSound in setup).
  void (*idle)() = nullptr;

  // A palette page buffer avoids a visible clear followed by many small draws.
  // The current HUD uses 11 distinct RGB565 colours, each retained exactly.
  bool enablePageBuffer() {
    if (!_page) _page = (uint8_t*)malloc((uint32_t)_width * _height / 2);
    return _page != nullptr;
  }
  bool drawingPage() const { return _composing || _presenting; }
  void beginPage() {
    if (!_page) return; // allocation failure retains the ordinary drawing path
    _paletteCount = 0;
    _composing = true;
  }
  void endPage() {
    if (!_composing) return;
    _composing = false;
    _presenting = true;
    startWrite();
    window(0, 0, _width, _height);
    const uint32_t total = (uint32_t)_width * _height;
    uint8_t palKey[16], pal666[16][3];
    for (uint8_t i = 0; i < _paletteCount; ++i) { palKey[i] = keyOf(_palette[i]); to666(_palette[i], pal666[i]); }
    for (uint32_t offset = 0; offset < total;) {
      uint32_t n = total - offset;
      if (n > CHUNK_PIXELS) n = CHUNK_PIXELS;
      const int16_t y = offset / _width;             // chunks are whole rows (480)
      uint32_t p = offset;
      rowStart(y, 0, n);
      for (uint32_t i = 0; i < n; ++i, ++p) {
        const uint8_t packed = _page[p / 2], idx = (p & 1) ? packed >> 4 : packed & 15;
        if (palKey[idx] < KEYS) backdropPixel(palKey[idx], i, y, &_buf[i * 3]);
        else { uint8_t* o = &_buf[i * 3]; o[0] = pal666[idx][0]; o[1] = pal666[idx][1]; o[2] = pal666[idx][2]; }
      }
      SPI.send(_buf, n * 3);
      offset += n;
      if (offset < total && idle) idle();
    }
    endWrite();
    _presenting = false;
  }

  TFT_ILI9488(int8_t cs, int8_t dc, int8_t rst)
      : Adafruit_GFX(NATIVE_W, NATIVE_H), _cs(cs), _dc(dc), _rst(rst) {}

  // ---- Backdrop: soft colour clouds behind see-through cards, like the phone app ----
  // Up to 4 "key" colours (background, card, track, card edge) are not sent as they
  // are: each such pixel takes the backdrop colour of its own position, mixed with
  // white. The display needs 3 bytes per pixel for any colour, so this sends exactly
  // as many bytes as flat grey did.
  static const uint8_t KEYS = 4;
  static const int16_t MAP_W = 61, MAP_H = 41;      // one colour every 8 pixels
  struct Cloud { int16_t x, y, radius; uint8_t r, g, b; };
  void setBackdrop(const uint16_t* keys, const uint8_t* white, const uint8_t* base, const Cloud* clouds, uint8_t n) {
    if (!_map) _map = (uint8_t(*)[MAP_W][3])malloc(MAP_H * MAP_W * 3);
    if (!_map) return;                              // no memory: plain colours
    for (int16_t j = 0; j < MAP_H; ++j)
      for (int16_t i = 0; i < MAP_W; ++i) {
        float c[3] = {(float)base[0], (float)base[1], (float)base[2]};
        for (uint8_t k = 0; k < n; ++k) {
          const float dx = (i * 8 - clouds[k].x) / (float)clouds[k].radius, dy = (j * 8 - clouds[k].y) / (float)clouds[k].radius;
          const float a = expf(-(dx * dx + dy * dy) * 2.0f);
          c[0] += (clouds[k].r - c[0]) * a; c[1] += (clouds[k].g - c[1]) * a; c[2] += (clouds[k].b - c[2]) * a;
        }
        for (uint8_t q = 0; q < 3; ++q) _map[j][i][q] = (uint8_t)(c[q] + 0.5f);
      }
    for (uint8_t k = 0; k < KEYS; ++k) { _key[k] = keys[k]; _white[k] = white[k]; }
    _backdrop = true;
  }

  // Change the SPI clock at run time (screen-speed self-test).
  void setSpeed(uint32_t spiHz) { _settings = SPISettings(spiHz, MSBFIRST, SPI_MODE3); }

  void begin(uint32_t spiHz) {
    _settings = SPISettings(spiHz, MSBFIRST, SPI_MODE3);
    pinMode(_cs, OUTPUT);
    digitalWrite(_cs, HIGH);
    pinMode(_dc, OUTPUT);
    digitalWrite(_dc, HIGH);
    SPI.begin();
    if (_rst >= 0) {
      pinMode(_rst, OUTPUT);
      digitalWrite(_rst, HIGH);
      delay(5);
      digitalWrite(_rst, LOW);
      delay(20);
      digitalWrite(_rst, HIGH);
      delay(150);
    } else {
      command(0x01);  // software reset
      delay(150);
    }
    // Power-up sequence used by common ILI9488 SPI modules.
    static const uint8_t init[] = {
      0xE0, 15, 0x00, 0x03, 0x09, 0x08, 0x16, 0x0A, 0x3F, 0x78, 0x4C, 0x09, 0x0A, 0x08, 0x16, 0x1A, 0x0F,
      0xE1, 15, 0x00, 0x16, 0x19, 0x03, 0x0F, 0x05, 0x32, 0x45, 0x46, 0x04, 0x0E, 0x0D, 0x35, 0x37, 0x0F,
      0xC0, 2, 0x17, 0x15,         // power control 1
      0xC1, 1, 0x41,               // power control 2
      0xC5, 3, 0x00, 0x12, 0x80,   // VCOM
      0x36, 1, 0x48,               // memory access (rotation set later)
      0x3A, 1, 0x66,               // 18-bit pixels (the only SPI colour mode)
      0xB0, 1, 0x00,               // interface: 4-wire SPI, SDO not used
      0xB1, 1, 0xA0,               // frame rate ~60 Hz
      0xB4, 1, 0x02,               // 2-dot inversion
      0xB6, 3, 0x02, 0x02, 0x3B,   // display function control
      0xB7, 1, 0xC6,               // entry mode
      0xF7, 4, 0xA9, 0x51, 0x2C, 0x82,
      0x00
    };
    const uint8_t* p = init;
    while (*p) {
      uint8_t cmd = *p++;
      uint8_t n = *p++;
      command(cmd, p, n);
      p += n;
    }
    command(0x11);  // sleep out
    delay(120);
    command(0x29);  // display on
    delay(25);
    invertDisplay(TFT_INVERT_COLORS);
    setRotation(TFT_ROTATION);
  }

  void setRotation(uint8_t r) override {
    rotation = r & 3;
    static const uint8_t MX = 0x40, MY = 0x80, MV = 0x20, BGR = 0x08;
    uint8_t m;
    switch (rotation) {
      case 0: m = MX; _width = NATIVE_W; _height = NATIVE_H; break;
      case 1: m = MV; _width = NATIVE_H; _height = NATIVE_W; break;
      case 2: m = MY; _width = NATIVE_W; _height = NATIVE_H; break;
      default: m = MX | MY | MV; _width = NATIVE_H; _height = NATIVE_W; break;
    }
    m |= TFT_SWAP_RED_BLUE ? 0 : BGR;   // these panels are wired BGR
    command(0x36, &m, 1);
  }

  void invertDisplay(bool on) override { command(on ? 0x21 : 0x20); }

  // Nested start/end are allowed; only the outermost pair touches the bus.
  void startWrite() override {
    if (_composing) return;
    if (_depth++ == 0) {
      SPI.beginTransaction(_settings);
      digitalWrite(_cs, LOW);
    }
  }
  void endWrite() override {
    if (_composing) return;
    if (_depth == 0) return;
    if (--_depth == 0) {
      digitalWrite(_cs, HIGH);
      SPI.endTransaction();
    }
  }

  void drawPixel(int16_t x, int16_t y, uint16_t color) override {
    startWrite();
    writePixel(x, y, color);
    endWrite();
  }
  void writePixel(int16_t x, int16_t y, uint16_t color) override {
    if (x < 0 || y < 0 || x >= _width || y >= _height) return;
    if (_composing) { pagePixel(x, y, paletteIndex(color)); return; }
    window(x, y, 1, 1);
    uint8_t px[3];
    const uint8_t k = keyOf(color);
    if (k < KEYS) { rowStart(y, x, 1); backdropPixel(k, x, y, px); }
    else to666(color, px);
    SPI.send(px, 3);
  }

  void writeFillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override {
    if (!clip(x, y, w, h)) return;
    if (_composing) {
      uint8_t index = paletteIndex(color);
      for (int16_t r = 0; r < h; ++r) {
        uint32_t p = (uint32_t)(y + r) * _width + x;
        int16_t left = w;
        if (p & 1) { pagePixel(x, y + r, index); ++p; --left; }
        uint32_t pairs = left / 2;
        memset(_page + p / 2, index | (index << 4), pairs);
        p += pairs * 2;
        if (left & 1) _page[p / 2] = (_page[p / 2] & 0xF0) | index;
        if ((r & 7) == 7 && idle) idle();
      }
      return;
    }
    window(x, y, w, h);
    const uint8_t k = keyOf(color);
    if (k < KEYS) pushBackdrop(k, x, y, w, h);
    else pushColor(color, (uint32_t)w * h);
  }
  void writeFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) override {
    writeFillRect(x, y, w, 1, color);
  }
  void writeFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) override {
    writeFillRect(x, y, 1, h, color);
  }
  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override {
    startWrite();
    writeFillRect(x, y, w, h, color);
    endWrite();
  }
  void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) override {
    fillRect(x, y, w, 1, color);
  }
  void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) override {
    fillRect(x, y, 1, h, color);
  }
  void fillScreen(uint16_t color) override { fillRect(0, 0, _width, _height, color); }

  // Block transfer of a 16-bit image (SOUND screen text rows, Japanese text).
  void drawRGBBitmap(int16_t x, int16_t y, uint16_t* bitmap, int16_t w, int16_t h) {
    drawRGBBitmapStride(x, y, bitmap, w, h, w);
  }

  // Same, but each source row is `stride` pixels long (only the first w are sent).
  void drawRGBBitmapStride(int16_t x, int16_t y, uint16_t* bitmap, int16_t w, int16_t h, int16_t stride) {
    if (w <= 0 || h <= 0) return;
    if (_composing) {
      for (int16_t r = 0; r < h; ++r) {
        for (int16_t c = 0; c < w; ++c)
          if (x+c >= 0 && y+r >= 0 && x+c < _width && y+r < _height)
            pagePixel(x+c, y+r, paletteIndex(bitmap[(int32_t)r*stride+c]));
        if ((r & 7) == 7 && idle) idle();
      }
      return;
    }
    if (x < 0 || y < 0 || x + w > _width || y + h > _height) {
      startWrite();                                       // rare: clip pixel by pixel
      for (int16_t r = 0; r < h; r++)
        for (int16_t c = 0; c < w; c++) writePixel(x + c, y + r, bitmap[(int32_t)r * stride + c]);
      endWrite();
      return;
    }
    startWrite();
    window(x, y, w, h);
    uint16_t last = bitmap[0];
    uint8_t lastKey = keyOf(last), last666[3];
    to666(last, last666);
    for (int16_t r = 0; r < h; r++) {
      const uint16_t* row = bitmap + (int32_t)r * stride;
      for (int16_t done = 0; done < w;) {
        int16_t n = w - done;
        if (n > (int16_t)CHUNK_PIXELS) n = CHUNK_PIXELS;
        if (done == 0) rowStart(y + r, x, w);
        for (int16_t i = 0; i < n; i++) {
          const uint16_t c = row[done + i];
          if (c != last) { last = c; lastKey = keyOf(c); to666(c, last666); }
          uint8_t* o = &_buf[i * 3];
          if (lastKey < KEYS) backdropPixel(lastKey, x + done + i, y + r, o);
          else { o[0] = last666[0]; o[1] = last666[1]; o[2] = last666[2]; }
        }
        SPI.send(_buf, (uint32_t)n * 3);
        done += n;
      }
      if (r + 1 < h && idle) idle();
    }
    endWrite();
  }

 private:
  static const uint32_t CHUNK_PIXELS = 480;   // one full row per transfer

  int8_t _cs, _dc, _rst;
  uint8_t _depth = 0;
  SPISettings _settings;
  uint8_t _buf[CHUNK_PIXELS * 3];
  uint8_t* _page = nullptr;
  uint16_t _palette[16];
  uint8_t _paletteCount = 0;
  bool _composing = false, _presenting = false;
  uint8_t paletteIndex(uint16_t color) {
    for (uint8_t i = 0; i < _paletteCount; ++i) if (_palette[i] == color) return i;
    if (_paletteCount < 16) { _palette[_paletteCount] = color; return _paletteCount++; }
    // Future artwork with >16 colours uses its nearest palette colour.
    uint32_t best = 0xFFFFFFFF; uint8_t selected = 0;
    for (uint8_t i = 0; i < 16; ++i) {
      int r = (color >> 11) - (_palette[i] >> 11);
      int g = ((color >> 5) & 63) - ((_palette[i] >> 5) & 63);
      int b = (color & 31) - (_palette[i] & 31);
      uint32_t d = 4*r*r + g*g + 4*b*b;
      if (d < best) { best=d; selected=i; }
    }
    return selected;
  }
  void pagePixel(int16_t x, int16_t y, uint8_t index) {
    uint32_t p = (uint32_t)y * _width + x;
    uint8_t& packed = _page[p / 2];
    packed = (p & 1) ? (packed & 15) | (index << 4) : (packed & 0xF0) | index;
  }

  uint8_t (*_map)[MAP_W][3] = nullptr;
  bool _backdrop = false;
  uint16_t _key[KEYS];
  uint8_t _white[KEYS];
  uint16_t _row[KEYS][MAP_W][3];     // map colours of the current pixel row (x 8), per key
  uint8_t _rowReady = 0;             // bit per key
  int16_t _rowY = 0, _rowI0 = 0, _rowI1 = 0;

  uint8_t keyOf(uint16_t c) const {
    if (_backdrop) for (uint8_t k = 0; k < KEYS; ++k) if (_key[k] == c) return k;
    return KEYS;
  }
  void rowStart(int16_t y, int16_t x, int16_t w) {
    _rowReady = 0; _rowY = y; _rowI0 = x >> 3; _rowI1 = ((x + w - 1) >> 3) + 1;
  }
  void rowPrepare(uint8_t k) {
    const int16_t j = _rowY >> 3, f = _rowY & 7;
    const int white = _white[k];
    for (int16_t i = _rowI0; i <= _rowI1; ++i)
      for (uint8_t q = 0; q < 3; ++q) {
        const int a = _map[j][i][q], b = _map[j + 1][i][q];
        const int v = a * 8 + (b - a) * f;
        _row[k][i][q] = (uint16_t)(v + (((2040 - v) * white) >> 8));
      }
    _rowReady |= 1 << k;
  }
  // Blends between map colours; the 4 x 4 pattern hides the steps of 18-bit colour.
  inline void backdropPixel(uint8_t k, int16_t x, int16_t y, uint8_t* o) {
    static const uint8_t bayer[4][4] = {{0, 128, 32, 160}, {192, 64, 224, 96}, {48, 176, 16, 144}, {240, 112, 208, 80}};
    if (!(_rowReady & (1 << k))) rowPrepare(k);
    const uint16_t* a = _row[k][x >> 3];
    const uint16_t* b = a + 3;
    const int f = x & 7, d = bayer[y & 3][x & 3];
    o[0] = (uint8_t)(((a[0] * 8 + (b[0] - a[0]) * f + d) >> 6) & 0xFC);
    o[1] = (uint8_t)(((a[1] * 8 + (b[1] - a[1]) * f + d) >> 6) & 0xFC);
    o[2] = (uint8_t)(((a[2] * 8 + (b[2] - a[2]) * f + d) >> 6) & 0xFC);
  }
  // Inside a startWrite/endWrite pair, right after window(). Fills the send buffer
  // across rows, so narrow areas still go out in big blocks.
  void pushBackdrop(uint8_t k, int16_t x, int16_t y, int16_t w, int16_t h) {
    uint32_t n = 0;
    for (int16_t r = 0; r < h; ++r) {
      rowStart(y + r, x, w);
      for (int16_t c = 0; c < w; ++c) {
        backdropPixel(k, x + c, y + r, &_buf[n * 3]);
        if (++n == CHUNK_PIXELS) { SPI.send(_buf, n * 3); n = 0; if (idle) idle(); }
      }
    }
    if (n) SPI.send(_buf, n * 3);
  }

  static void to666(uint16_t c, uint8_t* out) {
    uint8_t r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
    out[0] = (uint8_t)((r << 3) | (r >> 2));
    out[1] = (uint8_t)((g << 2) | (g >> 4));
    out[2] = (uint8_t)((b << 3) | (b >> 2));
  }

  bool clip(int16_t& x, int16_t& y, int16_t& w, int16_t& h) const {
    if (w < 0) { x += w + 1; w = -w; }
    if (h < 0) { y += h + 1; h = -h; }
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > _width) w = _width - x;
    if (y + h > _height) h = _height - y;
    return w > 0 && h > 0;
  }

  // Command byte with D/C low, then its parameters with D/C high.
  void command(uint8_t cmd, const uint8_t* data = nullptr, uint8_t n = 0) {
    startWrite();
    digitalWrite(_dc, LOW);
    SPI.transfer(cmd);
    digitalWrite(_dc, HIGH);
    for (uint8_t i = 0; i < n; i++) SPI.transfer(data[i]);
    endWrite();
  }

  // Inside a startWrite/endWrite pair.
  void window(int16_t x, int16_t y, int16_t w, int16_t h) {
    uint16_t x1 = x + w - 1, y1 = y + h - 1;
    uint8_t ca[4] = {(uint8_t)(x >> 8), (uint8_t)x, (uint8_t)(x1 >> 8), (uint8_t)x1};
    uint8_t pa[4] = {(uint8_t)(y >> 8), (uint8_t)y, (uint8_t)(y1 >> 8), (uint8_t)y1};
    command(0x2A, ca, 4);
    command(0x2B, pa, 4);
    command(0x2C);   // memory write: pixel data follows with D/C high
  }

  // Inside a startWrite/endWrite pair, right after window().
  void pushColor(uint16_t color, uint32_t count) {
    uint8_t px[3];
    to666(color, px);
    uint32_t fill = count < CHUNK_PIXELS ? count : CHUNK_PIXELS;
    for (uint32_t i = 0; i < fill; i++) memcpy(&_buf[i * 3], px, 3);
    while (count) {
      uint32_t n = count < CHUNK_PIXELS ? count : CHUNK_PIXELS;
      SPI.send(_buf, n * 3);
      count -= n;
      if (count && idle) idle();
    }
  }
};
