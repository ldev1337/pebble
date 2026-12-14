# seq ranges and separators.
A=$(seq 3)
B=$(seq 2 2 8)
C=$(seq -s , 1 3)
test "$A" = "1
2
3" && test "$B" = "2
4
6
8" && test "$C" = 1,2,3 && echo "PASS: seq"
