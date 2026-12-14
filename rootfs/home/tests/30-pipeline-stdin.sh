# Utilities read standard input when no path is given.
A=$(printf 'one\ntwo\n' | grep -F two)
B=$(printf 'one\ntwo\n' | wc -l)
test "$A" = two && test -n "$B" && echo "PASS: utility stdin"
