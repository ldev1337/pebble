# cat over stdin and explicit dash.
A=$(printf 'stdin\n' | cat)
B=$(printf 'dash\n' | cat -)
test "$A" = stdin && test "$B" = dash && echo "PASS: cat streams"
