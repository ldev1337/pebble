# demo.sh -- shows shell scripting: functions of the shell are loops, tests, $(), $(( ))
n=0
for p in /os/prog/*; do n=$((n+1)); done
echo "programs installed: $n"
i=1
while test $i -le 5; do
  echo "square of $i = $((i*i))"
  i=$((i+1))
done
if test -f /etc/motd; then echo "motd has $(cat /etc/motd | wc) (lines words bytes)"; else echo "no motd"; fi
