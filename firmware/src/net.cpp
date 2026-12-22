#include "net.h"
#include "boot.h"
#include "logic.h"
#include "config.h"
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <DNSServer.h>

static const char PAGE_HEAD_A[] PROGMEM = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
)HTML";

static const char PAGE_HEAD_B[] PROGMEM = R"HTML(<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Display</title>
<style>
*{box-sizing:border-box}
body{font-family:system-ui,sans-serif;margin:0 auto;padding:16px;max-width:480px;color:#111;background:#fff}
h1{font-size:1.4rem}h2{font-size:1.1rem;margin:20px 0 8px}
label{display:block;margin:8px 0;min-height:44px}
input[type=text],input[type=password]{display:block;width:100%;min-height:44px;font-size:16px;padding:8px;margin-top:4px}
input[type=file]{display:block;width:100%;min-height:44px;font-size:16px;margin:8px 0}
button{min-height:44px;min-width:120px;font-size:16px;padding:8px 16px;margin:8px 0}
ul.nets{list-style:none;padding:0;margin:0}
ul.nets label{display:flex;align-items:center;gap:8px;padding:8px;border:1px solid #ccc;border-radius:6px;cursor:pointer;word-break:break-all}
ul.nets input[type=radio]{width:24px;height:24px;flex:none}
a.link{display:inline-block;padding:12px 0;min-height:44px;font-size:16px}
</style>
</head>
<body>
<h1>Display setup</h1>
<form method="post" action="/wifi">
<h2>Wi-Fi</h2>
)HTML";

static const char PAGE_AFTER_LIST[] PROGMEM = R"HTML(<label>Another network (hidden)
<input type="text" name="ssid" maxlength="32" autocomplete="off">
</label>
<label>Password
<input type="password" name="password" maxlength="63" autocomplete="off">
</label>
<button type="submit">Connect</button>
</form>
<p><a class="link" href="/scan">Search again</a></p>
<h2>Firmware</h2>
<form method="post" action="/update" enctype="multipart/form-data">
<input type="file" name="firmware" accept=".bin" required>
<button type="submit">Upload firmware</button>
</form>
</body>
</html>
)HTML";

static ESP8266WebServer webServer(80);
static DNSServer dnsServer;

static NetState state = NetState::Connecting;
static bool recoveryMode;
static bool everConnected;
static bool portalOpen;
static bool stationWasConnected;
static bool attemptActive;
static bool attemptUser;
static bool savedPending;
static bool savedConnected;
static uint32_t startMs;
static uint32_t lastRetryMs;
static uint32_t attemptMs;
static uint32_t savedConnectedMs;
static char apSsid[16];
static String savedSsid;
static String savedPass;
static String failedSsid;

enum class UploadState : uint8_t { Idle, Empty, Receiving, Done, Failed };
static UploadState uploadState = UploadState::Idle;
static String uploadError;

static String htmlEscape(const String& in) {
  String out;
  out.reserve(in.length() + 8);
  for (size_t i = 0; i < in.length(); ++i) {
    char c = in[i];
    switch (c) {
      case '&': out += F("&amp;"); break;
      case '<': out += F("&lt;"); break;
      case '>': out += F("&gt;"); break;
      case '"': out += F("&quot;"); break;
      case '\'': out += F("&#39;"); break;
      default: out += c; break;
    }
  }
  return out;
}

static void cancelUpdate() {
  if (Update.isRunning()) {
    Update.end(false);
  }
  Update.clearError();
}

static void failUpdate(const String& reason) {
  if (uploadState != UploadState::Failed) {
    uploadState = UploadState::Failed;
    uploadError = reason;
  }
  cancelUpdate();
}

static void clearUploadState() {
  uploadState = UploadState::Idle;
  uploadError = "";
}

static void handleRoot() {
  String page;
  page.reserve(4096);
  page += FPSTR(PAGE_HEAD_A);

  int8_t count = WiFi.scanComplete();
  if (count == WIFI_SCAN_RUNNING) {
    page += F("<meta http-equiv=\"refresh\" content=\"3\">\n");
  }
  page += FPSTR(PAGE_HEAD_B);

  if (failedSsid.length() > 0) {
    page += F("<p>Connecting to ");
    page += htmlEscape(failedSsid);
    page += F(" failed. Check the password.</p>");
  }

  if (count == WIFI_SCAN_RUNNING) {
    page += F("<p>Looking for networks…</p>");
  } else if (count < 0) {
    page += F("<p>Could not search for networks.</p>");
  } else {
    page += F("<ul class=\"nets\">");
    for (int8_t i = 0; i < count; ++i) {
      String ssid = WiFi.SSID(i);
      if (ssid.length() == 0) {
        continue;
      }
      String escaped = htmlEscape(ssid);
      page += F("<li><label><input type=\"radio\" name=\"net\" value=\"");
      page += escaped;
      page += F("\">");
      page += escaped;
      page += F("</label></li>");
    }
    page += F("</ul>");
  }

  page += FPSTR(PAGE_AFTER_LIST);
  webServer.send(200, "text/html; charset=utf-8", page);
}

static void handleScan() {
  WiFi.scanNetworks(true);
  webServer.sendHeader("Location", "/");
  webServer.send(302, "text/plain", "");
}

static void handleWifi() {
  String ssid = webServer.arg("ssid");
  if (ssid.length() == 0) {
    ssid = webServer.arg("net");
  }
  String pass = webServer.arg("password");

  if (ssid.length() < 1 || ssid.length() > 32) {
    webServer.send(400, "text/plain; charset=utf-8",
                   "Error: the network name must have 1 to 32 characters.");
    return;
  }
  if (pass.length() != 0 && (pass.length() < 8 || pass.length() > 63)) {
    webServer.send(400, "text/plain; charset=utf-8",
                   "Error: the password must be empty or have 8 to 63 characters.");
    return;
  }

  savedSsid = ssid;
  savedPass = pass;
  savedPending = true;
  savedConnected = false;
  failedSsid = "";

  // Save the credentials without connecting so the reply reaches the phone first.
  WiFi.persistent(true);
  WiFi.begin(savedSsid.c_str(), savedPass.c_str(), 0, nullptr, false);
  WiFi.persistent(false);

  String reply = F("<!doctype html><meta charset=\"utf-8\"><p>Connecting to ");
  reply += htmlEscape(savedSsid);
  reply += F("…</p>");
  webServer.send(200, "text/html; charset=utf-8", reply);
  webServer.client().flush();

  WiFi.begin(savedSsid.c_str(), savedPass.c_str());
  lastRetryMs = millis();
  attemptMs = lastRetryMs;
  attemptActive = true;
  attemptUser = true;
}

static void handleUpdateUpload() {
  HTTPUpload& up = webServer.upload();

  if (up.status == UPLOAD_FILE_START) {
    clearUploadState();
    uploadState = UploadState::Empty;
    const size_t maxSize = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
    if (!Update.begin(maxSize)) {
      failUpdate(Update.getErrorString());
    }
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (uploadState != UploadState::Empty &&
        uploadState != UploadState::Receiving) {
      return;
    }
    if (up.currentSize == 0) {
      return;
    }
    if (uploadState == UploadState::Empty) {
      if (up.buf[0] != 0xE9) {
        failUpdate(F("the first byte is not 0xE9"));
        return;
      }
      uploadState = UploadState::Receiving;
    }
    if (!Update.isRunning()) {
      failUpdate(F("the update is not running"));
      return;
    }
    if (Update.write(up.buf, up.currentSize) != up.currentSize) {
      failUpdate(Update.hasError() ? Update.getErrorString()
                                   : String(F("writing failed")));
    }
  } else if (up.status == UPLOAD_FILE_END) {
    if (uploadState == UploadState::Idle || uploadState == UploadState::Done ||
        uploadState == UploadState::Failed) {
      return;
    }
    if (uploadState == UploadState::Empty) {
      failUpdate(F("the file is empty"));
      return;
    }
    if (Update.hasError()) {
      failUpdate(Update.getErrorString());
      return;
    }
    if (!Update.end(true)) {
      failUpdate(Update.getErrorString());
      return;
    }
    uploadState = UploadState::Done;
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    if (uploadState != UploadState::Idle && uploadState != UploadState::Done) {
      failUpdate(F("the transfer was interrupted"));
    }
    clearUploadState();
  }
}

static void handleUpdateDone() {
  if (uploadState == UploadState::Failed) {
    String message = F("Update failed: ");
    message += uploadError.length() ? uploadError : String(F("unknown error"));
    clearUploadState();
    webServer.send(500, "text/plain; charset=utf-8", message);
    return;
  }
  if (uploadState != UploadState::Done) {
    clearUploadState();
    webServer.send(400, "text/plain; charset=utf-8", "Error: no file.");
    return;
  }
  clearUploadState();
  webServer.client().setNoDelay(true);
  webServer.send(200, "text/plain; charset=utf-8",
                 "Update finished, the display is restarting…");
  delay(500);
  webServer.client().stop();
  restartAfterUpdate();
}

static void handleNotFound() {
  String url = F("http://");
  url += WiFi.softAPIP().toString();
  url += '/';
  webServer.sendHeader("Location", url);
  webServer.send(302, "text/plain", "");
}

static void startPortal() {
  state = NetState::Portal;
  portalOpen = true;
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apSsid, AP_PASSWORD);
  dnsServer.start(53, "*", WiFi.softAPIP());
  webServer.begin();
  WiFi.scanNetworks(true);
  stationWasConnected = WiFi.isConnected();
  if (stationWasConnected) {
    everConnected = true;
    attemptActive = false;
    attemptUser = false;
  }
}

static bool shouldStopPortal() {
  if (WiFi.softAPgetStationNum() == 0) {
    return true;
  }
  if (savedPending && savedConnected &&
      (uint32_t)(millis() - savedConnectedMs) >= 5000) {
    savedPending = false;
    savedConnected = false;
    return true;
  }
  return false;
}

static void stopPortal() {
  portalOpen = false;
  savedPending = false;
  savedConnected = false;
  webServer.stop();
  dnsServer.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
}

void netBegin(bool recovery) {
  recoveryMode = recovery;
  startMs = millis();
  lastRetryMs = startMs;
  snprintf(apSsid, sizeof(apSsid), "Display-%04X",
           static_cast<unsigned>(ESP.getChipId() & 0xFFFFu));

  configTime("CET-1CEST,M3.5.0,M10.5.0/3", "pool.ntp.org", "time.cloudflare.com");

  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  savedSsid = WiFi.SSID();
  savedPass = WiFi.psk();
  WiFi.setAutoReconnect(false);

  if (savedSsid.length() > 0) {
    WiFi.begin(savedSsid.c_str(), savedPass.c_str());
    lastRetryMs = millis();
    attemptActive = true;
    attemptUser = false;
  }

  webServer.on("/", HTTP_GET, handleRoot);
  webServer.on("/scan", HTTP_GET, handleScan);
  webServer.on("/wifi", HTTP_POST, handleWifi);
  webServer.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  webServer.onNotFound(handleNotFound);

  clearUploadState();

  if (recoveryMode || portalDue(savedSsid.length() > 0, everConnected, millis() - startMs)) {
    startPortal();
  }
}

void netLoop() {
  if (state == NetState::Connecting) {
    if (WiFi.isConnected()) {
      everConnected = true;
      attemptActive = false;
      attemptUser = false;
      state = NetState::Running;
      WiFi.setAutoReconnect(true);
    } else if (portalDue(savedSsid.length() > 0, everConnected, millis() - startMs)) {
      startPortal();
    }
  }

  if (portalOpen) {
    bool connected = WiFi.isConnected();
    if (connected) {
      attemptActive = false;
      attemptUser = false;
      failedSsid = "";
      everConnected = true;
      if (savedPending && !savedConnected) {
        savedConnected = true;
        savedConnectedMs = millis();
      }
      if (state != NetState::Running && !recoveryMode) {
        state = NetState::Running;
      }
      if (!recoveryMode && state == NetState::Running && shouldStopPortal()) {
        stopPortal();
      }
    } else {
      if (stationWasConnected) {
        attemptActive = false;
        attemptUser = false;
        savedConnected = false;
        lastRetryMs = millis();
      }
      int clients = WiFi.softAPgetStationNum();
      if (clients > 0 && attemptActive && !attemptUser) {
        WiFi.disconnect(false, false);
        attemptActive = false;
      }
      if (attemptActive && attemptUser &&
          (uint32_t)(millis() - attemptMs) >= 20000) {
        WiFi.disconnect(false, false);
        attemptActive = false;
        attemptUser = false;
        failedSsid = savedSsid;
      }
      if (savedSsid.length() > 0 &&
          retryDue((uint32_t)(millis() - lastRetryMs), clients)) {
        WiFi.begin(savedSsid.c_str(), savedPass.c_str());
        lastRetryMs = millis();
        attemptActive = true;
        attemptUser = false;
        failedSsid = "";
      }
    }
    stationWasConnected = connected;

    if (portalOpen) {
      webServer.handleClient();
      dnsServer.processNextRequest();
    }
  } else if (state == NetState::Running) {
    if (WiFi.isConnected()) {
      lastRetryMs = millis();
    } else if (savedSsid.length() > 0 &&
               retryDue((uint32_t)(millis() - lastRetryMs), 0)) {
      WiFi.begin(savedSsid.c_str(), savedPass.c_str());
      lastRetryMs = millis();
    }
  }
}

NetState netState() { return state; }

bool netOnline() { return WiFi.isConnected(); }

const char* netApSsid() { return apSsid; }
