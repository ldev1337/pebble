# Arithmetic comparison and unary operators.
N=7
A=$((N>=7))
B=$((N!=8))
C=$((!0))
D=$((-(2+3)))
test "$A" -eq 1 && test "$B" -eq 1 && test "$C" -eq 1 && test "$D" -eq -5 && echo "PASS: arithmetic comparisons"
