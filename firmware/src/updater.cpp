#include "updater.h"
#include <Arduino.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266WiFi.h>
#include <ESP8266httpUpdate.h>
#include <LittleFS.h>
#include <stdlib.h>
#include <time.h>
#include "app.h"
#include "boot.h"
#include "certs.h"
#include "config.h"
#include "logic.h"
#include "messages.h"
#include "net.h"
#include "screen.h"

static const uint32_t CHECK_INTERVAL_MS = 5UL * 60UL * 1000UL;
static const int TIMEOUT_MS = 15000;

static bool checked;
static uint32_t lastCheckEnd;

static String urlFor(const String& path) {
  return String("https://" SERVER_HOST ":") + String(SERVER_PORT) + path;
}

static uint32_t readDeploy() {
  File f = LittleFS.open("/deploy", "r");
  if (!f) return 0;
  String text = f.readStringUntil('\n');
  f.close();
  return static_cast<uint32_t>(strtoul(text.c_str(), nullptr, 10));
}

static bool writeDeployTmp(uint32_t id) {
  File f = LittleFS.open("/deploy.tmp", "w");
  if (!f) return false;
  String expected = String(id);
  size_t written = f.print(expected);
  f.close();
  bool ok = (written == expected.length());
  if (ok) {
    File r = LittleFS.open("/deploy.tmp", "r");
    if (!r) {
      ok = false;
    } else {
      String text = r.readStringUntil('\n');
      r.close();
      ok = (text == expected);
    }
  }
  if (!ok) LittleFS.remove("/deploy.tmp");
  return ok;
}

static bool checkOffer(uint32_t lastId, Offer& offer) {
  bool offered = false;
  HTTPClient* request = messagesRequest("/check");
  if (!request) return false;
  HTTPClient& http = *request;
  http.addHeader("X-Version", FW_NAME);
  http.addHeader("X-Deploy", String(lastId));
  int code = http.GET();
  if (code == HTTP_CODE_OK) {
    int len = http.getSize();
    if (len >= 0 && len <= 100) {
      const String& body = http.getString();
      offered = parseOffer(std::string(body.c_str(), body.length()), lastId, offer);
    } else {
      Serial.printf("updater: check body length %d rejected\n", len);
    }
  } else if (code != HTTP_CODE_NO_CONTENT) {
    if (code < 0) {
      Serial.printf("updater: check failed: %s\n", http.errorToString(code).c_str());
      messagesClose();
      return false;
    } else {
      Serial.printf("updater: check failed: HTTP %d\n", code);
    }
  }
  http.end();
  return offered;
}

static bool downloadOffer(const Offer& offer) {
  BearSSL::X509List certs(ROOT_CERTS);
  BearSSL::WiFiClientSecure client;
  client.setTrustAnchors(&certs);
  HTTPClient http;
  if (!http.begin(client, urlFor(String("/fw/") + String(offer.id)))) {
    Serial.println("updater: bad update URL");
    return false;
  }
  http.addHeader("X-Device-Key", DEVICE_KEY);
  ESPhttpUpdate.rebootOnUpdate(false);
  ESPhttpUpdate.closeConnectionsOnUpdate(false);
  ESPhttpUpdate.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  ESPhttpUpdate.setClientTimeout(TIMEOUT_MS);
  ESPhttpUpdate.setMD5sum(offer.md5.c_str());
  HTTPUpdateResult result = ESPhttpUpdate.update(http, FW_NAME);
  http.end();
  client.stop();
  bool ok = (result == HTTP_UPDATE_OK);
  if (!ok) {
    String err = ESPhttpUpdate.getLastErrorString();
    Serial.print("updater: update failed: ");
    Serial.println(err);
  }
  return ok;
}

static void runCheck() {
  uint32_t lastId = readDeploy();
  Offer offer{};
  if (!checkOffer(lastId, offer)) return;
  messagesClose();  // the download needs the memory for its own TLS connection
  if (!writeDeployTmp(offer.id)) {
    Serial.println("updater: cannot store deploy id");
    return;
  }
  screenMessage("Aktualizuji…");
  if (downloadOffer(offer)) {
    if (!LittleFS.rename("/deploy.tmp", "/deploy")) {
      LittleFS.remove("/deploy.tmp");
      Serial.println("updater: cannot store deploy id");
    }
    restartAfterUpdate();
    return;
  }
  LittleFS.remove("/deploy.tmp");
  screenMessage("Aktualizace\nse nezdařila");
  delay(3000);
  if (netState() == NetState::Running) {
    appSetup(screenBegin());
  } else if (netState() == NetState::Portal) {
    screenPortal(netApSsid(), AP_PASSWORD, true);
  }
}

void updaterLoop(bool online) {
  if (!online || time(nullptr) <= 1700000000) return;
  uint32_t now = millis();
  if (checked && (now - lastCheckEnd) < CHECK_INTERVAL_MS) return;
  if (!LittleFS.begin()) {
    Serial.println("updater: LittleFS mount failed");
  } else {
    runCheck();
  }
  lastCheckEnd = millis();
  checked = true;
}
