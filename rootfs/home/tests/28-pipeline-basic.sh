# Two- and three-stage pipelines.
A=$(printf 'red\nblue\ngreen\n' | sort)
B=$(printf 'a\nb\n' | cat | cat)
test "$A" = "blue
green
red" && test "$B" = "a
b" && echo "PASS: basic pipelines"
