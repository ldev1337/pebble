# head/tail line and byte boundaries.
S='one
two
three
four'
A=$(printf 'one\ntwo\nthree\nfour\n' | head -n 2)
B=$(printf 'one\ntwo\nthree\nfour\n' | tail -n 2)
C=$(printf 'abc\n' | head -c 2)
test "$A" = "one
two" && test "$B" = "three
four" && test "$C" = ab && echo "PASS: head/tail"
