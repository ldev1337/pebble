true &
wait
A=$?
false &
wait
B=$?
test "$A" -eq 0 && test "$B" -ne 0 && echo "PASS: background/wait status"