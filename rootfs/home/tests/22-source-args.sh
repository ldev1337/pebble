# source executes in the current shell and receives positional arguments.
source /home/tests/source-child.sh passed
test "$FROM_SOURCE" = loaded && test "$SOURCE_ARG" = passed && echo "PASS: source state/args"
