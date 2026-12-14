# Run normal deterministic tests; optional 90-* probes are excluded.
PASS=0
FAIL=0
TOTAL=0
echo "Pebble shell stress suite"
for f in /home/tests/[0-6][0-9]-*.sh; do
 TOTAL=$((TOTAL+1))
 echo ""
 echo "[$TOTAL] $f"
 "$f" alpha "two words" omega
 R=$?
 if test "$R" -eq 0; then PASS=$((PASS+1)); else FAIL=$((FAIL+1)); echo "FAIL: status $R"; fi
done
echo ""
echo "RESULT: $PASS passed / $FAIL failed / $TOTAL total"
test "$FAIL" -eq 0
