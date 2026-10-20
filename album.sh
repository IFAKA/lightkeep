#!/bin/sh
# album.sh - the soundtrack album, start to end (ALBUM.md): renders the 12 tracks with their bands (build/album),
# the cover drawn from the game's own art (build/cover), and tagged FLACs with the cover in them.
# usage: ./album.sh [dir]   (default soundtrack/; needs ffmpeg and flac)
set -e
dir=${1:-soundtrack}
make -s album cover
build/album "$dir"
build/cover "$dir/cover.ppm" > /dev/null
ffmpeg -loglevel error -y -i "$dir/cover.ppm" "$dir/cover.png"
rm -f "$dir/cover.ppm"
n=0
rm -rf "$dir/wav" "$dir/flac"   # a renamed track would otherwise leave its old file behind
mkdir -p "$dir/wav" "$dir/flac"
mv "$dir"/[0-9][0-9]\ *.wav "$dir/wav/"
for f in "$dir"/wav/*.wav; do
    n=$((n + 1))
    name=$(basename "$f" .wav)
    flac -s -f --best --picture="$dir/cover.png" -T "TITLE=${name#?? }" -T "TRACKNUMBER=$n" -T "TRACKTOTAL=12" \
        -T "ALBUM=Until Tomorrow (Original Soundtrack)" -T "ARTIST=LIGHTKEEP" -T "ALBUMARTIST=LIGHTKEEP" \
        -T "GENRE=Soundtrack" -T "DATE=2026" -o "$dir/flac/$name.flac" "$f"
done
echo "album.sh: $n tracks in $dir (wav/, flac/, cover.png, tracklist.md)"
