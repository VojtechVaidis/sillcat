#pragma once
#include <TFT_eSPI.h>
#include <time.h>
#include "messages_logic.h"
// The window with the cat. windowReset forces a full redraw on the next windowTick.
void windowReset();
void windowTick(TFT_eSPI& tft, const struct tm* now, Phase phase, bool heart, bool wifiOk,
                bool troll, const char* scene, bool demo);  // now may be null, scene as in X-Scene
// A message on the whole screen. cardTick returns at once and draws only what changed.
void cardReset();  // starts from the cat bringing the letter
void cardTick(TFT_eSPI& tft, bool draw, bool troll);
