#include "screen.h"
#include <Arduino.h>
#include <qrcode.h>
#include <string.h>
#include <string>
#include "fonts.h"
#include "logic.h"

static const uint8_t BACKLIGHT_PIN = 5;
static TFT_eSPI tft;
static int16_t backlightPercent = -1;

static const uint8_t QR_VERSION = 3;
static const size_t QR_MODULES = 4 * QR_VERSION + 17;  // 29
static const size_t QR_BUF_SIZE = 106;                 // 29 * 29 bits
static const size_t QR_MAX_BYTES = 53;                 // version 3 with ECC_LOW
static const int32_t QR_MODULE_PX = 4;
static const int32_t QR_QUIET_MODULES = 4;
static const int32_t QR_SIDE_PX =
    (static_cast<int32_t>(QR_MODULES) + 2 * QR_QUIET_MODULES) * QR_MODULE_PX;
static_assert(QR_MODULES == 29, "QR version 3 is 29 modules wide");
static_assert(QR_BUF_SIZE * 8 >= QR_MODULES * QR_MODULES, "QR buffer too small");
static_assert(QR_SIDE_PX == 148, "unexpected QR size");

static const int32_t TITLE_H = 29;
static const int32_t SMALL_H = 22;
static const int32_t TITLE_Y = TITLE_H / 2;
static const int32_t QR_Y = TITLE_H;
static const int32_t SSID_Y = QR_Y + QR_SIDE_PX + SMALL_H / 2;
static const int32_t PASS_Y = QR_Y + QR_SIDE_PX + SMALL_H + SMALL_H / 2;

static void drawCentered(TFT_eSPI& t, const char* text, int32_t cy, const uint8_t* font) {
  t.loadFont(font);
  t.setTextDatum(MC_DATUM);
  t.setTextColor(TFT_WHITE, TFT_BLACK);
  t.drawString(text, 120, cy);
  t.unloadFont();
}

TFT_eSPI& screenBegin() {
  // Backlight is active low; keep it off until the panel holds a cleared frame.
  pinMode(BACKLIGHT_PIN, OUTPUT);
  digitalWrite(BACKLIGHT_PIN, HIGH);
  backlightPercent = -1;
  tft.init();
  tft.setRotation(0);
  tft.fillScreen(TFT_BLACK);
  screenBrightness(100);
  return tft;
}

void screenPortal(const char* ssid, const char* pass, bool recovery) {
  tft.fillScreen(TFT_BLACK);

  const char* title = recovery ? "Recovery mode" : "Connect to the display";
  drawCentered(tft, title, TITLE_Y, FontText);

  std::string data = wifiQr(ssid, pass);
  QRCode qr;
  uint8_t modules[QR_BUF_SIZE];
  bool qrOk = data.size() <= QR_MAX_BYTES &&
              qrcode_initText(&qr, modules, QR_VERSION, ECC_LOW, data.c_str()) == 0;

  if (qrOk) {
    int32_t qrX = (240 - QR_SIDE_PX) / 2;
    tft.fillRect(qrX, QR_Y, QR_SIDE_PX, QR_SIDE_PX, TFT_WHITE);
    tft.startWrite();
    for (uint8_t y = 0; y < qr.size; y++) {
      for (uint8_t x = 0; x < qr.size; x++) {
        if (qrcode_getModule(&qr, x, y)) {
          tft.fillRect(qrX + (x + QR_QUIET_MODULES) * QR_MODULE_PX,
                       QR_Y + (y + QR_QUIET_MODULES) * QR_MODULE_PX, QR_MODULE_PX,
                       QR_MODULE_PX, TFT_BLACK);
        }
      }
    }
    tft.endWrite();
  } else {
    drawCentered(tft, "QR code not available", QR_Y + QR_SIDE_PX / 2, FontSmall);
  }

  drawCentered(tft, ssid, SSID_Y, FontSmall);
  std::string passLine = std::string("Password: ") + pass;
  drawCentered(tft, passLine.c_str(), PASS_Y, FontSmall);
  screenBrightness(100);
}

void screenMessage(const char* text) {
  tft.fillScreen(TFT_BLACK);
  int lines = 1;
  for (const char* p = text; *p; p++) {
    if (*p == '\n') lines++;
  }
  tft.loadFont(FontText);
  int16_t h = tft.fontHeight();
  int32_t y = (240 - lines * h) / 2 + h / 2;
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  const char* start = text;
  for (int i = 0; i < lines; i++) {
    const char* end = strchr(start, '\n');
    size_t len = end ? (size_t)(end - start) : strlen(start);
    char buf[128];
    if (len >= sizeof(buf)) len = sizeof(buf) - 1;
    memcpy(buf, start, len);
    buf[len] = '\0';
    if (len) tft.drawString(buf, 120, y);
    y += h;
    if (!end) break;
    start = end + 1;
  }
  tft.unloadFont();
  screenBrightness(100);
}

void screenBrightness(uint8_t percent) {
  if (percent > 100) percent = 100;
  if (backlightPercent == percent) return;
  backlightPercent = percent;
  if (percent == 100) {
    digitalWrite(BACKLIGHT_PIN, LOW);
  } else if (percent == 0) {
    digitalWrite(BACKLIGHT_PIN, HIGH);
  } else {
    analogWriteRange(1023);
    analogWriteFreq(1000);
    analogWrite(BACKLIGHT_PIN, 1023 - static_cast<int>(percent) * 1023 / 100);
  }
}
