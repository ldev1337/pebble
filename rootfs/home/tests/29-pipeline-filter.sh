# Unix-style text pipeline.
OUT=$(printf 'apple\npear\napricot\n' | grep '^a' | sort | uniq)
test "$OUT" = "apple
apricot" && echo "PASS: grep/sort/uniq pipeline"
