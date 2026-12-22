#include <unity.h>
#include "spider_logic.h"

void setUp(void) {}
void tearDown(void) {}

static uint32_t rnd(uint32_t i) {
  uint32_t x = i * 0x9E3779B1u;
  x ^= x >> 15;
  x *= 0x85EBCA6Bu;
  return x ^ (x >> 13);
}
static bool hidden(const SpiderPose& p) {
  return std::fmax(std::fabs(p.x - 120), std::fabs(p.y - 120)) > 153;
}

void test_walk_is_smooth_and_crosses_the_screen(void) {
  for (uint32_t i = 0; i < 2000; ++i) {
    const SpiderWalk w = makeSpiderWalk(rnd(i));
    SpiderPose p, last;
    TEST_ASSERT_TRUE(spiderAt(w, 0, last));
    TEST_ASSERT_TRUE(hidden(last));
    bool inside = false;
    uint32_t ms = 10;
    for (; spiderAt(w, ms, p); ms += 10) {
      TEST_ASSERT_FLOAT_WITHIN(0.3f, 1.8f, std::hypot(p.x - last.x, p.y - last.y));
      // The head points where the spider goes.
      TEST_ASSERT_TRUE((p.x - last.x) * std::cos(p.angle) + (p.y - last.y) * std::sin(p.angle) > 1.4f);
      if (std::fabs(p.x - 120) < 90 && std::fabs(p.y - 120) < 90) inside = true;
      last = p;
      TEST_ASSERT_TRUE(ms < 6000);
    }
    TEST_ASSERT_TRUE(inside);
    TEST_ASSERT_TRUE(hidden(last));
  }
}

void test_walks_differ(void) {
  bool loop = false, straight = false, corner = false, edge = false;
  for (uint32_t i = 0; i < 100; ++i) {
    const SpiderWalk w = makeSpiderWalk(rnd(i));
    (w.radius > 0 ? loop : straight) = true;
    const bool isCorner = std::fabs(std::fabs(w.x0 - 120) - 156) < 0.1f && std::fabs(std::fabs(w.y0 - 120) - 156) < 0.1f;
    (isCorner ? corner : edge) = true;
  }
  TEST_ASSERT_TRUE(loop && straight && corner && edge);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_walk_is_smooth_and_crosses_the_screen);
  RUN_TEST(test_walks_differ);
  return UNITY_END();
}
