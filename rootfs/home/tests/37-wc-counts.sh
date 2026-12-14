# wc counts on piped data.
A=$(printf 'abc\nde f\n' | wc -l | grep -c 2)
B=$(printf 'abc\nde f\n' | wc -w | grep -c 3)
C=$(printf 'abc\nde f\n' | wc -c | grep -c 9)
test "$A" -eq 1 && test "$B" -eq 1 && test "$C" -eq 1 && echo "PASS: wc counts"
