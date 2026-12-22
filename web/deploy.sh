#!/bin/sh
# Put the explainer site (this folder) live on Vercel: lightkeep-teardown.vercel.app.
# The Vercel project's root folder is "web", so plain `vercel --prod` inside web/ looks for web/web and fails.
# This uploads a clean copy of web/ at the committed HEAD (no node_modules, no unsaved edits)
# plus docs/trailer.mp4 as /trailer.mp4 and the game (make web-lk) as /play.
# Needs `vercel login` once. Run from anywhere in the repo: web/deploy.sh
set -e
ROOT=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/.vercel"
TRAILER="$ROOT/docs/trailer.mp4"
make -s -C "$ROOT" web-lk
git -C "$ROOT" archive HEAD web | tar -x -C "$T"
cp "$TRAILER" "$T/web/public/trailer.mp4"
mkdir -p "$T/web/public/play"
cp "$ROOT/build-web/index.js" "$ROOT/build-web/index.wasm" "$ROOT/build-web/font.js" "$T/web/public/play/"
# the page is served at /play (no slash): <base> keeps its file names inside /play/
sed 's|<head>|<head><base href="/play/">|' "$ROOT/build-web/index.html" > "$T/web/public/play/index.html"
grep -q 'base href="/play/"' "$T/web/public/play/index.html"
printf '{"projectId":"prj_AoxzDMcyTfuXhUIeo8Cjzsn1jFGn","orgId":"team_rGxf8LokMtWcN8OQwYsSFdAa","projectName":"lightkeep-teardown"}' > "$T/.vercel/project.json"
(cd "$T" && vercel --prod --yes)
echo "live: https://lightkeep-teardown.vercel.app/"
