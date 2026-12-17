#pragma once
// SPI stand-in with a simulated ILI9488 on it. It decodes commands (D/C low)
// and 18-bit pixel data (D/C high) the way the controller does, and records
// protocol mistakes: data outside a transaction, wrong SPI mode, CS high,
// pixels that are not 3 bytes, writes outside the address window.
#include <cstdint>
#include <cstddef>
#include <vector>
#include <string>
#define MSBFIRST 1
#define SPI_MODE0 0
#define SPI_MODE3 3
#define SPI_HAS_TRANSACTION 1
struct SPISettings { uint32_t hz = 4000000; uint8_t order = 1, mode = 0;
  SPISettings() {} SPISettings(uint32_t h, uint8_t o, uint8_t m) : hz(h), order(o), mode(m) {} };
extern int g_pin[64];
struct SimILI9488 {
  int csPin = 10, dcPin = 8;
  uint8_t cmd = 0; int argi = 0; uint8_t args[16];
  uint8_t madctl = 0, colmod = 0; bool sleeping = true, on = false, invert = false;
  int xs = 0, xe = 0, ys = 0, ye = 0, cx = 0, cy = 0; uint8_t pix[3]; int pixi = 0; bool inRam = false;
  std::vector<uint32_t> fb = std::vector<uint32_t>(480 * 480, 0);
  int W() const { return (madctl & 0x20) ? 480 : 320; }
  int H() const { return (madctl & 0x20) ? 320 : 480; }
  std::vector<std::string> errors; uint64_t bytes = 0, pixels = 0, commands = 0;
  void err(const std::string& e) { if (errors.size() < 50) errors.push_back(e); }
  void endRam() { if (inRam && pixi) err("pixel data ended mid-pixel (" + std::to_string(pixi) + " stray bytes)"); inRam = false; pixi = 0; }
  void byte(uint8_t b, bool inTxn, uint8_t mode) {
    bytes++;
    if (!inTxn) err("SPI byte outside beginTransaction");
    if (mode != 3) err("SPI mode is not 3");
    if (g_pin[csPin & 63] != 0) err("SPI byte with display CS high");
    if (g_pin[dcPin & 63] == 0) {          // command
      endRam(); cmd = b; argi = 0; commands++;
      if (b == 0x2C) { inRam = true; cx = xs; cy = ys; pixi = 0; }
      if (b == 0x11) sleeping = false; if (b == 0x29) on = true;
      if (b == 0x21) invert = true; if (b == 0x20) invert = false;
      return;
    }
    if (inRam) {
      if (colmod != 0x66) err("pixel data before 18-bit mode (0x3A=0x66)");
      pix[pixi++] = b;
      if (pixi == 3) {
        pixi = 0;
        if (cx > xe || cy > ye) { err("pixel beyond the address window"); return; }
        if (cx < W() && cy < H()) fb[cy * 480 + cx] = ((uint32_t)pix[0] << 16) | (pix[1] << 8) | pix[2];
        pixels++;
        if (++cx > xe) { cx = xs; cy++; }
      }
      return;
    }
    if (argi < 16) args[argi] = b;
    argi++;
    if (cmd == 0x2A && argi == 4) { xs = (args[0] << 8) | args[1]; xe = (args[2] << 8) | args[3];
      if (xe >= W() || xs > xe) err("bad column window " + std::to_string(xs) + ".." + std::to_string(xe)); }
    if (cmd == 0x2B && argi == 4) { ys = (args[0] << 8) | args[1]; ye = (args[2] << 8) | args[3];
      if (ye >= H() || ys > ye) err("bad row window " + std::to_string(ys) + ".." + std::to_string(ye)); }
    if (cmd == 0x36 && argi == 1) madctl = b;
    if (cmd == 0x3A && argi == 1) colmod = b;
  }
};
extern SimILI9488 g_lcd;
class SPIClass {
 public:
  bool inTxn = false; uint8_t mode = 0; int depthErrors = 0;
  void begin() {}
  void beginTransaction(SPISettings s) { if (inTxn) depthErrors++; inTxn = true; mode = s.mode; }
  void endTransaction() { inTxn = false; }
  uint8_t transfer(uint8_t b) { if (g_pin[7] == 0) return 0; /* touch chip */ g_lcd.byte(b, inTxn, mode); return 0; }
  uint16_t transfer16(uint16_t v) { transfer(v >> 8); transfer(v); return 0; }
  void transfer(void* buf, size_t n) { uint8_t* p = (uint8_t*)buf; for (size_t i = 0; i < n; i++) transfer(p[i]); }
  void send(void* buf, size_t n) { uint8_t* p = (uint8_t*)buf; for (size_t i = 0; i < n; i++) g_lcd.byte(p[i], inTxn, mode); }
};
extern SPIClass SPI;
