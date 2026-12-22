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
#include <cstring>
// ---- a small model of the radio link, following the SDK source ----
struct ble_gatt_char_s { int handle; };
struct ble_state_s { int ble_connection; uint16_t ble_connect_handle; void* bt_common_state; };
struct SimBle {
  bool linkUp = false, advertising = false, sendFails = false, dropIgnored = false; uint32_t sendCost = 0;
  int drops = 0, advCalls = 0; void (*onDisc)(uint16_t) = nullptr; void (*onNotify)(ble_gatt_char_s*) = nullptr;
  std::vector<std::pair<uint32_t, std::string>> sent;
  void connect() { linkUp = true; advertising = false; }
  void cccd(bool on) { notifyOn = on; ble_gatt_char_s c{1}; if (onNotify) onNotify(&c); }   // phone writes the notify switch
  void disconnect() { if (!linkUp) return; linkUp = false; notifyOn = false; advertising = true; if (onDisc) onDisc(0); }  // SDK re-advertises itself
};
inline SimBle g_ble;
extern uint32_t g_millis;
inline int ble_disconnect(ble_state_s* s) { if (!g_ble.linkUp || s->ble_connect_handle != 0) return -22; g_ble.drops++; if (!g_ble.dropIgnored) g_ble.disconnect(); return 0; }
class BLE1507 { public:
  static BLE1507* getInstance(){ static BLE1507 b; return &b; }
  void setDisconnectCallback(void(*f)(uint16_t)){ g_ble.onDisc = f; }
  void setNotifyPeripheralCallback(void(*f)(ble_gatt_char_s*)){ g_ble.onNotify = f; }
  bool beginPeripheral(char*, BT_ADDR, uint16_t, uint16_t){ g_bleBeginCalls++; if (g_scdMeasuring) g_bleBeganWhileScdMeasuring++; if (g_bleFailNext > 0) { g_bleFailNext--; return false; } return true; }
  bool startAdvertise(){ g_ble.advCalls++; if (g_ble.advertising || g_ble.linkUp) return false; g_ble.advertising = true; return true; }
  bool is_ble_notify_enabled(){ return notifyOn; }
  bool writeNotify(uint8_t* d, int n){ if (!notifyOn) return false; g_millis += g_ble.sendCost; if (g_ble.sendFails) return false; g_ble.sent.push_back({g_millis, std::string((char*)d, n)}); return true; } };
