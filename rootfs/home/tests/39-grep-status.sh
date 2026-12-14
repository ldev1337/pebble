# grep distinguishes match from no match.
printf 'present\n' | grep -q present
A=$?
printf 'present\n' | grep -q absent
B=$?
test "$A" -eq 0 && test "$B" -eq 1 && echo "PASS: grep status"
