# Branch selection.
X=2
if test "$X" -eq 1; then R=bad
elif test "$X" -eq 2; then R=good
else R=bad
fi
test "$R" = good && echo "PASS: if/elif/else"
