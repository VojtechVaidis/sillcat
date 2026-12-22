#pragma once
#include <TFT_eSPI.h>
#include "messages_logic.h"
#include "scene_data.h"
#include "scene_logic.h"
// Composes the screen line by line and sends whole lines, so nothing blinks,
// not even when the spider runs over a text.

constexpr int16_t SCREEN = 240;
struct Rect {
  int16_t x0, y0, x1, y1;  // x1, y1 exclusive
};
constexpr Rect WHOLE = {0, 0, SCREEN, SCREEN};
Rect unionRect(Rect a, Rect b);

// Writes line y of a picture, from r.x0 to r.x1, to buf. r lies inside the screen.
typedef void (*LinePainter)(Rect r, int y, uint16_t* buf);
void paint(TFT_eSPI& tft, Rect r, LinePainter painter);  // the spider goes on top
// Moves the spider of the troll mode over the picture. Call in every loop.
void spiderTick(TFT_eSPI& tft, bool wanted, LinePainter painter);
Prey spiderPrey();  // for the cat
void spiderCaught(TFT_eSPI& tft, LinePainter painter);

// Layers for the painters.
// minute = minutes since midnight, -1 when unknown. The sun and the colours follow it.
void landscapeSet(Phase phase, Weather weather, int minute);
void landscapeRainbow(bool shown);
uint16_t landscapeText();  // readable on this sky
uint16_t landscapeSill();
void starsTick(TFT_eSPI& tft, LinePainter painter);
void lineLandscape(Rect r, int y, uint16_t* buf);
void lineFill(Rect box, uint16_t color, Rect r, int y, uint16_t* buf);
void lineSprite(const SceneSprite& sp, int cell, int sx, int sy, bool flip, Rect r, int y, uint16_t* buf);
// Texts of the current picture, centred on cx, cy. textAdd returns the box of all texts so far.
void textClear();
Rect textAdd(TFT_eSPI& tft, const uint8_t* font, const char* text, int cx, int cy);
uint8_t textCount();  // letters so far, to draw a part of them in another colour
void lineText(uint16_t color, uint8_t first, uint8_t end, Rect r, int y, uint16_t* buf);
