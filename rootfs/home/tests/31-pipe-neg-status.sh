# Pipeline and negation status.
true | true
A=$?
false | true
B=$?
! false | true
C=$?
test "$A" -eq 0 && test "$B" -eq 0 && test "$C" -eq 1 && echo "PASS: pipeline status"
