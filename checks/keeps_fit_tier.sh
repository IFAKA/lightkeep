#!/bin/sh
# Scan the tier curve's power for build/balance --keeps --fit (prices and scale are fitted for each, 100 s a run, all in parallel)
# and print each power's bands out, so the one that leaves the fewest out is read off. Usage: hal/keeps_fit_tier.sh [POWER...]
powers=${*:-0.8 0.9 1.0 1.1 1.2}
d=$(mktemp -d)
pids=
for t in $powers; do TIER=$t build/balance --keeps --fit > "$d/$t.txt" 2>&1 & pids="$pids $!"; done
wait $pids
for t in $powers; do
  echo "TIER $t: $(grep -c 'OUT OF BAND' "$d/$t.txt") out; $(grep 'fit 24' "$d/$t.txt" | sed 's/^ *fit 24: //')"
  grep 'OUT OF BAND' "$d/$t.txt" | sed 's/^/    /'
done
echo "(full output in $d)"
