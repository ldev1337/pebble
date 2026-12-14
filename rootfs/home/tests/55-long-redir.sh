i=0
R=0
while test "$i" -lt 100; do
    echo "line-$i" >> /dev/null || R=1
    i=$((i+1))
done
test "$i" -eq 100 && test "$R" -eq 0 && echo "PASS: 100 redirected writes"