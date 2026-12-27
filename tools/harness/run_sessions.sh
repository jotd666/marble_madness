#!/bin/bash
# picture test of the Amiga build (build_amiga.sh first): 12 random games (all
# the races, 1 & 2 players), compared to the arcade rendering of the same video
# RAM & palette. Shows the pictures with more than 300 different pixels
# ./run_sessions.sh [session numbers]. NTSC=1, CYCLES=600 (CPU cycles per
# line)... are used by amigasim
cd "$(dirname "$0")"
one() {
	s=$1; o=${OUT:-/tmp/marble}/s$s; rm -rf $o; mkdir -p $o
	CUSTOM3=$((s%6)) ./amigasim -frames 6500 -save 7 -input sessions/rnd$s.txt -out $o > $o/log.txt 2>&1
	echo "session $s: $(grep "pictures compared" $o/log.txt), errors: $(grep -c "bad\|outside\|ILLEGAL\|osd_break" $o/log.txt), big differences: $(grep "different pixels, context" $o/log.txt | awk '$3>300{printf "%s%s ",$2,$3}')"
}
export -f one
printf "%s\n" ${@:-0 1 2 3 4 5 6 7 8 9 10 11} | xargs -P2 -I{} bash -c "one {}"
