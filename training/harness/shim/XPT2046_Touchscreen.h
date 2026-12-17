#pragma once
#include <cstdint>
struct TS_Point { int16_t x = 0, y = 0, z = 0; };
extern bool g_touch; extern TS_Point g_touchPoint;
struct XPT2046_Touchscreen { XPT2046_Touchscreen(uint8_t, uint8_t = 255) {} bool begin(){ return true; } void setRotation(uint8_t){}
  bool touched(){ return g_touch; } TS_Point getPoint(){ return g_touchPoint; } };
