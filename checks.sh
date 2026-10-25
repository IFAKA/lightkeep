#!/bin/sh
# checks.sh - LIGHTKEEP's checks (make test-lk builds them, then runs this). The list is checks.list; the runner is the console's.
# usage: ./checks.sh [name...]   (NOCACHE=1 runs even what the cache already passed)
cd "$(dirname "$0")" || exit 1
CONSOLE=$(make -s print-console) || exit 1
exec "$CONSOLE/runchecks.sh" "$@"
