# Predicates against existing rootfs paths.
bad=0
test -e /etc/motd || bad=1
test -f /etc/motd || bad=1
test -d /home || bad=1
test -d /home/tests || bad=1
test ! -e /no-such-pebble-path || bad=1
test "$bad" -eq 0 && echo "PASS: file predicates"
