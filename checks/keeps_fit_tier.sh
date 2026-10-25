#!/bin/sh
# Scan the tier power p and the first-keep factor f for build/balance --keeps --fit (prices and scale are fitted for each pair,
# 100 s a run) and print each pair's bands out, so the pair that leaves the fewest out is read off.
# Usage: checks/keeps_fit_tier.sh "P..." "F..." [JOBS]   e.g. checks/keeps_fit_tier.sh "0.8 0.9 1.0" "0.6 0.7 0.8 0.9 1.0" 8
P=${1:-0.8 0.9 1.0}; F=${2:-1.0}; J=${3:-6}
d=$(mktemp -d)
for p in $P; do for f in $F; do echo "$p $f"; done; done | xargs -P "$J" -L 1 sh -c 'TIER=$0 FIRST=$1 build/balance --keeps --fit > "'$d'/$0_$1.txt" 2>&1'
for p in $P; do for f in $F; do
  echo "p $p f $f: $(grep -c 'OUT OF BAND' "$d/${p}_$f.txt") out; $(grep 'fit 24' "$d/${p}_$f.txt" | sed 's/^ *fit 24: //')"
  grep 'OUT OF BAND' "$d/${p}_$f.txt" | sed 's/^/    /'
done; done
echo "(full output in $d)"
