# String test operators.
bad=0
test -z "" || bad=1
test -n value || bad=1
test left = left || bad=1
test left != right || bad=1
test ! "" || bad=1
test "$bad" -eq 0 && echo "PASS: test string operators"
