#include "messages.h"
#include <Arduino.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266WiFi.h>
#include <LittleFS.h>
#include <memory>
#include <string>
#include <time.h>
#include "certs.h"
#include "config.h"

static const uint16_t TIMEOUT_MS = 5000;
static const size_t TEXT_MAX = 480;
static const size_t CHUNK_BYTES = 512;

static MsgState state{};
static bool troll;
static uint32_t demo;
static SceneState scene;
static char sceneText[96];
static uint32_t sceneMs;
static const uint32_t SCENE_STALE_MS = 2 * 3600 * 1000;
static uint32_t lastRequestEnd;
static bool firstRequest;
static uint32_t hsMs;
static uint32_t rqMs;
static uint32_t dlMs;  // last message download
static uint32_t minHeap;

struct Connection {
  std::unique_ptr<BearSSL::X509List> certs;
  std::unique_ptr<BearSSL::WiFiClientSecure> client;
  std::unique_ptr<HTTPClient> http;
};
static std::unique_ptr<Connection> conn;

static void trackHeap() {
  uint32_t heap = ESP.getFreeHeap();
  if (minHeap == 0 || heap < minHeap) minHeap = heap;
}

static String urlFor(const String& path) {
  return String("https://" SERVER_HOST ":") + String(SERVER_PORT) + path;
}

void messagesClose() {
  if (!conn) return;
  if (conn->http) conn->http->end();
  if (conn->client) conn->client->stop();
  conn.reset();
  trackHeap();
}

static bool ensureConnection() {
  if (conn) return true;
  std::unique_ptr<Connection> c(new Connection());
  if (!c) {
    Serial.println("messages: out of memory");
    return false;
  }
  c->certs.reset(new BearSSL::X509List(ROOT_CERTS));
  c->client.reset(new BearSSL::WiFiClientSecure());
  c->http.reset(new HTTPClient());
  if (!c->certs || !c->client || !c->http) {
    Serial.println("messages: out of memory");
    return false;
  }
  c->client->setTrustAnchors(c->certs.get());
  c->client->setTimeout(TIMEOUT_MS);
  c->http->setReuse(true);
  c->http->setTimeout(TIMEOUT_MS);
  conn = std::move(c);
  trackHeap();
  return true;
}

HTTPClient* messagesRequest(const String& path) {
  if (!ensureConnection()) return nullptr;
  HTTPClient& http = *conn->http;
  if (!http.begin(*conn->client, urlFor(path))) {
    Serial.println("messages: bad URL");
    messagesClose();
    return nullptr;
  }
  http.setTimeout(TIMEOUT_MS);
  http.addHeader("X-Device-Key", DEVICE_KEY);
  return &http;
}

static void logNetworkError(const char* what, int code) {
  char sslError[128] = "";
  if (conn && conn->client) conn->client->getLastSSLError(sslError, sizeof(sslError));
  Serial.printf("messages: %s failed: %s (SSL: %s)\n", what,
                HTTPClient::errorToString(code).c_str(), sslError);
}

static void recordDuration(bool reused, uint32_t started) {
  uint32_t duration = millis() - started;
  if (reused) rqMs = duration;
  else hsMs = duration;
}

static String statsHeader() {
  trackHeap();
  String text = "hs=";
  text += hsMs;
  text += " rq=";
  text += rqMs;
  text += " heap=";
  text += minHeap;
  text += " dl=";
  text += dlMs;
  return text;
}

static bool replaceFile(const char* from, const char* to) {
  if (LittleFS.rename(from, to)) return true;
  // Some LittleFS builds refuse to rename over an existing file.
  LittleFS.remove(to);
  return LittleFS.rename(from, to);
}

static bool saveState() {
  std::string text = encodeState(state);
  File f = LittleFS.open("/msg.state.tmp", "w");
  if (!f) {
    Serial.println("messages: cannot open /msg.state.tmp");
    return false;
  }
  size_t written = f.write(reinterpret_cast<const uint8_t*>(text.data()), text.size());
  f.close();
  if (written != text.size()) {
    LittleFS.remove("/msg.state.tmp");
    Serial.println("messages: cannot write /msg.state.tmp");
    return false;
  }
  if (!replaceFile("/msg.state.tmp", "/msg.state")) {
    LittleFS.remove("/msg.state.tmp");
    Serial.println("messages: cannot store state");
    return false;
  }
  return true;
}

static bool parseId(const String& text, uint32_t& id) {
  if (text.length() == 0 || text.length() > 10) return false;
  uint64_t value = 0;
  for (size_t i = 0; i < text.length(); ++i) {
    char c = text[i];
    if (c < '0' || c > '9') return false;
    value = value * 10 + static_cast<uint64_t>(c - '0');
    if (value > 0xFFFFFFFFULL) return false;
  }
  if (value == 0) return false;
  id = static_cast<uint32_t>(value);
  return true;
}

static void sendAck() {
  HTTPClient* request = messagesRequest(String("/shown/") + String(state.id));
  if (!request) return;
  HTTPClient& http = *request;
  bool reused = http.connected();
  uint32_t started = millis();
  int code = http.POST(static_cast<const uint8_t*>(nullptr), 0);
  if (code == HTTP_CODE_NO_CONTENT) {
    recordDuration(reused, started);
    http.end();
    state.ackPending = false;
    saveState();
  } else {
    if (code < 0) logNetworkError("ack", code);
    else Serial.printf("messages: ack failed: HTTP %d\n", code);
    recordDuration(reused, started);
    messagesClose();
  }
}

static void setScene(const char* text) {
  if (*text) sceneMs = millis();
  else if (!*sceneText || millis() - sceneMs < SCENE_STALE_MS) return;
  if (strcmp(text, sceneText) == 0) return;
  SceneState next{};
  if ((*text && !parseScene(text, next)) || strlen(text) >= sizeof(sceneText)) {
    Serial.println("messages: bad scene");
    return;
  }
  strcpy(sceneText, text);
  scene = next;
}

static void fetchMessage(bool night) {
  HTTPClient* request = messagesRequest("/msg");
  if (!request) return;
  HTTPClient& http = *request;
  bool reused = http.connected();
  static const char* headerKeys[] = {"X-Msg-Id", "X-Msg-Kind", "X-Msg-Art", "X-Msg-Background",
                                     "X-Msg-Minutes", "X-Troll", "X-Scene", "X-Demo", "X-Clear"};
  http.collectHeaders(headerKeys, 9);
  http.addHeader("X-Stats", statsHeader());
  if (night) http.addHeader("X-Night", "1");
  uint32_t started = millis();
  int code = http.GET();
  if (code == HTTP_CODE_NO_CONTENT || code == HTTP_CODE_OK) {
    troll = http.header("X-Troll") == "1";
    setScene(http.header("X-Scene").c_str());
    // Sent away from the app: as if it had been shown long ago.
    if (state.shownAt && state.id <= strtoul(http.header("X-Clear").c_str(), nullptr, 10)) {
      state.shownAt = 0;
      saveState();
    }
    demo = strtoul(http.header("X-Demo").c_str(), nullptr, 10);
  }
  if (code == HTTP_CODE_NO_CONTENT) {
    recordDuration(reused, started);
    http.end();
    return;
  }
  if (code != HTTP_CODE_OK) {
    if (code < 0) logNetworkError("fetch", code);
    else Serial.printf("messages: fetch failed: HTTP %d\n", code);
    recordDuration(reused, started);
    messagesClose();
    return;
  }

  uint32_t id = 0;
  if (!parseId(http.header("X-Msg-Id"), id)) {
    Serial.println("messages: bad message id");
    recordDuration(reused, started);
    messagesClose();
    return;
  }
  bool draw = false;
  String kind = http.header("X-Msg-Kind");
  if (kind == "draw") draw = true;
  else if (kind != "text") {
    Serial.println("messages: bad message kind");
    recordDuration(reused, started);
    messagesClose();
    return;
  }
  int len = http.getSize();
  bool lenOk = draw ? (len == static_cast<int>(DRAWING_BYTES))
                    : (len >= 1 && len <= static_cast<int>(TEXT_MAX));
  if (!lenOk) {
    Serial.printf("messages: bad message length %d\n", len);
    recordDuration(reused, started);
    messagesClose();
    return;
  }

  if (id == state.id) {
    if (draw != state.draw) {
      Serial.println("messages: message kind changed");
      recordDuration(reused, started);
      messagesClose();
      return;
    }
    // Body is not needed; drop the connection rather than leave it unread.
    recordDuration(reused, started);
    messagesClose();
    state.ackPending = true;
    saveState();
    return;
  }

  File file = LittleFS.open("/msg.tmp", "w");
  if (!file) {
    Serial.println("messages: cannot open /msg.tmp");
    recordDuration(reused, started);
    messagesClose();
    return;
  }
  WiFiClient& stream = http.getStream();
  uint8_t buf[CHUNK_BYTES];
  size_t total = 0;
  uint32_t lastData = millis();
  bool ok = true;
  while (total < static_cast<size_t>(len)) {
    size_t want = static_cast<size_t>(len) - total;
    if (want > sizeof(buf)) want = sizeof(buf);
    int got = stream.read(buf, want);
    if (got > 0) {
      if (file.write(buf, static_cast<size_t>(got)) != static_cast<size_t>(got)) {
        Serial.println("messages: cannot write /msg.tmp");
        ok = false;
        break;
      }
      total += static_cast<size_t>(got);
      lastData = millis();
      trackHeap();
    } else if (got < 0) {
      Serial.println("messages: connection lost during download");
      ok = false;
      break;
    } else if (millis() - lastData > TIMEOUT_MS) {
      Serial.println("messages: download timed out");
      ok = false;
      break;
    }
    yield();
  }
  file.close();
  if (ok && total != static_cast<size_t>(len)) {
    Serial.printf("messages: download incomplete %u of %d bytes\n",
                  static_cast<unsigned>(total), len);
    ok = false;
  }
  dlMs = millis() - started;
  File check = LittleFS.open("/msg.tmp", "r");
  if (check) {
    if (check.size() != static_cast<size_t>(len)) ok = false;
    check.close();
  } else {
    ok = false;
  }
  recordDuration(reused, started);
  if (!ok) {
    LittleFS.remove("/msg.tmp");
    messagesClose();
    return;
  }
  if (!replaceFile("/msg.tmp", MESSAGE_FILE)) {
    Serial.println("messages: cannot replace /msg.bin");
    LittleFS.remove("/msg.tmp");
    messagesClose();
    return;
  }
  uint8_t art = static_cast<uint8_t>(http.header("X-Msg-Art").toInt());
  uint8_t background = static_cast<uint8_t>(http.header("X-Msg-Background").toInt());
  long minutes = http.header("X-Msg-Minutes").toInt();
  if (minutes < 1 || minutes > 1440) minutes = 60;
  http.end();
  state = MsgState{id, draw, static_cast<uint32_t>(time(nullptr)), true, art, background,
                   static_cast<uint16_t>(minutes)};
  saveState();
}

void messagesBegin() {
  state = MsgState{};
  lastRequestEnd = millis();
  firstRequest = true;
  minHeap = 0;
  trackHeap();
  if (!LittleFS.begin()) {
    Serial.println("messages: LittleFS mount failed");
    return;
  }
  File f = LittleFS.open("/msg.state", "r");
  if (!f) return;
  size_t size = f.size();
  if (size == 0 || size > 512) {
    f.close();
    return;
  }
  std::string text(size, '\0');
  size_t read = f.read(reinterpret_cast<uint8_t*>(&text[0]), size);
  f.close();
  if (read != size) return;
  MsgState loaded{};
  if (!decodeState(text, loaded)) return;
  if (loaded.id == 0) return;
  File msg = LittleFS.open(MESSAGE_FILE, "r");
  if (!msg) return;
  size_t msgSize = msg.size();
  msg.close();
  bool sizeOk = loaded.draw ? (msgSize == DRAWING_BYTES)
                            : (msgSize >= 1 && msgSize <= TEXT_MAX);
  if (!sizeOk) return;
  state = loaded;
}

void messagesLoop(bool online) {
  setScene("");  // forgets the weather and the calendar after a long time offline
  if (!online) return;
  time_t nowTime = time(nullptr);
  if (nowTime <= 1700000000) return;
  struct tm tm;
  if (!localtime_r(&nowTime, &tm)) return;
  Phase phase = phaseAt(tm.tm_hour);
  uint32_t sinceLast = firstRequest ? POLL_MS : (millis() - lastRequestEnd);
  Net action = nextRequest(state, static_cast<uint32_t>(nowTime), sinceLast);
  if (action == Net::None) return;
  if (action == Net::Ack) {
    if (state.id == 0) return;
    sendAck();
  } else if (action == Net::Fetch) {
    fetchMessage(phase == Phase::Night);
  }
  firstRequest = false;
  lastRequestEnd = millis();
}

bool messagesTroll() {
  return troll;
}

uint32_t messagesDemo() {
  return demo;
}

const SceneState& messagesScene() {
  return scene;
}

const char* messagesSceneText() {
  return sceneText;
}

const MsgState& messagesState() {
  return state;
}

bool messagesText(std::string& out) {
  out.clear();
  if (state.id == 0 || state.draw) return false;
  File f = LittleFS.open(MESSAGE_FILE, "r");
  if (!f) return false;
  size_t size = f.size();
  if (size == 0 || size > TEXT_MAX) {
    f.close();
    return false;
  }
  std::string text(size, '\0');
  size_t read = f.read(reinterpret_cast<uint8_t*>(&text[0]), size);
  f.close();
  if (read != size) return false;
  out.swap(text);
  return true;
}
