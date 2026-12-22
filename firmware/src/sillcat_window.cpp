#include "sillcat.h"
#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include "fonts.h"
#include "sillcat_paint.h"

namespace {

constexpr int CELL_CAT = 5;
constexpr int CELL_HEART = 4;
constexpr int CELL_PAIR = 4;
constexpr int FLOOR = 208;
constexpr int TIME_Y = 45;
constexpr int DATE_Y = 86;
constexpr uint16_t WIFI_OFF_COLOR = 0xF4C9;  // #f59a4a
constexpr Rect HEART_BOX = {204, 12, 204 + 7 * CELL_HEART, 12 + 6 * CELL_HEART};
constexpr Rect WIFI_BOX = {228, 228, 234, 234};

Phase curPhase;
bool phaseInit;
bool needRedraw;
bool textInit;
bool lastNowValid;
int lastHour, lastMin, lastDay, lastMon, lastYear, lastWday;
char timeText[8];
char dateText[40];
bool lastHeart;
bool heartSmall;  // it beats
Rect textBox;

uint32_t catSeed;
bool seedInit;
CatActor cat;
uint32_t lastTickMs;
SceneState scene;
char sceneText[96];
uint32_t sceneStart;
bool inDemo;  // short scenes, nothing random
uint8_t noteFrom;   // the first letter on the sill

// Everything that moves over the landscape, from the back to the front.
struct Item {
  const SceneSprite* sprite;  // nullptr = nothing
  int16_t x, y;
  uint8_t cell;
  bool flip;
};
enum Slot : uint8_t { CLOUD_A, CLOUD_B, BOLT, STAR, SNOWMAN, TREE, UMBRELLA, SUITCASE, CAT, CAKE, PAIR, TOY, LOVE,
                      SNORE, SLOTS = SNORE + SNORES };
constexpr Slot BEHIND_DROPS = SNOWMAN, BEHIND_THINGS = UMBRELLA;  // slots before this one
Item items[SLOTS];
Fall fall;
uint32_t dropMs;  // time of the drops on the screen
uint32_t snowMs;  // when it began to snow
uint8_t pile;     // level of the snow on the sill
constexpr Rect PILE_BOX = {0, FLOOR - 2 * PILE_LEVELS, SCREEN, FLOOR + 4};
bool squareShown;

const char* const WEEKDAYS[7] = {
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
const char* const MONTHS[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

Rect itemBox(const Item& it) {
  if (!it.sprite) return {SCREEN, SCREEN, 0, 0};
  return {it.x, it.y, static_cast<int16_t>(it.x + it.sprite->w * it.cell),
          static_cast<int16_t>(it.y + it.sprite->h * it.cell)};
}

void lineItems(uint8_t from, uint8_t to, Rect r, int y, uint16_t* buf) {
  for (uint8_t i = from; i < to; i++) {
    const Item& it = items[i];
    if (it.sprite) lineSprite(*it.sprite, it.cell, it.x, it.y, it.flip, r, y, buf);
  }
}

void lineDrops(Rect r, int y, uint16_t* buf) {
  if (fall == Fall::None || y >= FLOOR) return;
  const uint16_t color = fall == Fall::Rain ? 0xA65D : fall == Fall::Fireflies ? SCENE_FIREFLY : 0xFFFF;
  const bool colored = fall == Fall::Confetti || fall == Fall::Fireworks;
  for (uint8_t i = 0; i < DROPS; i++) {
    const Drop d = dropAt(fall, i, dropMs);
    if (y < d.y || y >= d.y + d.h) continue;
    if (fall == Fall::Hearts) {
      lineSprite(SCENE_HEART, 2, d.x, d.y, false, r, y, buf);
      continue;
    }
    lineFill({d.x, d.y, static_cast<int16_t>(d.x + d.w), static_cast<int16_t>(d.y + d.h)},
             colored ? SCENE_CONFETTI[d.color] : fall == Fall::Leaves ? SCENE_LEAVES[d.color] : color, r, y, buf);
  }
}

// The things that stay in the window, one more for every month together.
void lineThings(Rect r, int y, uint16_t* buf) {
  for (uint8_t i = 0; i < scene.things && i < SCENE_THING_COUNT; i++) {
    SceneThing t;
    memcpy_P(&t, &SCENE_THINGS[i], sizeof(t));
    lineSprite(t.sprite, t.cell, t.x, t.y, false, r, y, buf);
  }
}

Rect splashBox(const Drop& d) {
  return {static_cast<int16_t>(d.x - 8), FLOOR - 10, static_cast<int16_t>(d.x + 10), FLOOR};
}

// What the weather leaves on the sill, in front of the feet.
void lineSill(Rect r, int y, uint16_t* buf) {
  if (y < PILE_BOX.y0 || y >= PILE_BOX.y1) return;
  if (fall == Fall::Rain) {
    for (uint8_t i = 0; i < DROPS; i++) {
      const uint8_t splash = splashAt(i, dropMs);
      if (!splash) continue;
      static const uint8_t UP[3] = {4, 8, 4};
      const int16_t x = dropAt(fall, i, dropMs).x, top = FLOOR - UP[splash - 1];
      const int16_t side = splash * 2;
      lineFill({static_cast<int16_t>(x - side), top, static_cast<int16_t>(x - side + 2), static_cast<int16_t>(top + 2)}, 0xDF1F, r, y, buf);
      lineFill({static_cast<int16_t>(x + side), top, static_cast<int16_t>(x + side + 2), static_cast<int16_t>(top + 2)}, 0xDF1F, r, y, buf);
    }
  } else if (fall == Fall::Snow && pile) {
    for (int x = r.x0; x < r.x1; x++) {
      if (y >= FLOOR - pileHeight(x / 4, pile)) buf[x - r.x0] = y >= FLOOR ? 0xCEBC : 0xFFFF;
    }
  }
}

void windowLine(Rect r, int y, uint16_t* buf) {
  lineLandscape(r, y, buf);
  lineItems(0, BEHIND_DROPS, r, y, buf);
  lineDrops(r, y, buf);
  lineItems(BEHIND_DROPS, BEHIND_THINGS, r, y, buf);
  lineThings(r, y, buf);
  lineText(landscapeText(), 0, noteFrom, r, y, buf);
  lineText(SCENE_MESSAGE_CARD, noteFrom, textCount(), r, y, buf);
  if (lastHeart) lineSprite(SCENE_HEART, heartSmall ? CELL_HEART - 1 : CELL_HEART,
                            HEART_BOX.x0 + heartSmall * 3, HEART_BOX.y0 + heartSmall * 3, false, r, y, buf);
  lineItems(BEHIND_THINGS, SLOTS, r, y, buf);
  lineSill(r, y, buf);
  if (squareShown) lineFill(WIFI_BOX, WIFI_OFF_COLOR, r, y, buf);
}

void standOn(Item& it, const SceneSprite& sprite, uint8_t cell, int x, bool flip = false) {
  it = {&sprite, static_cast<int16_t>(x), static_cast<int16_t>(FLOOR - sprite.h * cell), cell, flip};
}

int16_t between(int from, int to, uint32_t t, uint32_t length) {
  return static_cast<int16_t>(from + (to - from) * static_cast<int32_t>(t) / static_cast<int32_t>(length));
}

// Moves the cat and its toy in a show. The cat walks home by itself afterwards.
void play(Show show, uint32_t ms, bool cold, Item (&next)[SLOTS]) {
  static int16_t start;  // where the cat was
  static Party last;
  if (show.what != last) start = cat.x;
  last = show.what;
  const uint32_t t = show.t;
  if (show.what == Party::Star) {
    next[STAR] = {&SCENE_METEOR, between(210, 40, t, 900), between(4, 100, t, 900), 3, false};
    return;
  }
  const SceneSprite* cats = cold ? SCENE_CAT_COLD : SCENE_CAT;
  const SceneSprite* more = cold ? SCENE_CAT_MORE_COLD : SCENE_CAT_MORE;
  const SceneSprite* sit = &cats[static_cast<int>(ms % 4000 < 200 ? Cat::Blink : Cat::Sit)];
  const SceneSprite* walk = &cats[static_cast<int>(ms / 100 % 2 ? Cat::WalkA : Cat::WalkB)];
  const SceneSprite* pose = sit;
  bool flip = false;
  int lift = 0, shake = 0;
  if (show.what == Party::Tail) {
    pose = walk;
    flip = t / 220 % 2;
  } else if (show.what == Party::Lick) {
    pose = t / 350 % 3 ? &more[0] : &cats[static_cast<int>(Cat::Blink)];
  } else if (show.what == Party::Stretch) {
    pose = &more[1];
  } else if (show.what == Party::Catch) {
    lift = jumpHeight(static_cast<uint8_t>(t % 1600 / 50 < 10 ? t % 1600 / 50 : 0));
    if (lift) pose = &cats[static_cast<int>(Cat::WalkA)];
  } else if (show.what == Party::Joy) {
    const uint32_t tick = t % 1000 / 50;
    lift = jumpHeight(static_cast<uint8_t>(tick < 10 ? tick : 0));
    pose = &cats[static_cast<int>(Cat::Blink)];
    next[LOVE] = {&SCENE_HEART, static_cast<int16_t>(cat.x + 24), static_cast<int16_t>(FLOOR - 96 - lift - ms / 120 % 8), 3, false};
  } else if (show.what == Party::Scare) {
    if (t < 300) next[BOLT] = {&SCENE_BOLT, 150, 100, 7, false};
    if (t < 1300) {
      pose = &more[2];
      shake = t / 50 % 2 * 2;
    } else {
      flip = start < 80;
      pose = walk;
      if (cat.x > CAT_AWAY && cat.x < SCREEN) cat.x += flip ? -9 : 9;
    }
  } else if (show.what == Party::Yarn) {
    const bool ornament = scene.party == Party::Christmas;
    const int hit = start + 72;
    int x, y = FLOOR - 28;
    if (ornament && t < 500) {  // it falls from the tree
      x = 190;
      y = between(130, FLOOR - 28, t * t / 500, 500);
    } else if (t < 2500) {
      x = ornament ? between(190, hit, t - 500, 2000) : between(SCREEN, hit, t, 2500);
    } else {
      x = hit + (t < 2900 ? 0 : static_cast<int>(t - 2900) * 9 / 100);
      if (t < 2900) pose = &more[0];
      else if (cat.x < 165) {
        cat.x += 3;
        pose = walk;
      }
    }
    next[TOY] = {ornament ? &SCENE_ORNAMENT : &SCENE_YARN, static_cast<int16_t>(x), static_cast<int16_t>(y), 4,
                 x / 14 % 2 != 0};
  } else if (show.what == Party::Bird) {
    const bool right = start < 90;  // it sits down far from the cat
    const int perch = right ? 186 : 14, ground = FLOOR - SCENE_BIRD[2].h * 4;
    const SceneSprite* wings = &SCENE_BIRD[t / 150 % 2];
    Item& bird = next[TOY];
    if (t < 2000) {
      bird = {wings, between(right ? SCREEN : -40, perch, t, 2000), between(100, ground, t, 2000), 4, !right};
    } else if (t < 7500) {
      const bool hop = t % 900 < 150;
      bird = {&SCENE_BIRD[2], static_cast<int16_t>(perch), static_cast<int16_t>(ground - hop * 6), 4, t / 1300 % 2 != 0};
      if (t > 4500 && abs(perch - cat.x) > 90) {  // the cat creeps up
        cat.x += right ? 1 : -1;
        pose = &cats[static_cast<int>(ms / 250 % 2 ? Cat::WalkA : Cat::WalkB)];
        flip = !right;
      }
    } else {
      bird = {wings, between(perch, right ? SCREEN + 4 : -44, t - 7500, 2500), between(ground, 90, t - 7500, 2500), 4, right};
    }
  }
  if (cat.x > CAT_AWAY && cat.x < SCREEN) {
    standOn(next[CAT], *pose, CELL_CAT, cat.x + shake, flip);
    next[CAT].y -= lift;
  }
}

// Puts everything to its place for this moment. Returns true when the cat has just caught the spider.
bool arrange(uint32_t ms, Item (&next)[SLOTS]) {
  for (Item& it : next) it = {nullptr, 0, 0, 0, false};
  const uint32_t since = ms - sceneStart;
  const bool cold = isFreezing(scene), wet = isWet(scene);

  if (scene.weather != Weather::Clear && scene.weather != Weather::Fog) {
    const SceneSprite& cloud = curPhase == Phase::Night ? SCENE_CLOUD_NIGHT : SCENE_CLOUD;
    const uint32_t shift = ms / 300 * 2;
    next[CLOUD_A] = {&cloud, static_cast<int16_t>((shift + 40) % 320 - 76), 102, 4, false};
    next[CLOUD_B] = {&cloud, static_cast<int16_t>((shift + 200) % 320 - 76), 116, 4, true};
    if (scene.weather == Weather::Storm && since % 6000 >= 1000 && since % 6000 < 1250) {
      const Item& under = next[since / 6000 % 2 ? CLOUD_A : CLOUD_B];
      next[BOLT] = {&SCENE_BOLT, static_cast<int16_t>(under.x + 24), static_cast<int16_t>(under.y + 22), 5, false};
    }
  }

  const bool tree = scene.party == Party::Christmas;
  if (tree) standOn(next[TREE], SCENE_TREE[ms / 700 % 2], 4, 170);
  if (scene.weather == Weather::Snow) {
    const uint8_t stage = scene.party == Party::Snowman ? (since < 4500 ? since / 1500 + 1 : 3) : snowmanStage(ms - snowMs);
    if (stage) standOn(next[SNOWMAN], SCENE_SNOWMAN[stage - 1], 4, tree ? 4 : 190);
  }

  const bool fireworks = scene.party == Party::Fireworks;
  const Phase catPhase = fireworks ? Phase::Evening : curPhase;  // nobody sleeps on New Year's Eve
  const Prey prey = spiderPrey();
  const int rise = ms / 120 % 8;  // of the heart
  Visit visit = {false, false, 0};
  bool away = false;
  if (scene.party == Party::Birthday || scene.party == Party::Anniversary) {
    visit = {true, since % 12000 < 3500, 34};
    away = true;
    standOn(next[CAKE], SCENE_CAKE, 5, 152);
  } else {
    const uint32_t t = scene.party == Party::Visit || scene.party == Party::Picnic ? (since + inDemo * 6500) % 24000
                       : curPhase == Phase::Night || prey.there || inDemo ? VISIT_MS : visitTime(ms, catSeed);
    if (t < VISIT_MS) {
      visit = visitAt(t);
      away = true;
    }
  }
  if (visit.pair) {
    const bool dance = scene.party == Party::Anniversary && !visit.kiss;
    const bool walks = !visit.kiss && scene.party != Party::Birthday;
    const int pose = visit.kiss ? 3 : !walks ? 2 : ms / (dance ? 350 : 200) % 2;
    if (dance) {
      const int sway = ms / 100 % 24;
      visit.x += (sway < 12 ? sway : 24 - sway) * 2 - 12;
      next[TOY] = {&SCENE_NOTE, static_cast<int16_t>(120 + sway), static_cast<int16_t>(150 - ms / 60 % 40), 4, false};
    } else if (visit.kiss && (scene.party == Party::Picnic || (scene.hasTemp && scene.temp >= 18 && !wet && away && !next[CAKE].sprite))) {
      standOn(next[TOY], SCENE_BASKET, 5, 166);
    }
    standOn(next[PAIR], (cold ? SCENE_PAIR_COLD : SCENE_PAIR)[pose], CELL_PAIR, visit.x, dance && ms / 1400 % 2);
    if (dance) next[PAIR].y -= ms / 175 % 2 * 4;
    if (visit.kiss) next[LOVE] = {&SCENE_HEART, static_cast<int16_t>(visit.x + 26), static_cast<int16_t>(108 - rise), 4, false};
    if (wet) next[UMBRELLA] = {&SCENE_UMBRELLA, static_cast<int16_t>(visit.x + 4), static_cast<int16_t>(next[PAIR].y - 26), 5, false};
  }

  CatFrame f;
  const Show show = away || prey.there || cat.happy || !cat.placed || (inDemo && !showLength(scene.party))
                        ? Show{Party::None, 0}
                        : showAt(ms, since, catSeed, catPhase, scene);
  // Only the falling star does not need the cat.
  play(show, ms, cold, next);
  if (show.what != Party::None && show.what != Party::Star) return false;
  const bool caught = catStep(cat, ms, catPhase, catSeed, away, prey, f);
  if (f.x > CAT_AWAY) {
    Item& it = next[CAT];
    standOn(it, (cold ? SCENE_CAT_COLD : SCENE_CAT)[static_cast<uint8_t>(f.pose)], CELL_CAT, f.x, f.flip);
    if (f.pose == Cat::Sleep) {
      for (uint8_t i = 0; i < SNORES; i++) {
        const Snore z = snoreAt(i, ms);
        next[SNORE + i] = {&SCENE_SNORE, z.x, z.y, z.cell, false};
      }
    }
    const bool calm = !cat.jump && !cat.happy && !prey.there;
    if (scene.mood == Mood::Sad && calm && (f.pose == Cat::Sit || f.pose == Cat::Blink || f.pose == Cat::Yawn)) {
      const uint32_t moodMs = inDemo ? since + 9500 : ms;  // a demo shows both
      standOn(it, (cold ? SCENE_CAT_MORE_COLD : SCENE_CAT_MORE)[sadTurns(moodMs) ? 4 : 3], CELL_CAT, f.x);
    }
    if (cat.happy) next[LOVE] = {&SCENE_HEART, static_cast<int16_t>(f.x + 24), static_cast<int16_t>(it.y - 26 - rise), 3, false};
    if (wet && calm && !visit.pair) {
      next[UMBRELLA] = {&SCENE_UMBRELLA, f.x, static_cast<int16_t>(it.y - 28), 5, f.flip};
    }
    if (scene.trip && calm) standOn(next[SUITCASE], SCENE_SUITCASE, 5, f.x > 110 ? f.x - 48 : f.x + 74);
    it.y -= jumpHeight(cat.jump);
  }
  return caught;
}

bool sameItem(const Item& a, const Item& b) {
  return a.sprite == b.sprite && a.x == b.x && a.y == b.y && a.cell == b.cell && a.flip == b.flip;
}

void windowMove(TFT_eSPI& tft, uint32_t ms) {
  Item next[SLOTS];
  const bool caught = arrange(ms, next);
  Rect dirty[SLOTS];
  for (uint8_t i = 0; i < SLOTS; i++) {
    dirty[i] = sameItem(items[i], next[i]) ? Rect{SCREEN, SCREEN, 0, 0} : unionRect(itemBox(items[i]), itemBox(next[i]));
    items[i] = next[i];
  }
  const uint32_t before = dropMs;
  dropMs = ms;
  for (const Rect& box : dirty) paint(tft, box, windowLine);
  const uint8_t level = pileLevel(ms - snowMs);
  if (fall == Fall::Snow && level != pile) {
    pile = level;
    paint(tft, PILE_BOX, windowLine);
  }
  for (uint8_t i = 0; fall != Fall::None && i < DROPS; i++) {
    if (fall == Fall::Rain && splashAt(i, before) != splashAt(i, ms)) paint(tft, splashBox(dropAt(fall, i, ms)), windowLine);
    const Drop a = dropAt(fall, i, before), b = dropAt(fall, i, ms);
    const Rect from = {a.x, a.y, static_cast<int16_t>(a.x + a.w), static_cast<int16_t>(a.y + a.h)};
    const Rect to = {b.x, b.y, static_cast<int16_t>(b.x + b.w), static_cast<int16_t>(b.y + b.h)};
    if (a.w && b.w && abs(a.y - b.y) < 40 && abs(a.x - b.x) < 40) {
      paint(tft, unionRect(from, to), windowLine);
    } else {  // it starts again from the top
      paint(tft, from, windowLine);
      paint(tft, to, windowLine);
    }
  }
  if (caught) spiderCaught(tft, windowLine);
}

}  // namespace

void windowReset() {
  needRedraw = true;
  phaseInit = false;  // a message may have changed the landscape
}

void windowTick(TFT_eSPI& tft, const struct tm* now, Phase phase, bool heart,
                bool wifiOk, bool troll, const char* wanted, bool demo) {
  bool phaseChanged = !phaseInit || phase != curPhase || strcmp(sceneText, wanted) != 0;
  if (phaseChanged) {
    if (!parseScene(wanted, scene)) scene = SceneState{};
    snprintf(sceneText, sizeof(sceneText), "%s", wanted);
    sceneStart = millis();
    if (demo || inDemo) cat = CatActor{};  // at its place at once
    inDemo = demo;
    const bool party = scene.party == Party::Birthday || scene.party == Party::Anniversary;
    const Fall fell = fall;
    fall = party ? Fall::Confetti
           : scene.party == Party::Fireworks ? Fall::Fireworks
           : isWet(scene) ? Fall::Rain
           : scene.weather == Weather::Snow ? Fall::Snow
           : scene.party == Party::Valentine ? Fall::Hearts
           : scene.party == Party::Leaves && phase != Phase::Night ? Fall::Leaves
           : scene.party == Party::Fireflies && (phase == Phase::Night || phase == Phase::Evening) ? Fall::Fireflies
           : Fall::None;
    landscapeRainbow(scene.party == Party::Rainbow && phase != Phase::Night);
    if (fall != fell || demo) snowMs = millis() - (demo ? 60000 : 0);  // a demo is too short for the snow to grow
    curPhase = phase;
    phaseInit = true;
  }

  bool nowValid = now != nullptr;
  bool timeChanged = !textInit || nowValid != lastNowValid ||
                     (nowValid && (now->tm_hour != lastHour || now->tm_min != lastMin));
  bool dateChanged =
      !textInit || nowValid != lastNowValid ||
      (nowValid && (now->tm_mday != lastDay || now->tm_mon != lastMon ||
                    now->tm_year != lastYear || now->tm_wday != lastWday));
  if (phaseChanged || timeChanged) {  // the sun moves every minute
    landscapeSet(phase, scene.weather, now ? now->tm_hour * 60 + now->tm_min : -1);
  }
  const bool full = needRedraw || phaseChanged || timeChanged;
  bool textChanged = timeChanged || dateChanged || !textInit;

  if (textChanged || full) {
    if (now) {
      snprintf(timeText, sizeof(timeText), "%d:%02d", now->tm_hour, now->tm_min);
      snprintf(dateText, sizeof(dateText), "%s %d %s", WEEKDAYS[now->tm_wday],
               now->tm_mday, MONTHS[now->tm_mon]);
    } else {
      strcpy(timeText, "--:--");
      strcpy(dateText, "Waiting for time…");
    }
    const Rect oldBox = textBox;
    textClear();
    textAdd(tft, FontTime, timeText, SCREEN / 2, TIME_Y);
    textBox = textAdd(tft, FontText, dateText, SCREEN / 2, DATE_Y);
    const Rect dirty = unionRect(oldBox, textBox);
    if (scene.hasTemp) {
      char temp[8];
      snprintf(temp, sizeof(temp), "%d°", scene.temp);
      textAdd(tft, FontSmall, temp, 24, 21);
    }
    noteFrom = textCount();
    textAdd(tft, FontSmall, scene.note, SCREEN / 2, 226);
    if (!full) paint(tft, dirty, windowLine);
    textInit = true;
    lastNowValid = nowValid;
    if (nowValid) {
      lastHour = now->tm_hour;
      lastMin = now->tm_min;
      lastDay = now->tm_mday;
      lastMon = now->tm_mon;
      lastYear = now->tm_year;
      lastWday = now->tm_wday;
    }
  }

  if (!seedInit) {
    catSeed = ESP.getChipId();
    seedInit = true;
  }
  const uint32_t ms = millis();
  if (full) {
    lastTickMs = dropMs = ms;
    pile = pileLevel(ms - snowMs);
    const bool caught = arrange(ms, items);
    lastHeart = heart;
    squareShown = !wifiOk;
    needRedraw = false;
    paint(tft, WHOLE, windowLine);
    if (caught) spiderCaught(tft, windowLine);
  }
  const bool small = heartBeats(ms);
  if (heart != lastHeart || (heart && small != heartSmall)) {
    lastHeart = heart;
    heartSmall = small;
    paint(tft, HEART_BOX, windowLine);
  }
  if (squareShown == wifiOk) {
    squareShown = !wifiOk;
    paint(tft, WIFI_BOX, windowLine);
  }
  if (ms - lastTickMs >= 50) {
    lastTickMs = ms;
    windowMove(tft, ms);
  }
  starsTick(tft, windowLine);
  spiderTick(tft, troll, windowLine);
}
