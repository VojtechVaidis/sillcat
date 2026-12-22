#include <unity.h>
#include "scene_logic.h"
#include "spider_logic.h"

void setUp(void) {}
void tearDown(void) {}

void test_parse(void) {
  SceneState s{};
  TEST_ASSERT_TRUE(parseScene("4;-3;0;1;Vienna in 12 days", s));
  TEST_ASSERT_TRUE(s.weather == Weather::Snow && s.party == Party::None && s.trip && s.hasTemp);
  TEST_ASSERT_EQUAL_INT(-3, s.temp);
  TEST_ASSERT_EQUAL_STRING("Vienna in 12 days", s.note);
  TEST_ASSERT_TRUE(isFreezing(s));
  TEST_ASSERT_TRUE(parseScene("0;;2;0;", s));
  TEST_ASSERT_FALSE(s.hasTemp || isFreezing(s) || s.trip);
  TEST_ASSERT_TRUE(s.party == Party::Anniversary);
  TEST_ASSERT_TRUE(parseScene("0;0;0;0;", s));
  TEST_ASSERT_TRUE(isFreezing(s));
  TEST_ASSERT_TRUE(s.mood == Mood::Calm && s.things == 0);
  TEST_ASSERT_TRUE(parseScene("0;0;0;1,2,12;Today a, b", s));
  TEST_ASSERT_TRUE(s.trip && s.mood == Mood::Happy && s.things == 12);
  TEST_ASSERT_EQUAL_STRING("Today a, b", s.note);
  const char* bad[] = {"", "1;2;0", "9;0;0;0;", "0;0;21;0;", "0;0;0;0,3,0;", "0;0;0;0,0,100;", "0;0;0;x;", "0;200;0;0;",
                       "0;0;0;0;0123456789012345678901234567890123456789012345678901234567890123"};
  for (const char* text : bad) TEST_ASSERT_FALSE(parseScene(text, s));
  TEST_ASSERT_TRUE(isFreezing(s));  // a bad text changes nothing
}

void test_drops_stay_over_the_sill(void) {
  for (uint8_t f = 1; f <= 3; ++f) {
    for (uint8_t i = 0; i < DROPS; ++i) {
      for (uint32_t ms = 0; ms < 20000; ms += 50) {
        const Drop d = dropAt(static_cast<Fall>(f), i, ms);
        TEST_ASSERT_TRUE(d.x >= 0 && d.x + d.w <= 252 && d.y >= -16 && d.y < 208);
      }
    }
  }
}

void test_visit(void) {
  TEST_ASSERT_FALSE(visitAt(0).pair);
  int16_t last = visitAt(5000).x;
  TEST_ASSERT_TRUE(last <= -88);
  bool kiss = false;
  for (uint32_t t = 5050; t < VISIT_MS; t += 50) {
    const Visit v = visitAt(t);
    TEST_ASSERT_TRUE(v.pair && v.x >= last && v.x - last <= 4);
    kiss = kiss || v.kiss;
    last = v.x;
  }
  TEST_ASSERT_TRUE(kiss && last >= 238);
  uint32_t visits = 0;
  for (uint32_t ms = 0; ms < 6000000u; ms += 100) visits += visitTime(ms, 5) < 100 ? 1 : 0;
  TEST_ASSERT_EQUAL_UINT32(10, visits);
}

static uint32_t hunts(bool slow, Phase phase) {
  uint32_t caught = 0;
  CatActor cat{};
  uint32_t ms = 1000;
  for (uint32_t i = 0; i < 300; ++i) {
    const SpiderWalk w = makeSpiderWalk(catHash(i, 9));
    int16_t last = cat.x;
    bool gone = false;
    for (uint32_t t = 0; t < 8000; t += 50, ms += 50) {
      SpiderPose p;
      const bool there = !gone && spiderAt(w, t, p);
      const Prey prey = {there, slow, static_cast<int16_t>(there ? p.x : 0), static_cast<int16_t>(there ? p.y : 0)};
      CatFrame f;
      const bool placed = cat.placed;
      if (catStep(cat, ms, phase, 3, false, prey, f)) {
        gone = true;
        ++caught;
      }
      TEST_ASSERT_TRUE(f.x >= 0 && f.x <= 170);
      if (placed) TEST_ASSERT_TRUE(abs(f.x - last) <= 6);
      last = f.x;
    }
  }
  return caught;
}

void test_cat_hunts(void) {
  TEST_ASSERT_EQUAL_UINT32(0, hunts(false, Phase::Day));
  TEST_ASSERT_TRUE(hunts(true, Phase::Day) > 100);
  TEST_ASSERT_TRUE(hunts(true, Phase::Night) > 100);
}

void test_cat_leaves_and_returns(void) {
  CatActor cat{};
  CatFrame f;
  const Prey none{};
  uint32_t ms = 0;
  catStep(cat, ms, Phase::Day, 3, false, none, f);
  for (int i = 0; i < 100; ++i) catStep(cat, ms += 50, Phase::Day, 3, true, none, f);
  TEST_ASSERT_EQUAL_INT(CAT_AWAY, f.x);
  for (int i = 0; i < 100; ++i) catStep(cat, ms += 50, Phase::Night, 3, false, none, f);
  TEST_ASSERT_TRUE(f.pose == Cat::Sleep && f.x == 34);
}

void test_rain_splashes_and_snow_grows(void) {
  for (uint8_t i = 0; i < DROPS; ++i) {
    int splashes = 0;
    for (uint32_t ms = 1; ms < 5000; ++ms) {
      if (splashAt(i, ms) == 1 && splashAt(i, ms - 1) == 0) {
        ++splashes;
        TEST_ASSERT_TRUE(dropAt(Fall::Rain, i, ms - 1).y > 190);  // it has just reached the sill
      }
    }
    TEST_ASSERT_TRUE(splashes >= 5 && splashes <= 8);
  }
  TEST_ASSERT_EQUAL_UINT8(0, pileLevel(0));
  TEST_ASSERT_EQUAL_UINT8(PILE_LEVELS, pileLevel(4000000000u));
  for (uint8_t c = 0; c < 60; ++c) {
    TEST_ASSERT_EQUAL_UINT8(0, pileHeight(c, 0));
    TEST_ASSERT_TRUE(pileHeight(c, PILE_LEVELS) >= 4 && pileHeight(c, PILE_LEVELS) <= 2 * PILE_LEVELS);
  }
}

void test_sky_follows_the_clock(void) {
  Point last = discAt(SUNRISE);
  TEST_ASSERT_EQUAL_INT(20, last.x);
  for (int m = SUNRISE + 1; m < SUNSET; ++m) {
    const Point p = discAt(m);
    TEST_ASSERT_TRUE(p.x >= last.x && p.x <= 220 && p.y >= 120 && p.y <= 176);
    last = p;
  }
  TEST_ASSERT_TRUE(discAt(0).x < discAt(6 * 60).x);  // the moon does not jump at midnight
  TEST_ASSERT_TRUE(abs(discAt(1439).x - discAt(0).x) <= 1);
  TEST_ASSERT_EQUAL_UINT8(0, nextPhaseAmount(13 * 60));
  TEST_ASSERT_TRUE(nextPhaseAmount(16 * 60 + 30) > 120 && nextPhaseAmount(17 * 60) == 0);
  TEST_ASSERT_EQUAL_INT(11 * 60, minuteIn(Phase::Day, 11 * 60));
  TEST_ASSERT_TRUE(phaseAt(minuteIn(Phase::Evening, 11 * 60) / 60) == Phase::Evening);
  TEST_ASSERT_TRUE(phaseAt(minuteIn(Phase::Day, -1) / 60) == Phase::Day);
}

void test_hearts_rise(void) {
  for (uint8_t i = 0; i < FLYING_HEARTS; ++i) {
    for (uint32_t ms = 60; ms < 60000; ms += 60) {
      const FlyingHeart a = heartAt(i, ms - 60), b = heartAt(i, ms);
      TEST_ASSERT_TRUE(b.x >= -6 && b.x <= 230 && b.y > -40 && b.y <= 240);
      TEST_ASSERT_TRUE(b.y <= a.y || b.y > 230);
    }
  }
}

void test_shows(void) {
  SceneState s{};
  int seen[20] = {};
  for (uint32_t ms = 0; ms < 200u * 60000u; ms += 50) {
    const Show a = showAt(ms, ms, 3, Phase::Day, s);
    if (a.what != Party::None && a.t < 50) ++seen[static_cast<int>(a.what)];
    TEST_ASSERT_TRUE(a.what == Party::None || a.t < showLength(a.what));
    const Show night = showAt(ms, ms, 3, Phase::Night, s);
    TEST_ASSERT_TRUE(night.what == Party::None || night.what == Party::Star);
  }
  for (Party p : {Party::Tail, Party::Lick, Party::Stretch, Party::Yarn, Party::Bird}) {
    TEST_ASSERT_TRUE(seen[static_cast<int>(p)] > 10);
  }
  int joys = 0, turns = 0;
  for (uint32_t ms = 0; ms < 120000; ms += 50) {
    s.mood = Mood::Sad;
    TEST_ASSERT_TRUE(showAt(ms, ms, 3, Phase::Day, s).what == Party::None);
    turns += sadTurns(ms);
    s.mood = Mood::Happy;
    const Show joy = showAt(ms, ms, 3, Phase::Evening, s);
    TEST_ASSERT_TRUE(joy.what == Party::None || joy.what == Party::Joy);
    joys += joy.what == Party::Joy;
    TEST_ASSERT_TRUE(showAt(ms, ms, 3, Phase::Night, s).what != Party::Joy);
  }
  TEST_ASSERT_EQUAL_INT(6 * 60, joys);
  TEST_ASSERT_EQUAL_INT(10 * 70, turns);
  s.party = Party::Bird;
  TEST_ASSERT_TRUE(showAt(123456, 0, 3, Phase::Day, s).what == Party::Bird);
  TEST_ASSERT_EQUAL_UINT8(0, snowmanStage(0));
  TEST_ASSERT_EQUAL_UINT8(3, snowmanStage(4000000000u));
}

void test_snore_rises(void) {
  for (uint8_t i = 0; i < SNORES; ++i) {
    Snore last = snoreAt(i, 0);
    for (uint32_t ms = 50; ms < 20000; ms += 50) {
      const Snore z = snoreAt(i, ms);
      TEST_ASSERT_TRUE(z.x >= 104 && z.x + 5 * z.cell < 160 && z.y > 100 && z.y + 5 * z.cell < 208);
      TEST_ASSERT_TRUE(z.cell == 1 || (z.y <= last.y && z.cell >= last.cell));
      last = z;
    }
  }
}

void test_sparks_and_fireflies(void) {
  for (Fall fall : {Fall::Fireworks, Fall::Fireflies, Fall::Hearts, Fall::Leaves}) {
    int visible = 0;
    for (uint32_t ms = 0; ms < 30000; ms += 50) {
      for (uint8_t i = 0; i < DROPS; ++i) {
        const Drop d = dropAt(fall, i, ms);
        TEST_ASSERT_TRUE(d.color < 5 && d.x >= -10 && d.x < 262 && d.y >= -20 && d.y <= 212);
        visible += d.w > 0;
      }
    }
    TEST_ASSERT_TRUE(visible > 600);
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_parse);
  RUN_TEST(test_drops_stay_over_the_sill);
  RUN_TEST(test_rain_splashes_and_snow_grows);
  RUN_TEST(test_sky_follows_the_clock);
  RUN_TEST(test_hearts_rise);
  RUN_TEST(test_shows);
  RUN_TEST(test_snore_rises);
  RUN_TEST(test_sparks_and_fireflies);
  RUN_TEST(test_visit);
  RUN_TEST(test_cat_hunts);
  RUN_TEST(test_cat_leaves_and_returns);
  return UNITY_END();
}
