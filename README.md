# Sillcat

Custom firmware that turns a small ESP8266 weather clock (sold as "SD PRO" or "Smart Weather Clock")
into a window with a pixel cat. You send messages and drawings to it from your phone.

![The display with the pixel cat](media/sillcat.gif)

The device is a 3D model, but the picture on its screen comes from the real drawing code of the firmware
([sharper video](media/sillcat.mp4)).

![Four colours of the case](media/colours.png)

## What it does

- Shows the time and a landscape that follows the clock: sunrise, day, sunset, moon and stars.
- Shows the weather outside: clouds, fog, rain, storm, snow that piles up on the sill.
- Plays messages: the cat brings a letter, then the text or your drawing appears. Messages can be planned.
- Knows your calendar: countdowns to trips, birthdays, anniversaries, Christmas, New Year's Eve.
- The cat sleeps, walks, plays with yarn, watches a bird and hunts a spider ("troll mode").
- The cat is happy after a message and sad after two days without one.
- Every month together adds one more thing to the window: a flower, a cactus, a fish bowl, a kitten.
- Updates itself over Wi-Fi. A demo mode plays all the scenes.

Messages may use English and Czech letters. The time zone is Central European, change it in `server/planner.py` and `firmware/src/net.cpp`.

## Parts

| Folder | What it is |
|---|---|
| `firmware/` | ESP8266 firmware (PlatformIO, TFT_eSPI) |
| `server/` | Python server without dependencies: web app, messages, planner, weather, firmware updates |
| `android/` | Small Android app and a home screen widget |
| `tools/` | `scene.json` holds all sprites and colours, `sim/` runs the drawing code on a computer |
| `media/` | 3D model and film (Blender), `sillcat-shell.stl` is the outer shape of the case, made from photos and not a printable replacement |

## Hardware

ESP8266 (ESP-12E, 4 MB flash) with a 1.54" 240×240 ST7789 display. Pins: MOSI 13, SCLK 14, CS 15, DC 0, RST 2.
They are set in `firmware/platformio.ini`.

## Setup

1. Tools: `python3 -m venv .venv && .venv/bin/pip install platformio pillow`.
2. Server: put `DEVICE_KEY=<long random text>` in `server/.env`, set your town in `server/compose.yaml`
   and run `docker compose up -d --build` in `server/`.
   - Port 8788 is the web app. **It has no login, so keep it in a private network** such as a tailnet.
   - Port 8789 is for the display. It needs HTTPS with a Let's Encrypt certificate, for example Tailscale Funnel.
3. Firmware: copy `firmware/include/secrets.example.h` to `secrets.h`, fill in the server and the same key.
4. `make release FW_NAME=clock-1` runs the tests and builds `firmware/.pio/build/display/firmware.bin`.
5. The stock updater has too little space for the full firmware. Upload the result of `make loader` first,
   renamed so that it starts with `SDP`, then the full firmware from the loader.

Replacing the stock firmware is at your own risk. Save a copy of the original one first if you can.

## Changing the look

Edit `tools/scene.json` and run `make scene`. It writes the data for the firmware, the web preview and the icon.
`make film BLENDER_PY=<python with bpy>` renders the animation above again.

The Barlow fonts are under the SIL Open Font License, see `tools/fonts/OFL.txt`.
