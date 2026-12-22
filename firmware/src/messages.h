#pragma once
#include "messages_logic.h"
#include "scene_logic.h"
class HTTPClient;
class String;
// Fetches messages from the server, keeps the last one in LittleFS and confirms it.
static const size_t DRAWING_BYTES = 28800;  // 240x240, 4 bits per pixel, high nibble left
void messagesBegin();                 // restores the last message after a power loss
void messagesLoop(bool online);
void messagesClose();                 // frees the TLS connection, call before downloading firmware
// Prepares a request with the device key on the shared connection, nullptr on failure.
// A new TLS connection blocks for about 6 s, so the update check uses this one as well.
// Finish with end() on success or messagesClose() on error.
HTTPClient* messagesRequest(const String& path);
const MsgState& messagesState();
const SceneState& messagesScene();    // weather and calendar for the window
const char* messagesSceneText();      // the same as sent, to notice a change
uint32_t messagesDemo();  // number of the demo that should run now, 0 = none
bool messagesTroll();  // the spider is on, as the server said last time
bool messagesText(std::string& out);  // text of the current message
// Drawing data stays in LittleFS under this path.
#define MESSAGE_FILE "/msg.bin"
