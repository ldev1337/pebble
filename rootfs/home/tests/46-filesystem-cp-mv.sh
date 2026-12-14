# The supplied rootfs is mounted read-only; mutation checks cannot run here.
# Use read-only source plus /dev/null to exercise the copy data path.
cp /home/tests/README.md /dev/null && echo "PASS: cp to device"
echo "SKIP: mkdir/mv/rm mutations (read-only rootfs)"
