# uniq default, duplicates, unique lines.
A=$(printf 'a\na\nb\nc\nc\nc\n' | uniq)
B=$(printf 'a\na\nb\nc\nc\nc\n' | uniq -d)
C=$(printf 'a\na\nb\nc\nc\nc\n' | uniq -u)
test "$A" = "a
b
c" && test "$B" = "a
c" && test "$C" = b && echo "PASS: uniq options"
