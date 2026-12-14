# *, ?, and bracket expression on known rootfs names.
A=0
for X in /home/tests/0[1-3]-*.sh; do A=$((A+1)); done
B=0
for X in /home/tests/0?-*.sh; do B=$((B+1)); done
C=0
for X in /home/tests/??-*.sh; do C=$((C+1)); done
test "$A" -eq 3 && test "$B" -eq 9 && test "$C" -eq 66 && echo "PASS: glob patterns"
