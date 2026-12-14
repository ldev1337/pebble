# sort lexical, unique, and numeric.
A=$(printf 'pear\napple\npear\nBanana\n' | sort)
B=$(printf 'pear\napple\npear\nBanana\n' | sort -u)
C=$(printf '10\n2\n1\n' | sort -n)
test "$A" = "Banana
apple
pear
pear" && test "$B" = "Banana
apple
pear" && test "$C" = "1
2
10" && echo "PASS: sort options"
