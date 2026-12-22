# Worktrees share the virtualenv of the main checkout.
ROOT := $(shell dirname "$$(git rev-parse --path-format=absolute --git-common-dir)")
PY   := $(ROOT)/.venv/bin/python
PIO  := $(ROOT)/.venv/bin/pio
JDK  := /opt/homebrew/opt/openjdk@17/libexec/openjdk.jdk/Contents/Home
export FW_NAME ?= clock-1
# Shared object cache: a fresh worktree does not recompile the whole core.
export PLATFORMIO_BUILD_CACHE_DIR ?= $(ROOT)/.pio/cache

test-server:
	cd server && python3 -m unittest -v
test-logic:
	cd firmware && $(PIO) test -e native
build:
	cd firmware && $(PIO) run -e display
release: test-server test-logic test-scene
	@test -f firmware/include/secrets.h || { echo "missing firmware/include/secrets.h"; exit 1; }
	$(MAKE) build
	grep -q DISPLAY-BASE-1 firmware/.pio/build/display/firmware.bin
	@test $$(wc -c < firmware/.pio/build/display/firmware.bin) -le 1044464
# The stock SD PRO updater has about 552 KB free and its page only takes names starting with SDP.
loader:
	@test -f firmware/include/secrets.h || { echo "missing firmware/include/secrets.h"; exit 1; }
	cd firmware && $(PIO) run -e loader
	@test $$(wc -c < firmware/.pio/build/loader/firmware.bin) -le 552960
fonts:
	$(PY) tools/make_fonts.py
scene:
	$(PY) tools/make_scene.py
test-scene:
	$(PY) -m unittest discover -s tools
# Android app. The server offers server/sillcat.apk, installed apps update themselves from it.
# android/sillcat.jks signs it: without the same key the phone refuses the update. Keep a backup.
apk: android/sillcat.jks
	mkdir -p android/src/main/res/drawable-nodpi && cp server/icon.png android/src/main/res/drawable-nodpi/icon.png
	host=$$(sed -n 's/.*SERVER_HOST "\(.*\)"/\1/p' firmware/include/secrets.h); test -n "$$host"; \
	build=$$(( $$(date +%s) / 60 )); \
	cd android && JAVA_HOME=$(JDK) ANDROID_HOME=$(HOME)/Library/Android/sdk \
	  gradle -q assembleRelease -PserverUrl=https://$$host:8444 -PbuildNumber=$$build && \
	cp build/outputs/apk/release/*-release.apk ../server/sillcat.apk && echo "{\"version\": $$build}" > ../server/sillcat.json
android/sillcat.jks:
	(umask 077; openssl rand -hex 24 > android/sillcat.password)
	$(JDK)/bin/keytool -genkeypair -keystore $@ -alias sillcat -keyalg RSA -keysize 3072 -validity 20000 \
	  -dname CN=Sillcat -storepass:file android/sillcat.password
.PHONY: apk scene test-scene test-server test-logic build release loader fonts
# The film in the README: frames from the firmware's own drawing code, then the 3D render.
# BLENDER_PY is a Python with `pip install bpy pillow`.
BLENDER_PY ?= python3
frames:
	mkdir -p media/build/screen
	c++ -std=c++17 -O1 -Itools/sim -Ifirmware/src -Ifirmware/include -o media/build/sim tools/sim/film.cpp \
	  $(addprefix firmware/src/,sillcat_window.cpp sillcat_card.cpp sillcat_paint.cpp scene_data.cpp fonts.cpp)
	media/build/sim media/build/screen
film: frames
	$(BLENDER_PY) media/render.py film
	ffmpeg -y -loglevel error -framerate 24 -i media/build/film/%04d.png -c:v libx264 -crf 18 -pix_fmt yuv420p -movflags +faststart media/sillcat.mp4
	ffmpeg -y -loglevel error -i media/sillcat.mp4 -vf "fps=12,scale=480:-1:flags=lanczos,split[a][b];[a]palettegen=max_colors=160[p];[b][p]paletteuse=dither=bayer:bayer_scale=4" media/sillcat.gif
.PHONY: frames film
