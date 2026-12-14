# Previous command status.
true
A=$?
false
B=$?
:
C=$?
test "$A" -eq 0 && test "$B" -eq 1 && test "$C" -eq 0 && echo "PASS: command status"
