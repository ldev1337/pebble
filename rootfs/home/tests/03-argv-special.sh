# Runner passes alpha, "two words", omega.
bad=0
test "$#" -eq 3 || bad=1
test "$1" = alpha || bad=1
test "$2" = "two words" || bad=1
test "$3" = omega || bad=1
test -n "$0" || bad=1
test "$bad" -eq 0 && echo "PASS: positional parameters"
