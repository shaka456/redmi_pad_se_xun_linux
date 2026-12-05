#!/bin/bash
# xun quad-speaker validation: plays each corner in sequence.
# Order heard by the listener: rd (BR), pause, ru (TR), pause,
# lu (TL), pause, ld (BL), pause, then all four together.
set -u
CTL=/tmp/xun-audioctl
run() { echo astronema | sudo -S -p '' "$@"; }

play() { # $1 = seconds
	speaker-test -D hw:0,0 -c2 -t sine -f 440 -l99 >/dev/null 2>&1 &
	local pid=$!
	sleep "$1"
	kill "$pid" 2>/dev/null
	wait "$pid" 2>/dev/null
	sleep 1
}

run sh -c "$CTL apply" || true
sleep 1
echo "== estado =="
run sh -c "$CTL status" | sed -n '2,15p'
run sh -c "$CTL status" | sed -n '/Amps:/,$p'

for c in rd ru lu ld; do
	echo "== test $c =="
	run sh -c "$CTL test $c" || true
	play 6
done

echo "== test all =="
run sh -c "$CTL test all" || true
play 8
echo "== fin =="
