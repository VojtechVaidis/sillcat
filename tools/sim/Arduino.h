#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#define PROGMEM
#define memcpy_P memcpy
#define pgm_read_byte(p) (*(const uint8_t*)(p))
extern uint32_t fakeMs;
inline uint32_t millis(){return fakeMs;}
inline void yield(){}
struct Esp{uint32_t getChipId(){return 0x1234;} uint32_t s=7; uint32_t random(){s=s*1664525u+1013904223u;return s^(s>>15);}};
extern Esp ESP;
