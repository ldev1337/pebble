# POSIX dot command sources into the current shell.
. /home/tests/source-child.sh dot-arg
test "$FROM_SOURCE" = loaded && test "$SOURCE_ARG" = dot-arg && echo "PASS: dot source"
