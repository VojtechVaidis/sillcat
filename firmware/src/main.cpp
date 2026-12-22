#include <Arduino.h>
#include "app.h"
#include "boot.h"
#include "config.h"
#include "messages.h"
#include "net.h"
#include "screen.h"
#include "updater.h"

// The server looks for this marker to recognise firmware that can update itself.
static const char BASE_MARKER[] PROGMEM __attribute__((used)) = "DISPLEJ-BASE-1";
static const uint32_t HEALTHY_AFTER_MS = 60000;

static TFT_eSPI* tft;
static bool recovery;
static bool healthy;
static NetState shown;

static void show(NetState state) {
  shown = state;
  if (state == NetState::Portal) screenPortal(netApSsid(), AP_PASSWORD, recovery);
  else if (state == NetState::Running) appSetup(*tft);
  else screenMessage("Připojuji se\nk Wi-Fi…");
}

void setup() {
  Serial.begin(115200);
  Serial.println(FPSTR(BASE_MARKER));
  recovery = bootRegister();
  tft = &screenBegin();
  netBegin(recovery);
  messagesBegin();
  show(netState());
}

void loop() {
  netLoop();
  if (netState() != shown) show(netState());
  updaterLoop(netOnline());
  if (shown == NetState::Running) {
    messagesLoop(netOnline());
    appLoop(*tft, netOnline());
  }
  if (!healthy && !recovery && millis() > HEALTHY_AFTER_MS) {
    healthy = true;
    bootHealthy();
  }
  yield();
}
