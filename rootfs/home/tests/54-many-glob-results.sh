# Count the known two-digit test scripts; no files are created.
N=0
for X in /home/tests/??-*.sh; do N=$((N+1)); done
test "$N" -eq 66 && echo "PASS: 66-result glob"
