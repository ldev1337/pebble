# Nested command substitution.
A=$(echo $(echo $(echo deep)))
test "$A" = deep && echo "PASS: nested substitution"
