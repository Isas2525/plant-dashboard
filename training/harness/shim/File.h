#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <string>
inline std::string g_fileText;   // everything written with println (insects.csv test)
#define FILE_READ 0
#define FILE_WRITE 1
struct File { bool ok = false; size_t sz = 0; explicit operator bool() const { return ok; }
  size_t size(){ return sz; } int read(void*, size_t n){ return 0; } size_t write(const uint8_t*, size_t n){ sz += n; return n; } size_t write(uint8_t){ sz++; return 1; }
  template<class T> size_t print(const T& s){ sz += s.length(); return s.length(); } bool seek(uint32_t){ return true; } void flush(){} void close(){}
  size_t println(const char* s){ g_fileText += s; g_fileText += "\n"; size_t n = strlen(s) + 2; sz += n; return n; } };
