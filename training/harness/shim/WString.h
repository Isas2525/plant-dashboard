#pragma once
#include <string>
#include <cstdio>
#include <cctype>
class String : public std::string {
 public:
  String() {}
  String(const char* s) : std::string(s ? s : "") {}
  String(const std::string& s) : std::string(s) {}
  String(char c) : std::string(1, c) {}
  String(int v, int base = 10) { char b[40]; if (base == 16) snprintf(b, 40, "%X", v); else snprintf(b, 40, "%d", v); assign(b); }
  String(unsigned v, int base = 10) { char b[40]; snprintf(b, 40, base == 16 ? "%X" : "%u", v); assign(b); }
  String(long v, int base = 10) { char b[40]; snprintf(b, 40, base == 16 ? "%lX" : "%ld", v); assign(b); }
  String(unsigned long v, int base = 10) { char b[40]; snprintf(b, 40, base == 16 ? "%lX" : "%lu", v); assign(b); }
  String(unsigned char v) : String((unsigned)v) {}
  String(unsigned short v) : String((unsigned)v) {}
  String(short v) : String((int)v) {}
  String(float v, int dec = 2) { char b[40]; snprintf(b, 40, "%.*f", dec, (double)v); assign(b); }
  String(double v, int dec = 2) { char b[40]; snprintf(b, 40, "%.*f", dec, v); assign(b); }
  unsigned int length() const { return (unsigned)size(); }
  void toUpperCase() { for (auto& c : *this) c = (char)toupper((unsigned char)c); }
  bool startsWith(const String& p) const { return compare(0, p.size(), p) == 0; }
  String substring(unsigned int from) const { return from >= size() ? String() : String(substr(from).c_str()); }
  String& operator+=(const String& o) { append(o); return *this; }
  String& operator+=(const char* o) { append(o); return *this; }
  String& operator+=(char c) { push_back(c); return *this; }
};
inline String operator+(const String& a, const String& b) { String r(a); r.append(b); return r; }
inline String operator+(const String& a, const char* b) { String r(a); r.append(b); return r; }
inline String operator+(const char* a, const String& b) { String r(a); r.append(b); return r; }
