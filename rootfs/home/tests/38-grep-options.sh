A=$(printf 'Alpha\nbeta\nALPHA!\n' | grep -i alpha)
B=$(printf 'Alpha\nbeta\nALPHA!\n' | grep -F -x beta)
printf 'x\ny\n' | grep -q y
C=$?
printf 'x\ny\n' | grep -q z
D=$?
test "$A" = "Alpha
ALPHA!" && test "$B" = beta && test "$C" -eq 0 && test "$D" -eq 1 && echo "PASS: grep options/status"