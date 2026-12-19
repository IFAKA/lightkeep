#!/bin/sh
# Every screen, and how a player first reaches it. "play": some code outside the menus opens it (a button, a
# block, an event); "menu": only another menu does (the pause list, a tab). A player who never pauses never meets
# a menu-only screen, so each one must be a system screen or an archive (listed below), or a known gap: fixing
# a gap means giving it an entrance in play (the arrow, a toast, a use mark), then taking it off KNOWN.
# Run: src/entrances.sh   (exit 1: a new menu-only screen nobody decided on)
cd "$(dirname "$0")" || exit 1
SYSTEM="SC_PLAY SC_TITLE SC_SLOTS SC_MODE SC_DELETE SC_SETTINGS SC_PAUSE SC_PARENT SC_ENTRY SC_NAMES SC_DAILY SC_RACE SC_END SC_BYE SC_DEAD SC_REST SC_SEEYA"
ARCHIVE="SC_ALBUM SC_PHOTOS SC_GALLERY SC_PLACES"            # lists of what is already done: nothing depends on opening them
KNOWN=""                                           # gaps: none now
screens=$(sed -n '/^enum { SC_PLAY/,/};/p' menus.h | grep -o 'SC_[A-Z]*')
bad=0
hotel=$(ls ../../hotel/src/*.c ../../../../hotel/src/*.c 2>/dev/null)     # the hotel repo, when it sits beside this one: it opens screens too
for s in $screens; do
    play=$(grep -l "menu_\(open\|push\)($s\b" *.c $hotel | grep -v '^menus' | tr '\n' ' ')
    [ "$s" = SC_PLACES ] && play=      # guide.c's places_open() is only called by the pause list
    [ "$s" = SC_WARDROBE ] && play=menus_entry.c   # a pet just named in the world: its wardrobe opens
    case " $SYSTEM " in *" $s "*) kind=system;; *) case " $ARCHIVE " in *" $s "*) kind=archive;; *) kind=;; esac;; esac
    if [ -n "$play" ]; then how="play: $play"; else how="menu only"; fi
    note=
    if [ -z "$play" ] && [ -z "$kind" ]; then
        case " $KNOWN " in *" $s "*) note="  <- KNOWN GAP";; *) note="  <- NEW GAP"; bad=1;; esac
    fi
    printf '%-13s %-8s %s%s\n' "$s" "$kind" "$how" "$note"
done
exit $bad
