#pragma once
#include <Arduino.h>
// Smooth fonts for tft.loadFont(). FontTime has only "0123456789:-".
// FontText (24 px) and FontSmall (18 px) cover ASCII, Czech letters and ° – … „ “. Strings are UTF-8.
extern const uint8_t FontTime[] PROGMEM;
extern const uint8_t FontText[] PROGMEM;
extern const uint8_t FontSmall[] PROGMEM;
