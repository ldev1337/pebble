i=0
R=0
while test "$i" -lt 24; do
    echo "process-$i" > /dev/null || R=1
    i=$((i+1))
done
test "$i" -eq 24 && test "$R" -eq 0 && echo "PASS: process churn"