# Variable expansion and defaults.
bad=0
A=alpha
B="two words"
EMPTY=
test "$A" = alpha || bad=1
test "$B" = "two words" || bad=1
test "${NO_SUCH_VAR:-fallback}" = fallback || bad=1
test "${EMPTY:-used}" = used || bad=1
test -z "$NO_SUCH_VAR" || bad=1
test "$bad" -eq 0 && echo "PASS: variables/defaults"
