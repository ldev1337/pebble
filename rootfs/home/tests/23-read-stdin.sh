# read from a readable rootfs file; no temporary file creation.
read GOT < /home/tests/README.md
test -n "$GOT" && echo "PASS: read redirected stdin"
