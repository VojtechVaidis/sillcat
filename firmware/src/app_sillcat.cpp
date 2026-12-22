#include "app.h"
#include <Arduino.h>
#include <time.h>
#include "messages.h"
#include "sillcat.h"
#include "scene_data.h"
#include "screen.h"

static View shownView;
static uint32_t shownId;
static bool drawn;
static uint32_t demoId, demoStart;

// The scene of the running demo, or null. One pass for every number from the server.
static const SceneDemo* demoNow() {
  if (messagesDemo() != demoId) {
    demoId = messagesDemo();
    demoStart = millis();
  }
  const uint32_t index = (millis() - demoStart) / SCENE_DEMO_MS;
  static uint32_t finished;  // so that it does not return after millis() overflows
  if (demoId == finished || demoId == 0) return nullptr;
  static SceneDemo now;
  static uint8_t loaded = 255;
  if (index < SCENE_DEMO_COUNT) {
    if (loaded != index) memcpy_P(&now, &SCENE_DEMO[index], sizeof(now));
    loaded = index;
    return &now;
  }
  finished = demoId;
  return nullptr;
}

static uint32_t midnightAfter(uint32_t epoch) {
  time_t t = epoch;
  struct tm tm;
  localtime_r(&t, &tm);
  tm.tm_mday += 1;
  tm.tm_hour = tm.tm_min = tm.tm_sec = 0;
  tm.tm_isdst = -1;
  return static_cast<uint32_t>(mktime(&tm));
}

void appSetup(TFT_eSPI& tft) {
  tft.fillScreen(TFT_BLACK);
  drawn = false;
}

void appLoop(TFT_eSPI& tft, bool wifiOk) {
  time_t now = time(nullptr);
  struct tm tm;
  bool valid = now > 1700000000 && localtime_r(&now, &tm);
  Phase phase = valid ? phaseAt(tm.tm_hour) : Phase::Day;
  const MsgState& msg = messagesState();
  View view = valid ? viewAt(msg, now, midnightAfter(msg.shownAt)) : View::Window;

  const SceneDemo* demo = demoNow();
  if (demo) {
    tm.tm_hour = demo->minute / 60;
    tm.tm_min = demo->minute % 60;
    view = View::Window;
  }

  // A message that stays for long must not light up the room all night.
  bool fresh = view == View::Message && now - static_cast<time_t>(msg.shownAt) < 3600;

  if (!drawn || view != shownView || msg.id != shownId) {
    bool toMessage = view == View::Message;
    if (toMessage) cardReset();
    else if (!drawn || shownView == View::Message) windowReset();
    shownView = view;
    shownId = msg.id;
    drawn = true;
  }
  screenBrightness(phase != Phase::Night ? 100 : fresh || demo ? 30 : messagesScene().party == Party::Fireworks ? 60 : 8);
  if (view == View::Message) cardTick(tft, msg.draw, messagesTroll());
  else if (demo) windowTick(tft, valid ? &tm : nullptr, phaseAt(tm.tm_hour), false, wifiOk, demo->troll, demo->text, true);
  else windowTick(tft, valid ? &tm : nullptr, phase, view == View::WindowHeart, wifiOk, messagesTroll(), messagesSceneText(), false);
}
