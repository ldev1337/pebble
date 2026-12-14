# Arithmetic precedence and integer operators.
A=$((2+3*4))
B=$(((2+3)*4))
C=$((20/3))
D=$((20%3))
test "$A" -eq 14 && test "$B" -eq 20 && test "$C" -eq 6 && test "$D" -eq 2 && echo "PASS: arithmetic precedence"
