#!/bin/sh
# Put the explainer site (this folder) live on Vercel: lightkeep-teardown.vercel.app.
# The Vercel project's root folder is "web", so plain `vercel --prod` inside web/ looks for web/web and fails.
# This uploads a clean copy of web/ at the committed HEAD (no node_modules, no unsaved edits), 21 MB.
# Needs `vercel login` once. Run from anywhere in the repo: web/deploy.sh
set -e
ROOT=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/.vercel"
git -C "$ROOT" archive HEAD web | tar -x -C "$T"
printf '{"projectId":"prj_AoxzDMcyTfuXhUIeo8Cjzsn1jFGn","orgId":"team_rGxf8LokMtWcN8OQwYsSFdAa","projectName":"lightkeep-teardown"}' > "$T/.vercel/project.json"
(cd "$T" && vercel --prod --yes)
echo "live: https://lightkeep-teardown.vercel.app/"
