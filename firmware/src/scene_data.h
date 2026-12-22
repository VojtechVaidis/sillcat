#pragma once
#include <Arduino.h>
// Shared look, generated from tools/scene.json (make scene). Colours are RGB565.
struct ScenePhase {
  uint16_t sky[5];  // top to bottom
  uint16_t hillBack, hillFront, sill, sillEdge, disc, text;
  int16_t discX, discY, discR;  // sun or moon
};
struct SceneSprite {
  uint8_t w, h;
  const uint8_t* px;  // PROGMEM, one byte per cell, 0 = transparent, else index to SCENE_SPRITE_COLORS
};
struct SceneWeather {
  uint16_t day, night;  // colour mixed into the landscape
  uint8_t sky, hills;   // how much of it, 0 to 255
};
extern const SceneWeather SCENE_WEATHERS[6];     // indexed by Weather
extern const uint16_t SCENE_CONFETTI[5];
struct SceneDemo {
  char text[52];     // the same format as X-Scene
  uint16_t minute;   // of the day
  bool troll;
};
struct SceneThing {
  SceneSprite sprite;
  uint8_t x, y, cell;
};
extern const SceneThing SCENE_THINGS[];          // in PROGMEM, one more stays in the window every month
extern const uint8_t SCENE_THING_COUNT;
extern const SceneDemo SCENE_DEMO[];             // in PROGMEM, the demo mode goes through all of them
extern const uint16_t SCENE_LEAVES[5];
extern const uint16_t SCENE_FIREFLY;
extern const uint16_t SCENE_RAINBOW[6];          // from the outside
extern const SceneSprite SCENE_CAT_MORE[5];      // licks its paw, stretches, scared, from behind, sad
extern const SceneSprite SCENE_CAT_MORE_COLD[5];
extern const SceneSprite SCENE_BIRD[3];          // two frames of the flight, sitting
extern const SceneSprite SCENE_TREE[2];          // the lights blink
extern const SceneSprite SCENE_SNOWMAN[3];       // as it grows
extern const SceneSprite SCENE_YARN, SCENE_ORNAMENT, SCENE_NOTE, SCENE_METEOR, SCENE_BASKET, SCENE_SNORE;
extern const uint8_t SCENE_DEMO_COUNT;
extern const uint32_t SCENE_DEMO_MS;
extern const ScenePhase SCENE_PHASES[4];         // indexed by Phase
extern const SceneSprite SCENE_CAT[7];           // indexed by Cat
extern const SceneSprite SCENE_CAT_COLD[7];      // in a hat and a scarf, aligned at the bottom left
extern const SceneSprite SCENE_PAIR[4];          // the two of us: step, other step, standing, kiss
extern const SceneSprite SCENE_PAIR_COLD[4];
extern const SceneSprite SCENE_UMBRELLA, SCENE_SUITCASE, SCENE_CAKE, SCENE_CLOUD, SCENE_CLOUD_NIGHT, SCENE_BOLT;
extern const SceneSprite SCENE_HEART;
extern const SceneSprite SCENE_SPIDER[2];        // head to the right
extern const uint32_t SCENE_SPIDER_PAUSE_MS;     // between two walks
struct SceneArt {
  SceneSprite sprite, cold;
  uint8_t cell;  // pixels per cell
};
extern const SceneArt SCENE_ART[];               // pictures for a text message, 0 is the default
extern const uint8_t SCENE_ART_COUNT;
extern const uint16_t SCENE_SPRITE_COLORS[32];
extern const uint16_t SCENE_MESSAGE_SKY[4];
extern const uint16_t SCENE_MESSAGE_CARD, SCENE_MESSAGE_CARDSHADOW, SCENE_MESSAGE_TEXT;
extern const uint16_t SCENE_DRAW_PALETTE[16];
