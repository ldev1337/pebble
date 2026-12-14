# Command substitution and quoting.
A=$(echo pebble)
B="$(echo one two)"
test "$A" = pebble && test "$B" = "one two" && echo "PASS: command substitution"
