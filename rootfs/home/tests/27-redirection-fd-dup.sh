A=$(ls /no-such-pebble-path 2>&1)
B=$(ls /no-such-pebble-path 2>/dev/null)
C=$(ls /no-such-pebble-path 2>&1 > /dev/null)
D=$(ls /no-such-pebble-path > /dev/null 2>&1)
test -n "$A" && test -z "$B" && test -n "$C" && test -z "$D" && echo "PASS: fd duplication/order"