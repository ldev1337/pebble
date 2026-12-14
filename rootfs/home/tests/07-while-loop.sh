# Bounded while loop and arithmetic.
i=0
sum=0
while test "$i" -lt 20; do sum=$((sum+i)); i=$((i+1)); done
test "$i" -eq 20 && test "$sum" -eq 190 && echo "PASS: while/arithmetic"
