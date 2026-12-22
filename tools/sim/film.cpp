// Runs the real drawing code of the firmware on a computer and writes 240x240 frames
// for media/render.py. Usage: film <output directory>
#include <LittleFS.h>
#include <TFT_eSPI.h>
#include <time.h>
#include "messages.h"
#include "sillcat.h"
#include "scene_logic.h"

constexpr int FPS = 24;
uint32_t fakeMs = 600000;
Esp ESP;
FS_ LittleFS;
static SceneState scene;
static MsgState message;
const SceneState& messagesScene() { return scene; }
const MsgState& messagesState() { return message; }
bool messagesText(std::string& out) {
  out = "I love you";
  return true;
}

struct Shot {
  int frames, day, month, fromMinute, toMinute;
  uint32_t skipMs;  // how much of the scene has already passed
  bool card;
  const char* scene;  // weather;temperature;party;trip;note
};
static const Shot SHOTS[] = {
    {84, 1, 5, 425, 1400, 500, false, "0;14;0;0;"},
    {48, 3, 4, 870, 870, 2500, false, "3;12;0;0;"},
    {48, 24, 12, 1060, 1060, 2500, false, "4;-2;4;0;"},
    {84, 14, 2, 900, 900, 1500, true, "0;6;0;0;"},
    {48, 1, 5, 660, 660, 1700, false, "0;19;19;0;"},
    {36, 9, 10, 620, 620, 1200, false, "0;16;10;0;"},
    {84, 31, 12, 1439, 1439, 1500, false, "0;1;5;0;"},
};

static TFT_eSPI tft;

static void save(const char* dir, int frame) {
  char path[512];
  snprintf(path, sizeof(path), "%s/%04d.ppm", dir, frame);
  FILE* f = fopen(path, "wb");
  if (!f) {
    perror(path);
    exit(1);
  }
  fprintf(f, "P6 240 240 255\n");
  for (uint16_t c : tft.fb) {
    const uint8_t rgb[3] = {uint8_t((c >> 11) * 255 / 31), uint8_t((c >> 5 & 63) * 255 / 63), uint8_t((c & 31) * 255 / 31)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

int main(int argc, char** argv) {
  if (argc != 2) return 1;
  int frame = 0;
  for (const Shot& shot : SHOTS) {
    if (!parseScene(shot.scene, scene)) return 1;
    struct tm t {};
    t.tm_year = shot.month > 9 ? 126 : 127;
    t.tm_mon = shot.month - 1;
    t.tm_mday = shot.day;
    timegm(&t);  // fills in the day of the week
    const uint32_t begin = fakeMs = (fakeMs / 24000 + 1) * 24000;
    shot.card ? cardReset() : windowReset();
    message.id++;
    message.minutes = 10;
    for (int i = 0; i < shot.frames; i++) {
      const int minute = shot.fromMinute + (shot.toMinute - shot.fromMinute) * i / shot.frames;
      t.tm_hour = minute / 60;
      t.tm_min = minute % 60;
      const uint32_t until = begin + shot.skipMs + i * 1000 / FPS;
      do {
        fakeMs += 5;
        if (shot.card) cardTick(tft, false, false);
        else windowTick(tft, &t, phaseAt(t.tm_hour), false, true, false, shot.scene, true);
      } while (fakeMs < until);
      save(argv[1], frame++);
    }
  }
  printf("%d frames\n", frame);
}
