# tr ranges, deletion, and squeezing.
A=$(printf 'abc xyz 123\n' | tr 'a-z' 'A-Z')
B=$(printf 'abc 123\n' | tr -d '[:digit:]')
C=$(printf 'a   b\n' | tr -s ' ')
test "$A" = 'ABC XYZ 123' && test "$B" = 'abc ' && test "$C" = 'a b' && echo "PASS: tr transforms"
