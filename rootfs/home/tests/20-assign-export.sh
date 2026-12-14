# export and unset.
export EXPORTED=yes
test "$EXPORTED" = yes || false
unset EXPORTED
test -z "$EXPORTED" && echo "PASS: export/unset"
