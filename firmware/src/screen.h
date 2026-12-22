#pragma once
#include <TFT_eSPI.h>
TFT_eSPI& screenBegin();  // init panel, rotation 0, black, backlight on
void screenPortal(const char* ssid, const char* pass, bool recovery);  // QR code page
void screenMessage(const char* text);  // centred text, '\n' separates lines
void screenBrightness(uint8_t percent);  // 0 to 100, cheap to call repeatedly
