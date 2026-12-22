#include "sillcat.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <time.h>
#include <string>
#include <vector>
#include "cat_logic.h"
#include "fonts.h"
#include "messages.h"
#include "sillcat_paint.h"

namespace {

constexpr int16_t CARD_W = 208;
constexpr int16_t CARD_X = (SCREEN - CARD_W) / 2;
constexpr int16_t CARD_PAD = 14;
constexpr int16_t TEXT_W = 188;
constexpr int16_t LINE_TEXT = 29;
constexpr int16_t LINE_SMALL = 22;
constexpr int16_t ART_CARD_H = 152;  // the tallest card that leaves room for a picture
constexpr uint32_t INTRO_MS = 3000;
constexpr uint8_t BACKGROUND_NOW = 5;  // after the hearts and the four phases
constexpr int16_t BAND_H = SCREEN / 4;

const char MISSING_TEXT[] = "The message could not be loaded";

enum class State : uint8_t { Idle, Intro, Text, Drawing };
State state = State::Idle;
uint32_t startMs = 0;

// What the painters below need to know about the current card.
int16_t cardY, cardH;
bool showArt, cold;
uint8_t artIndex, background;
File drawing;  // open only while painting

void lineMessageSky(Rect r, int y, uint16_t* buf) {
  lineFill(WHOLE, SCENE_MESSAGE_SKY[y / BAND_H], r, y, buf);
}

FlyingHeart hearts[FLYING_HEARTS];
bool artMoved;  // the other frame of the picture
uint32_t frameMs;
int lastMinute;

void lineHearts(Rect r, int y, uint16_t* buf) {
  for (const FlyingHeart& h : hearts) lineSprite(SCENE_HEART, h.cell, h.x, h.y, false, r, y, buf);
}

void introLine(Rect r, int y, uint16_t* buf) {
  lineMessageSky(r, y, buf);
  lineHearts(r, y, buf);
  const SceneSprite& cat = (cold ? SCENE_CAT_COLD : SCENE_CAT)[static_cast<int>(Cat::Letter)];
  lineSprite(cat, 8, (SCREEN - cat.w * 8) / 2, 208 - cat.h * 8, false, r, y, buf);
}

// The heart beats, the sitting cat blinks and the walking one walks.
const SceneSprite& artNow(uint8_t& cell) {
  const SceneArt& art = SCENE_ART[artIndex];
  const SceneSprite* cats = cold ? SCENE_CAT_COLD : SCENE_CAT;
  cell = art.cell;
  if (artMoved && art.sprite.px == SCENE_HEART.px) cell--;
  if (artMoved && art.sprite.px == SCENE_CAT[static_cast<int>(Cat::Sit)].px) return cats[static_cast<int>(Cat::Blink)];
  if (artMoved && art.sprite.px == SCENE_CAT[static_cast<int>(Cat::WalkA)].px) return cats[static_cast<int>(Cat::WalkB)];
  return cold ? art.cold : art.sprite;
}

bool artMovesAt(uint32_t ms) {
  const uint8_t* px = SCENE_ART[artIndex].sprite.px;
  if (px == SCENE_HEART.px) return heartBeats(ms);
  if (px == SCENE_CAT[static_cast<int>(Cat::Sit)].px) return ms % 4000 < 200;
  return px == SCENE_CAT[static_cast<int>(Cat::WalkA)].px && ms / 250 % 2;
}

Rect artBox() {
  const SceneSprite& art = cold ? SCENE_ART[artIndex].cold : SCENE_ART[artIndex].sprite;
  const int w = art.w * SCENE_ART[artIndex].cell, h = art.h * SCENE_ART[artIndex].cell;
  const int x = (SCREEN - w) / 2;
  return {static_cast<int16_t>(x), static_cast<int16_t>(238 - h), static_cast<int16_t>(x + w), 238};
}

void textLine(Rect r, int y, uint16_t* buf) {
  uint16_t shadow = SCENE_MESSAGE_CARDSHADOW;
  if (background) {
    lineLandscape(r, y, buf);
    shadow = landscapeSill();
  } else {
    lineMessageSky(r, y, buf);
    lineHearts(r, y, buf);
  }
  const Rect card = {CARD_X, cardY, CARD_X + CARD_W, static_cast<int16_t>(cardY + cardH)};
  const Rect under = {CARD_X + 4, static_cast<int16_t>(card.y0 + 4), CARD_X + CARD_W + 4, static_cast<int16_t>(card.y1 + 4)};
  lineFill(under, shadow, r, y, buf);
  if (showArt) {
    uint8_t cell;
    const SceneSprite& art = artNow(cell);
    const Rect box = artBox();
    lineSprite(art, cell, (SCREEN - art.w * cell) / 2, box.y1 - (box.y1 - box.y0 + art.h * cell) / 2, false, r, y, buf);
  }
  lineFill(card, SCENE_MESSAGE_CARD, r, y, buf);  // over the pompom of a hat
  lineText(SCENE_MESSAGE_TEXT, 0, textCount(), r, y, buf);
}

void drawingLine(Rect r, int y, uint16_t* buf) {
  if (!drawing) drawing = LittleFS.open(MESSAGE_FILE, "r");
  uint8_t bytes[SCREEN / 2];
  const int from = r.x0 / 2;
  const size_t count = (r.x1 + 1) / 2 - from;
  const uint32_t at = static_cast<uint32_t>(y) * sizeof(bytes) + from;
  if (!drawing || (drawing.position() != at && !drawing.seek(at)) || drawing.read(bytes, count) != static_cast<int>(count)) {
    lineFill(WHOLE, SCENE_DRAW_PALETTE[0], r, y, buf);
    return;
  }
  for (int x = r.x0; x < r.x1; x++) {
    const uint8_t b = bytes[x / 2 - from];
    buf[x - r.x0] = SCENE_DRAW_PALETTE[x & 1 ? b & 0x0F : b >> 4];
  }
}

int minuteNow() {
  const time_t now = time(nullptr);
  struct tm tm;
  if (now < 1700000000 || !localtime_r(&now, &tm)) return -1;
  return tm.tm_hour * 60 + tm.tm_min;
}

void setLandscape() {
  landscapeRainbow(false);
  if (background == BACKGROUND_NOW) {  // the same sky as in the window
    landscapeSet(lastMinute < 0 ? Phase::Day : phaseAt(lastMinute / 60), messagesScene().weather, lastMinute);
  } else if (background) {
    landscapeSet(static_cast<Phase>(background - 1), Weather::Clear, lastMinute);
  }
}

Rect heartBox(const FlyingHeart& h) {
  return {h.x, h.y, static_cast<int16_t>(h.x + SCENE_HEART.w * h.cell), static_cast<int16_t>(h.y + SCENE_HEART.h * h.cell)};
}

void moveHearts() {
  for (uint8_t i = 0; i < FLYING_HEARTS; i++) hearts[i] = heartAt(i, frameMs);
}

// Everything that moves around the card.
void animate(TFT_eSPI& tft, LinePainter painter) {
  const uint32_t ms = millis();
  if (ms - frameMs < 60) return;
  frameMs = ms;
  if (painter == introLine || !background) {
    FlyingHeart old[FLYING_HEARTS];
    memcpy(old, hearts, sizeof(old));
    moveHearts();
    for (uint8_t i = 0; i < FLYING_HEARTS; i++) {
      if (abs(old[i].y - hearts[i].y) > 60) {  // it starts again from the bottom
        paint(tft, heartBox(old[i]), painter);
        paint(tft, heartBox(hearts[i]), painter);
      } else if (old[i].x != hearts[i].x || old[i].y != hearts[i].y) {
        paint(tft, unionRect(heartBox(old[i]), heartBox(hearts[i])), painter);
      }
    }
  }
  if (painter == introLine) return;
  if (background) {
    const int minute = minuteNow();
    if (minute != lastMinute) {  // the sun has moved
      lastMinute = minute;
      setLandscape();
      paint(tft, WHOLE, painter);
    }
    starsTick(tft, painter);
  }
  if (showArt && artMoved != artMovesAt(ms)) {
    artMoved = !artMoved;
    paint(tft, artBox(), painter);
  }
}

void drawTextScreen(TFT_eSPI& tft, bool forceMissing) {
  std::string text;
  if (forceMissing || !messagesText(text) || text.empty()) {
    text = MISSING_TEXT;
  }

  tft.loadFont(FontText);
  auto measure = [&tft](const std::string& s) { return (int)tft.textWidth(s.c_str()); };
  std::vector<std::string> lines = wrapText(text, TEXT_W, measure);
  int16_t lineH = LINE_TEXT;
  artIndex = messagesState().art;
  if (artIndex >= SCENE_ART_COUNT) artIndex = 0;
  auto cardHeight = [&] { return static_cast<int16_t>(lines.size()) * lineH + 2 * CARD_PAD; };
  // A chosen picture (not the default one) is worth a smaller font.
  if (lines.size() > 5 || (artIndex != 0 && cardHeight() > ART_CARD_H)) {
    tft.unloadFont();
    tft.loadFont(FontSmall);
    lineH = LINE_SMALL;
    lines = wrapText(text, TEXT_W, measure);
  }
  if (lines.size() > 9) lines.resize(9);

  cardH = cardHeight();
  showArt = cardH <= ART_CARD_H;
  cardY = !showArt ? (SCREEN - cardH) / 2 : cardH <= 100 ? 40 : 12;

  background = messagesState().background;
  if (background > BACKGROUND_NOW) background = 0;
  lastMinute = minuteNow();
  setLandscape();
  tft.unloadFont();
  const uint8_t* font = lineH == LINE_TEXT ? FontText : FontSmall;
  textClear();
  for (size_t i = 0; i < lines.size(); i++) {
    textAdd(tft, font, lines[i].c_str(), SCREEN / 2,
            cardY + CARD_PAD + static_cast<int16_t>(i) * lineH + lineH / 2);
  }
  paint(tft, WHOLE, textLine);
}

bool drawingReady() {
  File f = LittleFS.open(MESSAGE_FILE, "r");
  return f && f.size() == DRAWING_BYTES;
}

}  // namespace

void cardReset() {
  state = State::Idle;
  startMs = millis();
  cold = isFreezing(messagesScene());
  artMoved = false;
  frameMs = startMs;
  moveHearts();
}

void cardTick(TFT_eSPI& tft, bool draw, bool troll) {
  if (state == State::Idle) {
    paint(tft, WHOLE, introLine);
    state = State::Intro;
  } else if (state == State::Intro && static_cast<uint32_t>(millis() - startMs) >= INTRO_MS) {
    if (draw && drawingReady()) {
      paint(tft, WHOLE, drawingLine);
      state = State::Drawing;
    } else {
      drawTextScreen(tft, draw);
      state = State::Text;
    }
  }
  if (state != State::Drawing) animate(tft, state == State::Intro ? introLine : textLine);
  spiderTick(tft, troll, state == State::Intro ? introLine : state == State::Drawing ? drawingLine : textLine);
  if (drawing) drawing.close();
}
