# Explicit for-list with a quoted field.
N=0
for X in red green blue "two words"; do N=$((N+1)); done
test "$N" -eq 4 && echo "PASS: for list"
