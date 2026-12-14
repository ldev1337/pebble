# Globbing against existing rootfs files.
N=0
for X in /home/tests/0[1-2]-*.sh; do N=$((N+1)); done
test "$N" -eq 2 && echo "PASS: glob in for list"
