# Pebble shell stress suite

Install this directory at `/home/tests/`. Run inside Pebble:

    source /home/tests/run.sh

The runner executes tests 01-63 and passes three sentinel arguments. The
optional pressure probes 90-92 are excluded from the normal run.

## Compatibility adjustments

- Tests use Pebble's implemented shell grammar: simple commands, assignments,
  quoting, parameter/default expansion, arithmetic, `if`/`elif`, loops,
  brace/subshell groups, command substitution, pipelines, redirection,
  background jobs, `source`, and dot.
- No shell functions, `case`, `break`/`continue`, here-documents, or `exit`.
- Tests do not create files in `/tmp`. The supplied rootfs reports `/tmp` as
  read-only, so file creation tests use `/dev/null`, existing rootfs files, or
  report an explicit skip for filesystem mutation.
- `source-child.sh` is a read-only fixture for `source` and dot tests.
- Aliases are parse-time expansion; defining one inside a file that has
  already been parsed cannot reliably test interactive alias expansion.

The suite has not been executed in QEMU by the archive builder. Runtime results
from Pebble remain the authoritative compatibility check.
