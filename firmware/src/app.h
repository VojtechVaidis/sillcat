#pragma once
#include <TFT_eSPI.h>
// The replaceable part of the firmware. appSetup draws from scratch and may be called again.
void appSetup(TFT_eSPI& tft);
void appLoop(TFT_eSPI& tft, bool wifiOk);  // called often, must not block
