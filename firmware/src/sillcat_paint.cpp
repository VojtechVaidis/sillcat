#include "sillcat_paint.h"
#include <Arduino.h>
#include <math.h>
#include "spider_logic.h"

namespace {

constexpr uint16_t STAR_COLOR = 0xFF55;  // #ffe9a8

uint16_t lineBuf[SCREEN];

Phase phase;
bool starry, rainbow;
bool openSky;      // the sun, the moon and the stars are visible
ScenePhase look;   // colours of the landscape, changed by the weather
uint8_t hillBackY[60];
uint8_t hillFrontY[60];

// Outline of one letter inside the font in flash.
struct Glyph {
  const uint8_t* alpha;
  uint8_t x, y, w, h;
};
constexpr uint8_t GLYPHS_MAX = 120;  // the longest message
Glyph glyphs[GLYPHS_MAX];
uint8_t glyphCount;
Rect textBox;

constexpr int SPIDER_REACH = 34;  // from the centre to the farthest foot
bool spiderOn, spiderWalking, spiderSlow;
uint32_t spiderMs;  // start of the walk, or its end while the spider is away
SpiderWalk spiderWalk;
SpiderPose spider;

uint8_t starOff = 7;  // the star that has just blinked, 7 = none
const uint8_t STAR_X[7] = {20, 60, 104, 222, 150, 210, 24};
const uint8_t STAR_Y[7] = {26, 110, 120, 30, 104, 140, 84};

uint8_t bandOf(int y) {
  if (y >= 166) return 4;
  if (y >= 124) return 3;
  if (y >= 83) return 2;
  if (y >= 41) return 1;
  return 0;
}

int floorDiv4(int v) {
  return v >= 0 ? (v >> 2) : -(((-v) + 3) >> 2);
}

bool inDisc(int x, int y, int cx, int cy, int r) {
  // Matches the preview's 4 px cells anchored at (cx - r, cy - r).
  int i = -r + 4 * floorDiv4(x - (cx - r));
  int j = -r + 4 * floorDiv4(y - (cy - r));
  return i * i + j * j <= r * r;
}

// Mixes two RGB565 colours, alpha 0 to 255.
uint16_t blend(uint8_t alpha, uint16_t fg, uint16_t bg) {
  uint32_t rb = bg & 0xF81F, g = bg & 0x07E0;
  rb += ((fg & 0xF81F) - rb) * (alpha >> 2) >> 6;
  g += ((fg & 0x07E0) - g) * alpha >> 8;
  return (rb & 0xF81F) | (g & 0x07E0);
}

uint16_t sceneColorAt(uint16_t x, uint16_t y) {
  const ScenePhase& p = look;
  int xi = x, yi = y;
  if (yi >= 208) return yi < 212 ? p.sillEdge : p.sill;
  int col = xi >> 2;
  if (yi >= hillFrontY[col]) return p.hillFront;
  if (yi >= hillBackY[col]) return p.hillBack;
  if (rainbow && yi >= 100) {
    const int i = (xi & ~3) - 118, j = (yi & ~3) - 204;
    const int d = i * i + j * j;
    static const int16_t RINGS[7] = {10404, 9409, 8464, 7569, 6724, 5929, 5184};  // squares of 102 to 72
    if (d < RINGS[0] && d >= RINGS[6]) {
      int k = 0;
      while (d < RINGS[k + 1]) k++;
      return blend(150, SCENE_RAINBOW[k], p.sky[bandOf(yi)]);
    }
  }
  if (!openSky) return p.sky[bandOf(yi)];
  if (phase == Phase::Night &&
      inDisc(xi, yi, p.discX + 8, p.discY - 6, p.discR - 2)) {
    return p.sky[bandOf(yi)];
  }
  if (inDisc(xi, yi, p.discX, p.discY, p.discR)) return p.disc;
  if (starry) {
    for (int i = 0; i < 7; i++) {
      if (i != starOff && xi >= STAR_X[i] && xi < STAR_X[i] + 4 && yi >= STAR_Y[i] &&
          yi < STAR_Y[i] + 4) {
        return STAR_COLOR;
      }
    }
  }
  return p.sky[bandOf(yi)];
}

Rect clipRect(Rect r) {
  if (r.x0 < 0) r.x0 = 0;
  if (r.y0 < 0) r.y0 = 0;
  if (r.x1 > SCREEN) r.x1 = SCREEN;
  if (r.y1 > SCREEN) r.y1 = SCREEN;
  return r;
}

int brightness(uint16_t c) { return (c >> 11) * 2 * 3 + (c >> 5 & 63) * 6 + (c & 31) * 2; }

int contrast(uint16_t a, uint16_t b) { return abs(brightness(a) - brightness(b)); }

Rect spiderBox(const SpiderPose& p) {
  const int x = static_cast<int>(floorf(p.x)), y = static_cast<int>(floorf(p.y));
  return {static_cast<int16_t>(x - SPIDER_REACH), static_cast<int16_t>(y - SPIDER_REACH),
          static_cast<int16_t>(x + SPIDER_REACH), static_cast<int16_t>(y + SPIDER_REACH)};
}

// Turned by the heading: every 2x2 block of the screen looks up its cell
// of the sprite. A cell is 2 px and cosQ, sinQ have 10 fraction bits, hence the shift by 11.
void lineSpider(int cosQ, int sinQ, Rect r, int y, uint16_t* buf) {
  const Rect box = spiderBox(spider);
  if (y < box.y0 || y >= box.y1) return;
  const SceneSprite& sp = SCENE_SPIDER[spider.frame];
  const int cx = box.x0 + SPIDER_REACH, cy = box.y0 + SPIDER_REACH;
  const int from = box.x0 > r.x0 ? box.x0 : r.x0;
  const int to = box.x1 < r.x1 ? box.x1 : r.x1;
  const int dy = (y & ~1) + 1 - cy;
  for (int x = from; x < to; x++) {
    const int dx = (x & ~1) + 1 - cx;
    const int col = (dx * cosQ + dy * sinQ + sp.w * 1024) >> 11;
    const int row = (dy * cosQ - dx * sinQ + sp.h * 1024) >> 11;
    if (col < 0 || col >= sp.w || row < 0 || row >= sp.h) continue;
    const uint8_t idx = pgm_read_byte(sp.px + row * sp.w + col);
    if (idx) buf[x - r.x0] = SCENE_SPRITE_COLORS[idx];
  }
}

}  // namespace

Rect unionRect(Rect a, Rect b) {
  if (a.x0 > a.x1) return b;
  if (b.x0 > b.x1) return a;
  Rect r;
  r.x0 = a.x0 < b.x0 ? a.x0 : b.x0;
  r.y0 = a.y0 < b.y0 ? a.y0 : b.y0;
  r.x1 = a.x1 > b.x1 ? a.x1 : b.x1;
  r.y1 = a.y1 > b.y1 ? a.y1 : b.y1;
  return r;
}

void landscapeSet(Phase newPhase, Weather weather, int minute) {
  phase = newPhase;
  openSky = weather == Weather::Clear;
  minute = minuteIn(phase, minute);
  look = SCENE_PHASES[static_cast<uint8_t>(phase)];
  const ScenePhase& next = SCENE_PHASES[(static_cast<uint8_t>(phase) + 1) % 4];
  const uint8_t mix = nextPhaseAmount(minute);
  starry = phase == Phase::Night && mix < 100;  // they fade before the morning
  for (uint8_t i = 0; i < 5; i++) look.sky[i] = blend(mix, next.sky[i], look.sky[i]);
  look.hillBack = blend(mix, next.hillBack, look.hillBack);
  look.hillFront = blend(mix, next.hillFront, look.hillFront);
  look.sill = blend(mix, next.sill, look.sill);
  look.sillEdge = blend(mix, next.sillEdge, look.sillEdge);
  const Point disc = discAt(minute);
  look.discX = disc.x;
  look.discY = disc.y;
  const SceneWeather& w = SCENE_WEATHERS[static_cast<uint8_t>(weather)];
  const uint16_t tint = phase == Phase::Night ? w.night : w.day;
  for (uint16_t& color : look.sky) color = blend(w.sky, tint, color);
  if (contrast(next.text, look.sky[1]) > contrast(look.text, look.sky[1]) && mix) look.text = next.text;
  look.hillBack = blend(w.hills, tint, look.hillBack);
  look.hillFront = blend(w.hills, tint, look.hillFront);
  for (int c = 0; c < 60; c++) {
    float x = c * 4.0f;
    int hb = static_cast<int>(floorf((26.0f + 12.0f * sinf(x / 34.0f)) / 4.0f + 0.5f)) * 4;
    int hf = static_cast<int>(floorf((12.0f + 8.0f * sinf(x / 22.0f + 2.0f)) / 4.0f + 0.5f)) * 4;
    hillBackY[c] = static_cast<uint8_t>(196 - hb);
    hillFrontY[c] = static_cast<uint8_t>(204 - hf);
  }
}

void landscapeRainbow(bool shown) { rainbow = shown; }

uint16_t landscapeText() { return look.text; }

uint16_t landscapeSill() { return look.sill; }

// Now and then one star goes out for a moment.
void starsTick(TFT_eSPI& tft, LinePainter painter) {
  const uint32_t beat = millis() / 350;
  const uint8_t off = starry && openSky && beat % 2 ? catHash(beat, 5) % 7 : 7;
  if (off == starOff) return;
  const uint8_t before = starOff;
  starOff = off;
  for (uint8_t i : {before, off}) {
    if (i == 7) continue;
    const int16_t x = STAR_X[i], y = STAR_Y[i];
    paint(tft, {x, y, static_cast<int16_t>(x + 4), static_cast<int16_t>(y + 4)}, painter);
  }
}

void lineLandscape(Rect r, int y, uint16_t* buf) {
  for (int x = r.x0; x < r.x1; x++) {
    buf[x - r.x0] = sceneColorAt(static_cast<uint16_t>(x), static_cast<uint16_t>(y));
  }
}

void lineFill(Rect box, uint16_t color, Rect r, int y, uint16_t* buf) {
  if (y < box.y0 || y >= box.y1) return;
  const int to = box.x1 < r.x1 ? box.x1 : r.x1;
  for (int x = box.x0 > r.x0 ? box.x0 : r.x0; x < to; x++) buf[x - r.x0] = color;
}

void lineSprite(const SceneSprite& sp, int cell, int sx, int sy, bool flip, Rect r, int y, uint16_t* buf) {
  if (y < sy || y >= sy + sp.h * cell) return;
  const uint8_t* row = sp.px + (y - sy) / cell * sp.w;
  const int from = sx > r.x0 ? sx : r.x0;
  const int to = sx + sp.w * cell < r.x1 ? sx + sp.w * cell : r.x1;
  for (int x = from; x < to; x++) {
    int col = (x - sx) / cell;
    if (flip) col = sp.w - 1 - col;
    const uint8_t idx = pgm_read_byte(row + col);
    if (idx) buf[x - r.x0] = SCENE_SPRITE_COLORS[idx];
  }
}

void textClear() {
  glyphCount = 0;
  textBox = {SCREEN, SCREEN, 0, 0};
}

// Placed the same way as TFT_eSPI does with MC_DATUM.
Rect textAdd(TFT_eSPI& tft, const uint8_t* font, const char* text, int cx, int cy) {
  tft.loadFont(font);
  int x = cx - tft.textWidth(text) / 2;
  const int y = cy - tft.fontHeight() / 2;
  while (*text) {
    uint16_t code = tft.decodeUTF8(static_cast<uint8_t>(*text++));
    if (!code) continue;  // the middle of a longer character
    uint16_t n;
    if (code == ' ' || !tft.getUnicodeIndex(code, &n)) {
      x += tft.gFont.spaceWidth;
      continue;
    }
    if (glyphCount < GLYPHS_MAX) {
      const int gx = x + tft.gdX[n];
      const int gy = y + tft.gFont.maxAscent - tft.gdY[n];
      glyphs[glyphCount++] = {font + tft.gBitmap[n], static_cast<uint8_t>(gx < 0 ? 0 : gx),
                              static_cast<uint8_t>(gy < 0 ? 0 : gy), tft.gWidth[n], tft.gHeight[n]};
      textBox = unionRect(textBox, {static_cast<int16_t>(gx), static_cast<int16_t>(gy),
                                    static_cast<int16_t>(gx + tft.gWidth[n]),
                                    static_cast<int16_t>(gy + tft.gHeight[n])});
    }
    x += tft.gxAdvance[n];
  }
  tft.unloadFont();
  return textBox;
}

uint8_t textCount() { return glyphCount; }

void lineText(uint16_t color, uint8_t first, uint8_t end, Rect r, int y, uint16_t* buf) {
  for (uint8_t i = first; i < end; i++) {
    const Glyph& g = glyphs[i];
    if (y < g.y || y >= g.y + g.h) continue;
    const uint8_t* row = g.alpha + (y - g.y) * g.w;
    const int from = g.x > r.x0 ? g.x : r.x0;
    const int to = g.x + g.w < r.x1 ? g.x + g.w : r.x1;
    for (int x = from; x < to; x++) {
      const uint8_t alpha = pgm_read_byte(row + x - g.x);
      uint16_t& px = buf[x - r.x0];
      if (alpha == 0xFF) px = color;
      else if (alpha) px = blend(alpha, color, px);
    }
  }
}

void paint(TFT_eSPI& tft, Rect r, LinePainter painter) {
  r = clipRect(r);
  if (r.x0 >= r.x1 || r.y0 >= r.y1) return;
  const int cosQ = spiderWalking ? static_cast<int>(cosf(spider.angle) * 1024) : 0;
  const int sinQ = spiderWalking ? static_cast<int>(sinf(spider.angle) * 1024) : 0;
  tft.setSwapBytes(true);
  for (int y = r.y0; y < r.y1; y++) {
    painter(r, y, lineBuf);
    if (spiderWalking) lineSpider(cosQ, sinQ, r, y, lineBuf);
    tft.pushImage(r.x0, y, r.x1 - r.x0, 1, lineBuf);
    if ((y & 15) == 15) yield();
  }
}

void spiderTick(TFT_eSPI& tft, bool wanted, LinePainter painter) {
  const uint32_t ms = millis();
  static uint32_t lastFrame;
  if (wanted != spiderOn) {
    if (spiderWalking) {
      spiderWalking = false;
      paint(tft, spiderBox(spider), painter);
    }
    spiderOn = wanted;
    spiderMs = ms - SCENE_SPIDER_PAUSE_MS;  // the first one comes at once
  }
  if (!spiderOn || ms - lastFrame < 40) return;
  lastFrame = ms;
  if (!spiderWalking) {
    if (ms - spiderMs < SCENE_SPIDER_PAUSE_MS) return;
    spiderWalk = makeSpiderWalk(ESP.random());
    spiderSlow = ESP.random() & 1;
    spiderMs = ms;
    spiderAt(spiderWalk, 0, spider);
    spiderWalking = true;
    return;  // still outside the screen
  }
  const Rect old = spiderBox(spider);
  SpiderPose next;
  if (spiderAt(spiderWalk, ms - spiderMs, next)) {
    spider = next;
    paint(tft, unionRect(old, spiderBox(spider)), painter);
  } else {
    spiderWalking = false;
    spiderMs = ms;
    paint(tft, old, painter);
  }
}

Prey spiderPrey() {
  // About a half of the spiders are too quick for the cat.
  return {spiderWalking, spiderSlow, static_cast<int16_t>(spider.x),
          static_cast<int16_t>(spider.y)};
}

void spiderCaught(TFT_eSPI& tft, LinePainter painter) {
  spiderWalking = false;
  spiderMs = millis();
  paint(tft, spiderBox(spider), painter);
}
