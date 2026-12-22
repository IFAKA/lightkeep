#!/bin/sh
# web/publish.sh: build the browser version (make web-lk) and put it on GitHub Pages (https://ifaka.github.io/lightkeep/).
# The gh-pages branch holds only the built files, one commit, replaced each time (the source lives on main).
set -e
cd "$(dirname "$0")/.."
make -s web-lk
URL=$(git remote get-url origin); SRC=$(git rev-parse --short HEAD)
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cp build-web/index.html build-web/index.js build-web/index.wasm build-web/font.js docs/trailer.mp4 "$D/"; touch "$D/.nojekyll"
cd "$D"; git init -q -b gh-pages; git add .; git commit -q -m "Browser build of LIGHTKEEP from $SRC (web/publish.sh)"
git push -q -f "$URL" gh-pages
echo "published $SRC: https://ifaka.github.io/lightkeep/ (live in about a minute)"
