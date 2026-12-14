# Optional deeper recursive substitution probe.
A=$(echo $(echo $(echo $(echo nested))))
test "$A" = nested && echo "PASS: nested substitution depth 4"
