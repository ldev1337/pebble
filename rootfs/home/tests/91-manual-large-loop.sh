# Optional 2,000-iteration scheduler/stack/heap pressure probe.
i=0
while test "$i" -lt 2000; do i=$((i+1)); done
test "$i" -eq 2000 && echo "PASS: 2000-iteration loop"
