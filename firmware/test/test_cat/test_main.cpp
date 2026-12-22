#include <unity.h>
#include <cstdlib>
#include "cat_logic.h"

void setUp(void) {}
void tearDown(void) {}

void test_cat_sleeps_at_night(void) {
  for (uint32_t seed = 0; seed < 5; ++seed) {
    for (uint32_t ms = 0; ms < 3600000u; ms += 9973u) {
      CatFrame f = catAt(ms, Phase::Night, seed);
      TEST_ASSERT_EQUAL_INT(Cat::Sleep, f.pose);
      TEST_ASSERT_EQUAL_INT(34, f.x);
      TEST_ASSERT_FALSE(f.flip);
    }
  }
}

void test_cat_stays_on_screen(void) {
  const uint32_t dayMs = 24u * 3600u * 1000u;
  for (uint32_t seed = 1; seed <= 3; ++seed) {
    CatFrame prev = catAt(0, Phase::Day, seed);
    TEST_ASSERT_TRUE(prev.x >= 0 && prev.x <= 170);
    for (uint32_t ms = 100; ms < dayMs; ms += 100) {
      CatFrame f = catAt(ms, Phase::Day, seed);
      TEST_ASSERT_TRUE(f.x >= 0 && f.x <= 170);
      TEST_ASSERT_TRUE(std::abs((int)f.x - (int)prev.x) <= 5);
      TEST_ASSERT_TRUE(f.pose != Cat::Sleep && f.pose != Cat::Letter);
      prev = f;
    }
  }
  // Same inputs always give the same frame.
  CatFrame a = catAt(1234567, Phase::Day, 42);
  CatFrame b = catAt(1234567, Phase::Day, 42);
  TEST_ASSERT_EQUAL_INT(a.pose, b.pose);
  TEST_ASSERT_EQUAL_INT(a.x, b.x);
  TEST_ASSERT_EQUAL(a.flip, b.flip);
}

void test_cat_mostly_sits(void) {
  for (uint32_t seed = 1; seed <= 5; ++seed) {
    int total = 0, calm = 0;
    for (uint32_t ms = 0; ms < 3600000u; ms += 100u) {
      CatFrame f = catAt(ms, Phase::Day, seed);
      ++total;
      if (f.pose == Cat::Sit || f.pose == Cat::Blink) ++calm;
    }
    TEST_ASSERT_TRUE(calm * 100 >= total * 60);
  }
}

void test_cat_does_everything(void) {
  bool seen[7] = {false, false, false, false, false, false, false};
  for (uint32_t ms = 0; ms < 3600000u; ms += 100u) {
    seen[(int)catAt(ms, Phase::Day, 1).pose] = true;
  }
  TEST_ASSERT_TRUE(seen[(int)Cat::Sit]);
  TEST_ASSERT_TRUE(seen[(int)Cat::Blink]);
  TEST_ASSERT_TRUE(seen[(int)Cat::Yawn]);
  TEST_ASSERT_TRUE(seen[(int)Cat::WalkA]);
  TEST_ASSERT_TRUE(seen[(int)Cat::WalkB]);
}

static bool isWalk(Cat p) { return p == Cat::WalkA || p == Cat::WalkB; }

void test_cat_faces_walk_direction(void) {
  bool sawLeft = false, sawRight = false;
  for (uint32_t seed = 1; seed <= 5; ++seed) {
    for (uint32_t ms = 0; ms < 3600000u; ms += 100u) {
      CatFrame a = catAt(ms, Phase::Day, seed);
      if (!isWalk(a.pose)) continue;
      CatFrame b = catAt(ms + 200u, Phase::Day, seed);
      if (!isWalk(b.pose)) continue;
      TEST_ASSERT_TRUE(b.x != a.x);
      TEST_ASSERT_EQUAL(b.x < a.x, a.flip);
      if (a.flip) sawLeft = true;
      else sawRight = true;
    }
  }
  TEST_ASSERT_TRUE(sawLeft);
  TEST_ASSERT_TRUE(sawRight);
}

void test_cat_handles_wraparound(void) {
  const uint32_t start = 0xFFFFFFFFu - 60000u;
  for (uint32_t seed = 1; seed <= 3; ++seed) {
    for (uint32_t i = 0; i < 120000u; i += 100u) {
      const uint32_t ms = start + i;  // wraps past 2^32
      CatFrame f = catAt(ms, Phase::Day, seed);
      TEST_ASSERT_TRUE(f.x >= 0 && f.x <= 170);
      TEST_ASSERT_TRUE(f.pose != Cat::Letter);
      CatFrame night = catAt(ms, Phase::Night, seed);
      TEST_ASSERT_EQUAL_INT(Cat::Sleep, night.pose);
      TEST_ASSERT_EQUAL_INT(34, night.x);
    }
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_cat_sleeps_at_night);
  RUN_TEST(test_cat_stays_on_screen);
  RUN_TEST(test_cat_mostly_sits);
  RUN_TEST(test_cat_does_everything);
  RUN_TEST(test_cat_faces_walk_direction);
  RUN_TEST(test_cat_handles_wraparound);
  return UNITY_END();
}
