# printf signed integer, width, padding, escapes.
A=$(printf '%s:%d:%04d:\n' word -7 12)
test "$A" = 'word:-7:0012:' && echo "PASS: printf formats"
