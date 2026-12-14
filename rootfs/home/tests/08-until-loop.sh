# until loop.
i=0
until test "$i" -ge 9; do i=$((i+1)); done
test "$i" -eq 9 && echo "PASS: until loop"
