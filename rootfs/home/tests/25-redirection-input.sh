A=$(cat < /home/tests/README.md)
B=$(cat /home/tests/README.md)
test -n "$A" && test "$A" = "$B" && echo "PASS: input redirection"