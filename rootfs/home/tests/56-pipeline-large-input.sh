# 120 records through several pipeline stages.
N=$(seq 1 120 | sort -n | tail -n 1)
C=$(seq 1 120 | wc -l | grep -c 120)
test "$N" = 120 && test "$C" -eq 1 && echo "PASS: large pipeline input"
