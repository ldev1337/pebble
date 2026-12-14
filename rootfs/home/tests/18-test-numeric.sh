# Integer test operators.
bad=0
test 2 -eq 2 || bad=1
test 2 -ne 3 || bad=1
test 2 -lt 3 || bad=1
test 2 -le 2 || bad=1
test 3 -gt 2 || bad=1
test 3 -ge 3 || bad=1
test "$bad" -eq 0 && echo "PASS: test numeric operators"
