#!/bin/sh
# Play the SDL build as a real macOS app: a program started from a terminal (or tmux) can get a window that never takes the keys or the mouse; an app opened by Launch Services does.
# Usage: ./play-mac.sh   (after make sdl-lk). Saves go to ./saves as always.
set -e
cd "$(dirname "$0")"
A=build/LIGHTKEEP.app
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
printf '#!/bin/sh\ncd "%s"\nexec build/sdl-lk\n' "$PWD" > "$A/Contents/MacOS/run"
chmod +x "$A/Contents/MacOS/run"
open "$A"
