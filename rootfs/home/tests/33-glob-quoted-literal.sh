# Quoted glob characters remain literal.
P='/home/tests/*.sh'
test "$P" = '/home/tests/*.sh' && echo "PASS: quoted glob literal"
