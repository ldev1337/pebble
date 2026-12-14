# Parenthesized groups isolate assignments.
V=parent
( V=child; echo child-group )
test "$V" = parent && echo "PASS: subshell isolation"
