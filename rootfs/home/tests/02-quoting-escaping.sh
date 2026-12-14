# Quoting and escaped whitespace.
bad=0
A='single quoted value'
B="double quoted value"
C=escaped\ value
test "$A" = "single quoted value" || bad=1
test "$B" = "double quoted value" || bad=1
test "$C" = "escaped value" || bad=1
test 'literal $A' = 'literal $A' || bad=1
test "$bad" -eq 0 && echo "PASS: quoting/escaping"
