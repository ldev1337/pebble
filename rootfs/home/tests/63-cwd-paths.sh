# Relative reads after cd.
OLD=$(pwd)
cd /home/tests
A=$(grep -c 'Pebble shell stress suite' README.md)
cd "$OLD"
test "$A" -eq 1 && echo "PASS: relative paths after cd"
