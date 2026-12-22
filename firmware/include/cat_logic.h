#pragma once
// Pure cat behaviour, no Arduino dependencies. The order of Cat matches SCENE_CAT.
#include <cstdint>
#include "messages_logic.h"

enum class Cat : uint8_t { Sit, Blink, Yawn, WalkA, WalkB, Sleep, Letter };
struct CatFrame {
  Cat pose;
  int16_t x;  // left edge in pixels, 0 to 170
  bool flip;  // true = walks left
};

inline uint32_t catHash(uint32_t a, uint32_t b) {
  uint32_t x = a * 0x9E3779B1u + b * 0x85EBCA6Bu;
  x ^= x >> 16;
  x *= 0x7FEB352Du;
  x ^= x >> 15;
  x *= 0x846CA68Bu;
  x ^= x >> 16;
  return x;
}

inline int16_t catHome(uint32_t group, uint32_t seed) {
  return (int16_t)(((catHash(group, seed) >> 1) % 6u) * 30u);
}

inline CatFrame catCalm(int16_t x, uint32_t block, uint32_t t, uint32_t seed) {
  // 20 s blocks, so t is always below 20000.
  const uint32_t h = catHash(block ^ 0xA5A5A5A5u, seed);
  if (((h >> 8) & 3u) == 0) {
    const uint32_t start = (h >> 10) % (20000u - 1500u);
    if (t >= start && t < start + 1500u) return {Cat::Yawn, x, false};
  }
  const uint32_t off = h % 4000u;
  if ((t + 4000u - off) % 4000u < 200u) return {Cat::Blink, x, false};
  return {Cat::Sit, x, false};
}

inline CatFrame catAt(uint32_t ms, Phase phase, uint32_t seed) {
  if (phase == Phase::Night) return {Cat::Sleep, 34, false};
  const uint32_t n = ms / 20000u;
  const uint32_t t = ms % 20000u;
  const uint32_t group = n / 4u;
  const int16_t cur = catHome(group, seed);
  if ((n % 4u) == 3u) {
    const int16_t next = catHome(group + 1u, seed);
    if (next != cur) {
      const uint32_t dist = (uint32_t)(next > cur ? next - cur : cur - next);
      const uint32_t steps = dist / 5u;
      const uint32_t k = t / 200u;
      if (k < steps) {
        const int16_t x = next > cur ? (int16_t)(cur + k * 5u) : (int16_t)(cur - k * 5u);
        return {k % 2u == 0u ? Cat::WalkA : Cat::WalkB, x, next < cur};
      }
      return catCalm(next, n, t, seed);
    }
  }
  return catCalm(cur, n, t, seed);
}
