# Short circuit and logical negation.
A=0
false && A=1
true || A=2
false || A=3
true && A=4
! false
test "$A" -eq 4 && echo "PASS: and/or/negation"
