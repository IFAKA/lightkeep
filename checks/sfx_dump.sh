#!/bin/sh
# sfx_dump.sh - the game's own UI sounds (audio.c, via build/sfxdump) as small mono m4a files for the public page.
# usage: sh checks/sfx_dump.sh [OUTDIR]   (default web/public/audio/sfx; needs ffmpeg)
set -e
out=${1:-web/public/audio/sfx}
make -s build/sfxdump
tmp=$(mktemp -d)
build/sfxdump "$tmp"
mkdir -p "$out"
for f in "$tmp"/*.wav; do
    n=$(basename "$f" .wav)
    ffmpeg -loglevel error -y -i "$f" -ac 1 -c:a aac -b:a 48k "$out/$n.m4a"
done
rm -rf "$tmp"
ls -l "$out"
