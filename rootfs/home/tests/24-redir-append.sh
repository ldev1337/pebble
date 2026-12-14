R=0
echo first > /dev/null || R=1
echo second >> /dev/null || R=1
printf 'third\n' >> /dev/null || R=1
test "$R" -eq 0 && echo "PASS: output/append redirection"