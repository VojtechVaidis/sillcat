// First step of the install: small enough for the stock updater, then accepts the full firmware.
#include <Arduino.h>
#include <TFT_eSPI.h>
#include "config.h"
#include "net.h"

static const uint8_t BACKLIGHT_PIN = 5;
static TFT_eSPI tft;

void setup() {
  netBegin(true);  // recovery mode keeps the portal on even when Wi-Fi connects
  tft.init();
  tft.setRotation(0);
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextDatum(MC_DATUM);
  tft.setTextSize(2);
  tft.drawString("Step 2: Wi-Fi", 120, 40);
  tft.drawString(netApSsid(), 120, 75);
  tft.drawString("Password:", 120, 115);
  tft.drawString(AP_PASSWORD, 120, 145);
  tft.drawString("192.168.4.1", 120, 195);
  pinMode(BACKLIGHT_PIN, OUTPUT);
  digitalWrite(BACKLIGHT_PIN, LOW);
}

void loop() {
  netLoop();
  yield();
}
