# Quoted expansion preserves embedded whitespace.
V="one two"
B=$(printf '<%s>' "$V")
test "$B" = '<one two>' && echo "PASS: quoted field"
