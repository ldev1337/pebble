# Brace groups run in the current shell.
V=before
{ V=after; W=created; }
test "$V" = after && test "$W" = created && echo "PASS: brace group state"
