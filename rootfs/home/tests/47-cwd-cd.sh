# cd/pwd using existing directories.
OLD=$(pwd)
cd /home
NOW=$(pwd)
cd "$OLD"
test "$NOW" = /home && test "$(pwd)" = "$OLD" && echo "PASS: cd/pwd"
