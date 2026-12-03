#!/bin/sh
# Assertions over the logs produced by `make test`.  usage: check.sh build-dir
B=${1:-build}; fail=0
ck(){ f=$1; shift; if grep -qF -- "$1" "$B/$f"; then echo "  ok    $2"; else echo "  FAIL  $2   (expected: $1)"; fail=1; fi; }
echo "checks:"
ck t1.log "scheduler growth ok" "growable scheduler tables + OOM recovery"
ck t1.log "Hello from a position-independent ELF64 program" "PIE ELF loads and runs"
ck t1.log "counter = 3000" "threads + semaphores (mutual exclusion)"
ck t1.log "nested 42" "command substitution + arithmetic"
ck t1.log "n1" "for loop"
ck t1.log "i=3" "while loop"
ck t1.log "2 2 10" "subshell piped into wc"
ck t1.log "hello
hello
hello" "yes | head (pipe EOF / EPIPE)"
ck t1.log "/os/prog/head" "multi-level glob"
ck t1.log "bg-started
bg-done" "background job + wait"
ck t1.log "aliased there" "alias"
ck t1.log "square of 5 = 25" "script (source) with while/test/\$(( ))"
ck t1.log "status=127" "unknown command status"
ck t1.log "ctx switch" "bench runs (ctx switch)"
ck t1.log "is /os/prog/hello" "type builtin"
ck t1.log "disk" "free shows disk"
ck t2.log "persisted-across-reboot" "SlabFS write persists across reboot"
ck t2.log "5 69 325" "copied file persists across reboot"
ck t3.log "X
Hello pebble
second line" "editor: type, split line, save"
ck t3.log "VT3 sh" "3-pane layout"
ck t3.log "T E T R I S" "tetris renders"
ck t4.log "tetris-exited-ok" "tetris quits cleanly"
ck t4.log "########################" "tetris board border drawn"
[ $fail = 0 ] && echo "ALL TESTS PASSED" || { echo "SOME TESTS FAILED"; exit 1; }
