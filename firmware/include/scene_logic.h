#pragma once
// Pure rules of the window: weather, calendar, visits and the hunting cat.
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include "cat_logic.h"

enum class Weather : uint8_t { Clear, Clouds, Fog, Rain, Snow, Storm };  // order as in planner.py
// What the server asks for: a celebration, a season or one of the small shows. Same order as in planner.py.
enum class Party : uint8_t {
  None, Birthday, Anniversary, Visit, Christmas, Fireworks, Valentine, Leaves, Fireflies, Rainbow,
  Bird, Yarn, Star, Tail, Lick, Stretch, Catch, Scare, Snowman, Picnic, Joy
};
enum class Mood : uint8_t { Calm, Sad, Happy };  // same
struct SceneState {
  Weather weather;
  bool hasTemp;
  int8_t temp;
  Party party;
  bool trip;
  Mood mood;
  uint8_t things;  // how many of them are in the window
  char note[64];
};

// "weather;temperature;party;trip,mood,things;note"
inline bool parseScene(const char* text, SceneState& out) {
  SceneState s{};
  const char* part[5] = {text};
  for (int i = 1; i < 5; ++i) {
    const char* sep = strchr(part[i - 1], ';');
    if (!sep) return false;
    part[i] = sep + 1;
  }
  const int weather = atoi(part[0]), temp = atoi(part[1]), party = atoi(part[2]);
  if (weather < 0 || weather > 5 || party < 0 || party > static_cast<int>(Party::Joy) || temp < -99 || temp > 99) return false;
  if (strlen(part[4]) >= sizeof(s.note)) return false;
  s.weather = static_cast<Weather>(weather);
  s.hasTemp = *part[1] != ';';
  s.temp = static_cast<int8_t>(temp);
  s.party = static_cast<Party>(party);
  char* end;
  s.trip = strtol(part[3], &end, 10) == 1;
  const long mood = *end == ',' ? strtol(end + 1, &end, 10) : 0;
  const long things = *end == ',' ? strtol(end + 1, &end, 10) : 0;
  if (*end != ';' || mood < 0 || mood > static_cast<long>(Mood::Happy) || things < 0 || things > 99) return false;
  s.mood = static_cast<Mood>(mood);
  s.things = static_cast<uint8_t>(things);
  strcpy(s.note, part[4]);
  out = s;
  return true;
}

inline bool isFreezing(const SceneState& s) { return s.hasTemp && s.temp <= 0; }
inline bool isWet(const SceneState& s) { return s.weather == Weather::Rain || s.weather == Weather::Storm; }

// The sky moves with the clock. minute = minutes since midnight.
struct Point {
  int16_t x, y;
};
constexpr int SUNRISE = 7 * 60, SUNSET = 22 * 60;  // the same hours as in phaseAt
// The sun by day and the moon by night: from the hills on the left to the hills on the right.
inline Point discAt(int minute) {
  const bool day = minute >= SUNRISE && minute < SUNSET;
  const float part = day ? (minute - SUNRISE) / float(SUNSET - SUNRISE)
                         : (minute + 1440 - SUNSET) % 1440 / float(1440 - SUNSET + SUNRISE);
  return {static_cast<int16_t>(20 + 200 * part), static_cast<int16_t>(176 - 56 * sinf(3.14159f * part))};
}
// In the last hour of a phase the colours slowly become those of the next one, 0 to 255.
inline uint8_t nextPhaseAmount(int minute) {
  const int ends[4] = {7 * 60, 10 * 60, 17 * 60, 22 * 60};
  for (int end : ends) {
    if (minute < end && minute >= end - 60) return static_cast<uint8_t>((minute - end + 60) * 255 / 60);
  }
  return 0;
}
// The minute that a landscape of the phase shows: now when it fits, else a typical one.
inline int minuteIn(Phase phase, int now) {
  if (now >= 0 && phaseAt(now / 60) == phase) return now;
  static const int TYPICAL[4] = {8 * 60 + 30, 13 * 60 + 30, 20 * 60 + 30, 60};
  return TYPICAL[static_cast<uint8_t>(phase)];
}

// Hearts rising behind a message.
constexpr uint8_t FLYING_HEARTS = 9;
struct FlyingHeart {
  int16_t x, y;
  uint8_t cell;
};
inline FlyingHeart heartAt(uint8_t i, uint32_t ms) {
  const uint32_t h = catHash(i + 1u, 99u);
  const uint8_t cell = static_cast<uint8_t>(3u + i % 3u);  // the near ones are big and fast
  const uint32_t way = (ms % 3600000u) * (cell * 7u + h % 5u) / 1000u + (h >> 8) % 280u;
  const uint32_t sway = (ms / 160u + h) % 24u;
  return {static_cast<int16_t>(i * 26u + (h >> 16) % 8u + (sway < 12u ? sway : 24u - sway) - 6u),
          static_cast<int16_t>(240 - static_cast<int>(way % 280u)), cell};
}
// A heart beats: true for the short moment when it is smaller.
inline bool heartBeats(uint32_t ms) { return ms % 1200u < 160u; }

// The letters z rise from the sleeping cat, sway and grow.
constexpr uint8_t SNORES = 3;
struct Snore {
  int16_t x, y;
  uint8_t cell;
};
inline Snore snoreAt(uint8_t i, uint32_t ms) {
  const int t = static_cast<int>((ms + i * 1500u) % 4500u);
  const int sway = t / 120 % 12;
  return {static_cast<int16_t>(104 + t / 180 + (sway < 6 ? sway : 12 - sway)), static_cast<int16_t>(160 - t / 90),
          static_cast<uint8_t>(t < 1100 ? 1 : t < 2700 ? 2 : 3)};
}

enum class Fall : uint8_t { None, Rain, Snow, Confetti, Fireworks, Hearts, Leaves, Fireflies };
constexpr uint8_t DROPS = 22;
struct Drop {
  int16_t x, y;
  uint8_t w, h, color;  // color: which of the confetti colours
};
inline uint32_t dropWay(Fall fall, uint8_t i, uint32_t ms) {
  const uint32_t h = catHash(i + 1u, 77u);
  const uint32_t speed = fall == Fall::Rain ? 260u + h % 80u  // pixels per second
                         : fall == Fall::Snow ? 22u + i % 3u * 14u + h % 8u : 34u + h % 26u;
  return (ms % 3600000u) * speed / 1000u + (h >> 8) % 224u;
}
// Two rockets in turn, each one falls apart into a ring of 11 sparks.
constexpr uint32_t ROCKET_MS = 2200;
inline Drop sparkAt(uint8_t i, uint32_t ms) {
  static const int8_t COS[11] = {64, 54, 27, -9, -42, -61, -61, -42, -9, 27, 54};
  static const int8_t SIN[11] = {0, 35, 58, 63, 48, 18, -18, -48, -63, -58, -35};
  const uint32_t rocket = i / 11u;
  const uint32_t t = ms + rocket * (ROCKET_MS / 2);
  const uint32_t h = catHash(t / ROCKET_MS, rocket + 31u);
  const int age = static_cast<int>(t % ROCKET_MS);
  const int cx = 45 + static_cast<int>(h % 150u), cy = 45 + static_cast<int>((h >> 8) % 70u);
  const uint8_t color = static_cast<uint8_t>((h >> 16) % 5u);
  if (age < 700) {  // the rocket, one spark is enough
    if (i % 11u) return {0, 0, 0, 0, 0};
    return {static_cast<int16_t>(cx), static_cast<int16_t>(200 - (200 - cy) * age / 700), 3, 8, 1};
  }
  if (age > 1900) return {0, 0, 0, 0, 0};
  const int r = 48 - (1900 - age) * (1900 - age) / 30000;  // quick at first
  const int fallen = (age - 700) * (age - 700) / 90000;
  const uint8_t size = age < 1500 ? 4 : 2;
  return {static_cast<int16_t>(cx + COS[i % 11u] * r / 64), static_cast<int16_t>(cy + SIN[i % 11u] * r / 64 + fallen),
          size, size, color};
}
// A firefly wanders over the hills and shines only for a while.
inline Drop fireflyAt(uint8_t i, uint32_t ms) {
  const uint32_t h = catHash(i + 1u, 55u);
  const uint32_t t = ms + h % 9000u;
  if (i >= 9 || t % 3000u > 1700u) return {0, 0, 0, 0, 0};
  const int dx = static_cast<int>(t / 90u % 60u), dy = static_cast<int>(t / 140u % 36u);
  return {static_cast<int16_t>(i * 25 + (dx < 30 ? dx : 60 - dx)),
          static_cast<int16_t>(118 + (h >> 8) % 60u + (dy < 18 ? dy : 36 - dy)), 3, 3, 0};
}
inline Drop dropAt(Fall fall, uint8_t i, uint32_t ms) {
  if (fall == Fall::Fireworks) return sparkAt(i, ms);
  if (fall == Fall::Fireflies) return fireflyAt(i, ms);
  const uint32_t h = catHash(i + 1u, 77u);
  const uint8_t size = static_cast<uint8_t>(2u + i % 3u * 2u);  // of a snowflake: the near ones are big and fast
  const uint32_t way = dropWay(fall, i, ms);
  const int16_t y = static_cast<int16_t>(way % 224u) - 16;
  int16_t x = static_cast<int16_t>(i * 11u + (h >> 16) % 9u);
  if (fall == Fall::Rain) return {x, y, 2, 12, 0};
  const uint32_t sway = (ms / 180u + h) % 12u;  // there and back
  x = static_cast<int16_t>(x + (sway < 6u ? sway : 12u - sway));
  if (fall == Fall::Snow) return {x, y, size, size, 0};
  if (fall == Fall::Hearts || fall == Fall::Leaves) {
    if (i % 2u) return {0, 0, 0, 0, 0};
    if (fall == Fall::Hearts) return {x, y, 14, 12, 0};
    const bool flat = (ms / 300u + i) % 2u;
    return {static_cast<int16_t>(x + (sway < 6u ? sway : 12u - sway)), y, static_cast<uint8_t>(flat ? 7 : 4),
            static_cast<uint8_t>(flat ? 4 : 6), static_cast<uint8_t>(i / 2u % 5u)};
  }
  return {x, y, 4, static_cast<uint8_t>((ms / 200u + i) % 2u ? 6 : 3), static_cast<uint8_t>(i % 5u)};
}

// A drop splashes on the sill while it already falls again from the top. 0 = no splash, else 1 to 3.
inline uint8_t splashAt(uint8_t i, uint32_t ms) {
  const uint32_t way = dropWay(Fall::Rain, i, ms) % 224u;
  return way < 42u ? static_cast<uint8_t>(way / 14u + 1u) : 0;
}

// Snow stays on the sill and grows. One column is 4 px wide, the level rises from 0 to PILE_LEVELS.
constexpr uint8_t PILE_LEVELS = 7;
inline uint8_t pileLevel(uint32_t snowingMs) {
  const uint32_t level = snowingMs / 12000u;
  return level < PILE_LEVELS ? static_cast<uint8_t>(level) : PILE_LEVELS;
}
inline uint8_t pileHeight(uint8_t column, uint8_t level) {
  static const uint8_t WAVE[12] = {4, 5, 6, 7, 7, 6, 5, 4, 3, 2, 2, 3};
  const uint8_t most = WAVE[(column + column / 12u * 5u) % 12u];
  return static_cast<uint8_t>((level < most ? level : most) * 2u);
}

// We come for a walk instead of the cat.
constexpr uint32_t VISIT_MS = 18000;
struct Visit {
  bool pair, kiss;
  int16_t x;
};
inline Visit visitAt(uint32_t t) {
  if (t < 5000) return {false, false, 0};  // the cat leaves first
  if (t < 9000) return {true, false, static_cast<int16_t>(-88 + static_cast<int32_t>(t - 5000) * 164 / 4000)};
  if (t < 13500) return {true, true, 76};
  return {true, false, static_cast<int16_t>(76 + static_cast<int32_t>(t - 13500) * 166 / 4500)};
}
// Once in ten minutes. Returns the time since the start of the visit, or VISIT_MS when there is none.
inline uint32_t visitTime(uint32_t ms, uint32_t seed) {
  const uint32_t start = 60000u + catHash(ms / 600000u, seed ^ 0x55u) % 500000u;
  const uint32_t t = ms % 600000u;
  return t >= start && t - start < VISIT_MS ? t - start : VISIT_MS;
}

// Small shows of the cat and its friends, one about every minute.
inline uint32_t showLength(Party show) {
  switch (show) {
    case Party::Bird: return 10000;
    case Party::Yarn: return 6500;
    case Party::Star: return 900;
    case Party::Tail: return 3600;
    case Party::Lick: return 4000;
    case Party::Stretch: return 2500;
    case Party::Catch: return 5000;
    case Party::Scare: return 4500;
    case Party::Joy: return 3000;
    default: return 0;
  }
}
struct Show {
  Party what;  // None = the cat minds its own business
  uint32_t t;  // since the start of the show
};
// since = time since the server asked for the show. It repeats with a pause.
inline Show showAt(uint32_t ms, uint32_t since, uint32_t seed, Phase phase, const SceneState& s) {
  const uint32_t asked = showLength(s.party);
  if (asked) {
    const uint32_t t = since % (asked + 2000u);
    return t < asked ? Show{s.party, t} : Show{Party::None, 0};
  }
  if (phase != Phase::Night && s.mood == Mood::Sad) return {Party::None, 0};  // it does not want to play
  if (phase != Phase::Night && s.mood == Mood::Happy) {
    const uint32_t t = ms % 20000u;
    return t < showLength(Party::Joy) ? Show{Party::Joy, t} : Show{Party::None, 0};
  }
  const uint32_t h = catHash(ms / 60000u, seed ^ 0x77u);
  Party what;
  if (phase == Phase::Night) {
    what = s.weather == Weather::Clear ? Party::Star : Party::None;
  } else {
    const Party calm[5] = {Party::Tail, Party::Lick, Party::Stretch, Party::Yarn, Party::Bird};
    what = calm[(h >> 8) % 5u];
    if (s.weather == Weather::Snow && h % 2u) what = Party::Catch;
    if (s.weather == Weather::Storm && h % 2u) what = Party::Scare;
    if (isWet(s) && what == Party::Bird) what = Party::Lick;
  }
  const uint32_t t = ms % 60000u, start = 4000u + (h >> 16) % 44000u;
  if (t < start || t - start >= showLength(what)) return {Party::None, 0};
  return {what, t - start};
}
// A sad cat looks out of the window and now and then turns back to us.
inline bool sadTurns(uint32_t ms) { return ms % 12000u < 3500u; }
// 1 to 3, how much of the snowman is built.
inline uint8_t snowmanStage(uint32_t snowingMs) {
  const uint32_t stage = snowingMs / 60000u;
  return static_cast<uint8_t>(stage < 3u ? stage : 3u);
}

struct Prey {
  bool there, slow;  // slow = this one can be caught
  int16_t x, y;
};
struct CatActor {
  bool placed;
  int16_t x;
  uint8_t jump;   // tick of the jump, 0 = on the ground
  uint8_t rest;   // ticks before the next jump
  uint8_t happy;  // ticks of joy after a catch
};
constexpr int16_t CAT_AWAY = -85;
inline int16_t jumpHeight(uint8_t tick) {
  return tick == 0 || tick >= 10 ? 0 : static_cast<int16_t>(tick * (10 - tick) * 2);
}

// Call every 50 ms. Returns true at the moment the cat catches the spider.
inline bool catStep(CatActor& cat, uint32_t ms, Phase phase, uint32_t seed, bool away, const Prey& prey,
                    CatFrame& out) {
  const CatFrame home = catAt(ms, phase, seed);
  if (!cat.placed) {
    cat.placed = true;
    cat.x = away ? CAT_AWAY : home.x;
  }
  if (cat.rest) --cat.rest;
  if (cat.happy) {
    --cat.happy;
    cat.jump = 0;
    out = {ms / 400u % 2u ? Cat::Blink : Cat::Sit, cat.x, false};
    return false;
  }
  const bool hunting = prey.there && !away;
  if (!hunting && !away && !cat.jump && abs(home.x - cat.x) <= 6) {
    cat.x = home.x;
    out = home;
    return false;
  }
  int16_t goal = away ? CAT_AWAY : home.x;
  if (hunting) goal = prey.x < 40 ? 0 : prey.x > 205 ? 165 : static_cast<int16_t>(prey.x - 40);
  const int16_t speed = hunting ? 6 : 3;
  const int16_t way = goal - cat.x;
  if (abs(way) <= speed) cat.x = goal;
  else cat.x = static_cast<int16_t>(cat.x + (way > 0 ? speed : -speed));
  const bool walks = abs(way) > speed;
  out = {!walks ? Cat::Sit : ms / 100u % 2u ? Cat::WalkA : Cat::WalkB, cat.x, walks && way < 0};
  if (cat.jump && ++cat.jump > 10) {
    cat.jump = 0;
    cat.rest = 20;
  }
  if (!hunting) return false;
  if (!cat.jump && !cat.rest && abs(way) <= 14 && prey.y > 70) cat.jump = 1;
  if (cat.jump) {
    out.pose = Cat::WalkA;
    const int16_t head = static_cast<int16_t>(165 - jumpHeight(cat.jump));
    if (prey.slow && abs(prey.x - cat.x - 40) < 36 && abs(prey.y - head) < 32) {
      cat.happy = 40;
      return true;
    }
  }
  return false;
}
