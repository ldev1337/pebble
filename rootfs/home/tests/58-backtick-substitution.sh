# Backtick command substitution.
A=`echo backtick-ok`
test "$A" = backtick-ok && echo "PASS: backtick substitution"
