#!/bin/sh
# album.sh - the soundtrack album, start to end (ALBUM.md): renders the 12 tracks with their bands (./album),
# the cover from the game's own title screen (./title), and tagged FLACs with the cover in them.
# usage: ./album.sh [dir]   (default soundtrack/; needs python3 with numpy, ffmpeg and flac)
set -e
dir=${1:-soundtrack}
make -s album title
./album "$dir"
shots=$(mktemp -d)
./title "$shots" > /dev/null
# The cover: the title's sky and logo over its world, the menu taken out (the sky between is the title's own, graded)
python3 -I - "$shots/t01-stock.ppm" "$dir/cover.ppm" <<'EOF'
import sys
import numpy as np
b = open(sys.argv[1], 'rb').read().split(b'\n', 3)
w, h = map(int, b[1].split())
a = np.frombuffer(b[3], np.uint8).reshape(h, w, 3).astype(float)
top, bot = a[0:50], a[166:240]   # the logo, without its tagline
mid_h = w - len(top) - len(bot)
sky = a[166, w - 40:w].mean(0)
mid = np.stack([a[49] * (1 - t) + sky * t for t in np.linspace(0, 1, mid_h)])
c = np.concatenate([top, mid, bot])
for k in range(12):
    c[len(top) + mid_h + k] = sky * (1 - k / 12) + c[len(top) + mid_h + k] * (k / 12)
c = np.clip(c, 0, 255).astype(np.uint8).repeat(15, 0).repeat(15, 1)   # 3600 x 3600: distributors want 3000 or more
open(sys.argv[2], 'wb').write(b'P6\n%d %d\n255\n' % (c.shape[1], c.shape[0]) + c.tobytes())
EOF
ffmpeg -loglevel error -y -i "$dir/cover.ppm" "$dir/cover.png"
rm -f "$dir/cover.ppm"
rm -rf "$shots"
n=0
mkdir -p "$dir/wav" "$dir/flac"
mv "$dir"/[0-9][0-9]\ *.wav "$dir/wav/"
for f in "$dir"/wav/*.wav; do
    n=$((n + 1))
    name=$(basename "$f" .wav)
    flac -s -f --best --picture="$dir/cover.png" -T "TITLE=${name#?? }" -T "TRACKNUMBER=$n" -T "TRACKTOTAL=12" \
        -T "ALBUM=BLOCK GAME: The World (Original Soundtrack)" -T "ARTIST=BLOCK GAME" -T "ALBUMARTIST=BLOCK GAME" \
        -T "GENRE=Soundtrack" -T "DATE=2026" -o "$dir/flac/$name.flac" "$f"
done
echo "album.sh: $n tracks in $dir (wav/, flac/, cover.png, tracklist.md)"
