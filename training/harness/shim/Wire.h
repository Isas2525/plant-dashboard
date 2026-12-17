#pragma once
#include <cstdint>
#include <cstddef>
// Fake I2C bus with a simulated Sensirion SCD40 at 0x62 (nothing else answers).
// g_i2cFailNext > 0 makes that many transactions fail (NACK), like a glitch.
extern int g_i2cFailNext;
extern uint16_t g_scdCo2, g_scdT, g_scdRh;
extern bool g_scdDataReady;
extern bool g_scdMeasuring;     // periodic measurement running (start/stop commands)
extern uint32_t g_scdStartedAt;
extern int g_busClears;
static inline uint8_t scdSimCrc(uint8_t a, uint8_t b) {
  uint8_t d[2] = {a, b}, crc = 0xFF;
  for (int i = 0; i < 2; i++) { crc ^= d[i]; for (int k = 0; k < 8; k++) crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1); }
  return crc;
}
struct TwoWire {
  uint8_t addr = 0, tx[8]; int txn = 0; uint16_t lastCmd = 0;
  uint8_t rx[9]; int rxn = 0, rxi = 0;
  void begin() { g_busClears++; } void end() {} void setClock(uint32_t) {}
  void beginTransmission(uint8_t a) { addr = a; txn = 0; }
  size_t write(uint8_t b) { if (txn < 8) tx[txn++] = b; return 1; }
  uint8_t endTransmission(bool = true) {
    if (addr != 0x62) return 2;
    if (g_i2cFailNext > 0) { g_i2cFailNext--; return 2; }
    if (txn >= 2) lastCmd = (uint16_t)(tx[0] << 8 | tx[1]);
    if (txn >= 2 && lastCmd == 0x21B1) {             // start_periodic_measurement
      if (g_scdMeasuring) return 2;                  // not allowed while measuring
      extern uint32_t g_millis; g_scdMeasuring = true; g_scdStartedAt = g_millis; g_scdDataReady = false;
    }
    if (txn >= 2 && lastCmd == 0x3F86) { g_scdMeasuring = false; g_scdDataReady = false; }
    return 0;
  }
  void put(uint16_t w) { rx[rxn++] = w >> 8; rx[rxn++] = w & 0xFF; rx[rxn++] = scdSimCrc(w >> 8, w & 0xFF); }
  uint8_t requestFrom(uint8_t a, uint8_t len) {
    rxn = rxi = 0;
    if (a != 0x62) return 0;
    if (g_i2cFailNext > 0) { g_i2cFailNext--; return 0; }
    if (lastCmd == 0xE4B8) put(g_scdDataReady ? 0x8006 : 0x8000);
    else if (lastCmd == 0xEC05) { put(g_scdCo2); put(g_scdT); put(g_scdRh); g_scdDataReady = false; }
    else return 0;
    return (uint8_t)(rxn < len ? rxn : len);
  }
  int available() { return rxn - rxi; }
  int read() { return rxi < rxn ? rx[rxi++] : 0; }
};
extern TwoWire Wire;
