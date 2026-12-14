A=$(printf 'alpha\nbeta\ngamma\n' | tee /dev/null)
test "$A" = "alpha
beta
gamma" && echo "PASS: tee streams"