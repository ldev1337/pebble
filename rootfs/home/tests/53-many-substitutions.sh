# Repeated command substitution.
i=0
while test "$i" -lt 24; do V=$(echo "$i"); i=$((i+1)); done
test "$V" -eq 23 && echo "PASS: repeated substitution"
