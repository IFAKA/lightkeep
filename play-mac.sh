#!/bin/sh
# Play the SDL build as a real macOS app: a program started from a terminal (or tmux) can get a window that never takes the keys or the mouse; an app opened by Launch Services does.
# Usage: ./play-mac.sh        the Mac build (builds first). Saves go to ./saves as always.
#        ./play-mac.sh two    two players, a try: builds build/sdl-lk-coop and opens two windows (src/coop.c)
#        ./play-mac.sh demo   the same, both played by the program: walking, placing and breaking nonstop
#        ./play-mac.sh --pico  the game runs on a Pico 2 on USB, this window shows it and sends the keys (console-core PICO.md,
#                             "Play over USB"). Messages go to build/pico-play.log.
set -e
cd "$(dirname "$0")"
A=build/LIGHTKEEP.app
RUN="exec build/sdl-lk"
W=${1:-}
if [ "$W" = two ] || [ "$W" = demo ]; then
    make -s build/sdl-lk-coop
    RUN="exec build/sdl-lk-coop"
    [ "$W" = demo ] && RUN="LK_BOT=1 exec build/sdl-lk-coop"
fi
[ -n "$W" ] || make -s build/sdl-lk
if [ "$W" = --pico ]; then
    make -s build/pico-play
    ls /dev/cu.usbmodem* >/dev/null 2>&1 || { echo "no Pico on USB"; exit 1; }
    RUN="exec build/pico-play --serial >build/pico-play.log 2>&1"
fi
rm -rf "$A"; mkdir -p "$A/Contents/MacOS"
cat > "$A/Contents/Info.plist" <<P
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>CFBundleName</key><string>LIGHTKEEP</string>
<key>CFBundleIdentifier</key><string>local.lightkeep</string>
<key>CFBundleExecutable</key><string>run</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
P
printf '#!/bin/sh\ncd "%s"\n%s\n' "$PWD" "$RUN" > "$A/Contents/MacOS/run"
chmod +x "$A/Contents/MacOS/run"
open "$A"
if [ "$W" = two ] || [ "$W" = demo ]; then sleep 1; open -n "$A"; fi
