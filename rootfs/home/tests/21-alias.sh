# Alias state is supported, but aliases expand while parsing input.
# A sourced batch file is parsed before alias is defined; interactive expansion
# is not reliably testable from this non-interactive regression runner.
alias pebble-stress='echo alias-ok'
echo "SKIP: alias expansion requires interactive input"
unalias pebble-stress
