A=$(ls /no-such-pebble-path 2>/dev/null)
R=$?
test "$R" -ne 0 && test -z "$A" && echo "PASS: stderr redirection"