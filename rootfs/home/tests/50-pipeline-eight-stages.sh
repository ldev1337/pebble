# Pipeline near the fixed process capacity.
A=$(printf 'bounded\n' | cat | cat | cat | cat | cat | cat | cat)
test "$A" = bounded && echo "PASS: eight-stage pipeline"
