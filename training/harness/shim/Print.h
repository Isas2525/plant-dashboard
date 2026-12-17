#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "WString.h"
class Print {
 public:
  virtual ~Print() {}
  virtual size_t write(uint8_t) = 0;
  virtual size_t write(const uint8_t* b, size_t n) { size_t k = 0; while (n--) k += write(*b++); return k; }
  size_t write(const char* s) { return write((const uint8_t*)s, strlen(s)); }
  size_t print(const char* s) { return write(s); }
  size_t print(const String& s) { return write((const uint8_t*)s.c_str(), s.size()); }
  size_t print(char c) { return write((uint8_t)c); }
  size_t print(int v, int base = 10) { return print(String(v, base)); }
  size_t print(unsigned v, int base = 10) { return print(String(v, base)); }
  size_t print(long v, int base = 10) { return print(String(v, base)); }
  size_t print(unsigned long v, int base = 10) { return print(String(v, base)); }
  size_t print(unsigned char v, int base = 10) { return print(String((unsigned)v, base)); }
  size_t print(double v, int d = 2) { return print(String(v, d)); }
  template<class T> size_t println(T v) { size_t n = print(v); return n + print("\n"); }
  template<class T> size_t println(T v, int b) { size_t n = print(v, b); return n + print("\n"); }
  size_t println() { return print("\n"); }
};
