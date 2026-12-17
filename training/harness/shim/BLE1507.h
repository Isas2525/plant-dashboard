// Fake BLE1507 for host testing
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#define BT_NAME_LEN 28
struct BT_ADDR { uint8_t address[6]; };
extern bool notifyOn;
extern int g_bleFailNext;   // next N beginPeripheral() calls time out
extern int g_bleBeginCalls;
extern bool g_scdMeasuring;
extern int g_bleBeganWhileScdMeasuring;
class BLE1507 { public:
  static BLE1507* getInstance(){ static BLE1507 b; return &b; }
  void setDisconnectCallback(void(*)(uint16_t)){}
  bool beginPeripheral(char*, BT_ADDR, uint16_t, uint16_t){ g_bleBeginCalls++; if (g_scdMeasuring) g_bleBeganWhileScdMeasuring++; if (g_bleFailNext > 0) { g_bleFailNext--; return false; } return true; }
  bool startAdvertise(){ return true; }
  bool is_ble_notify_enabled(){ return notifyOn; }
  bool writeNotify(uint8_t* d, int n){ return true; } };
