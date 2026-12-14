# 500 bounded iterations.
i=0
sum=0
while test "$i" -lt 500; do sum=$((sum+1)); i=$((i+1)); done
test "$i" -eq 500 && test "$sum" -eq 500 && echo "PASS: 500-loop"
