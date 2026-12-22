#pragma once
// Pure spider movement for the troll mode, no Arduino dependencies.
// sillcat-window.js has the same movement for the preview in the app.
#include <cmath>
#include <cstdint>

struct SpiderWalk {
  float x0, y0, dir;  // start and heading in radians, y grows down
  float length;       // of the straight part
  float radius;       // of the loop in the middle, 0 = no loop
  float side;         // 1 or -1, which way the loop turns
};
struct SpiderPose {
  float x, y, angle;
  uint8_t frame;  // 0 or 1, legs
};

constexpr float SPIDER_PI = 3.14159265f;
constexpr float SPIDER_SPEED = 180.0f;  // pixels per second
constexpr float SPIDER_HIDDEN = 156.0f;  // from the centre of the screen to a hidden spider

// Point on a square just outside the screen, in the given direction from the centre.
inline void spiderEdge(float angle, float& x, float& y) {
  const float c = std::cos(angle), s = std::sin(angle);
  const float scale = SPIDER_HIDDEN / std::fmax(std::fabs(c), std::fabs(s));
  x = 120.0f + c * scale;
  y = 120.0f + s * scale;
}

inline SpiderWalk makeSpiderWalk(uint32_t rnd) {
  float from, to;
  if (rnd & 1u) {  // corner to corner
    from = SPIDER_PI / 4 + SPIDER_PI / 2 * ((rnd >> 2) & 3u);
    to = from + SPIDER_PI;
  } else {
    from = 2 * SPIDER_PI * ((rnd >> 8) & 255u) / 256.0f;
    to = from + SPIDER_PI + 1.8f * (((rnd >> 16) & 255u) / 255.0f - 0.5f);
  }
  SpiderWalk w;
  float x1, y1;
  spiderEdge(from, w.x0, w.y0);
  spiderEdge(to, x1, y1);
  w.dir = std::atan2(y1 - w.y0, x1 - w.x0);
  w.length = std::hypot(x1 - w.x0, y1 - w.y0);
  w.radius = (rnd & 2u) ? 30.0f + ((rnd >> 24) & 31u) : 0.0f;
  w.side = (rnd >> 29) & 1u ? 1.0f : -1.0f;
  return w;
}

// Returns false when the walk is over.
inline bool spiderAt(const SpiderWalk& w, uint32_t ms, SpiderPose& out) {
  float s = ms * SPIDER_SPEED / 1000.0f;
  out.frame = static_cast<uint32_t>(s / 10.0f) % 2u;
  const float loop = 2 * SPIDER_PI * w.radius;
  if (s > w.length + loop) return false;
  float turn = 0;
  if (s > w.length / 2) {
    if (s < w.length / 2 + loop) {
      turn = (s - w.length / 2) / w.radius;
      s = w.length / 2;
    } else {
      s -= loop;
    }
  }
  out.angle = w.dir + w.side * turn;
  // On the loop the spider circles a point beside the line.
  out.x = w.x0 + s * std::cos(w.dir) + w.side * w.radius * (std::sin(out.angle) - std::sin(w.dir));
  out.y = w.y0 + s * std::sin(w.dir) - w.side * w.radius * (std::cos(out.angle) - std::cos(w.dir));
  return true;
}
