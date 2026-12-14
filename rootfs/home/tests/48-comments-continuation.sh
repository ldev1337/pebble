# Comments and newline-separated commands; no backslash continuation.
A=one
# A full-line comment between commands.
B=two
C=three
test "$A" = one && test "$B" = two && test "$C" = three && echo "PASS: comments/newlines"
