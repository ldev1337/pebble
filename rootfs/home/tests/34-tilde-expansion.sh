# Leading tilde expansion.
A=~
B=~/docs
test "$A" = /home && test "$B" = /home/docs && echo "PASS: tilde expansion"
