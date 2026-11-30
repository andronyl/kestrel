# Utilities.
. /test/lib.sh

d=/tmp/utiltest
rm -rf $d
mkdir -p $d && cd $d

printf 'pear\napple\nfig\napple\n' > fruit
check "sort" "apple apple fig pear" "$(echo $(sort fruit))"
check "sort -r -u" "pear fig apple" "$(echo $(sort -ru fruit))"
check "sort -n" "2 10 33" "$(echo $(printf '10\n2\n33\n' | sort -n))"
check "sort -k -t" "b:1 a:2" "$(echo $(printf 'a:2\nb:1\n' | sort -t: -k2))"
check "uniq -c" "2 apple" "$(sort fruit | uniq -c | grep apple | (read n w; echo $n $w))"
check "wc" "4 4 21" "$(wc < fruit | (read l w c; echo $l $w $c))"
check "head -n" "pear apple" "$(echo $(head -n 2 fruit))"
check "tail -n" "fig apple" "$(echo $(tail -n 2 fruit))"
check "tail -n +3" "fig apple" "$(echo $(tail -n +3 fruit))"
check "cut -f -d" "b" "$(echo a:b:c | cut -d: -f2)"
check "cut -c" "bcd" "$(echo abcdef | cut -c2-4)"
check "tr ranges" "HELLO" "$(echo hello | tr a-z A-Z)"
check "tr -d" "hll" "$(echo hello | tr -d eo)"
check "tr -s" "a b" "$(echo 'a    b' | tr -s ' ')"
check "grep" "apple apple" "$(echo $(grep app fruit))"
check "grep -v -c" "2" "$(grep -vc apple fruit)"
check "grep -n" "3:fig" "$(grep -n '^f' fruit)"
check "grep -E alternation" "pear fig" "$(echo $(grep -E '^(pear|fig)$' fruit))"
check "grep -i" "pear" "$(echo PEAR | grep -i pear | tr A-Z a-z)"
check "grep -x" "fig" "$(grep -x 'f.g' fruit)"
check "grep status when nothing matches" "1" "$(grep -q zzz fruit; echo $?)"
check "printf" "  7|ab|0x1f|3.50" "$(printf '%3d|%s|%#x|%.2f' 7 ab 31 3.5)"
check "printf reuses the format" "a-b-c-" "$(printf '%s-' a b c)"
check "printf %b" "x
y" "$(printf '%b' 'x\ny')"
check "echo escapes" "a	b" "$(echo 'a\tb')"
check "basename" "c" "$(basename /a/b/c)"
check "basename suffix" "file" "$(basename /x/file.txt .txt)"
check "dirname" "/a/b" "$(dirname /a/b/c)"
check "dirname of a bare name" "." "$(dirname file)"

mkdir -p a/b/c
check "mkdir -p" "yes" "$([ -d a/b/c ] && echo yes)"
echo data > a/b/c/f
cp -R a copy
check "cp -R" "data" "$(cat copy/b/c/f)"
mv copy moved
check "mv" "no yes" "$([ -e copy ] && echo yes || echo no) $([ -e moved/b/c/f ] && echo yes)"
ln -s moved/b/c/f link
check "ln -s" "data" "$(cat link)"
check "ls -d" "a" "$(ls -d a)"
check "ls sorts" "a fruit link moved" "$(echo $(ls))"
check "ls -a shows dot entries" ". .. a" "$(mkdir e; touch e/a; echo $(ls -a e))"
touch perms
chmod 640 perms
check "chmod numeric" "-rw-r-----" "$(ls -l perms | cut -c1-10)"
chmod u+x,o+r perms
check "chmod symbolic" "-rwxr--r--" "$(ls -l perms | cut -c1-10)"
check "ls -l symlink" "link -> moved/b/c/f" "$(ls -l link | (read a b c d e f g h i j k; echo $i $j $k))"
rm -r a moved
check "rm -r" "no" "$([ -e a ] && echo yes || echo no)"
check "rmdir" "0" "$(mkdir x; rmdir x; echo $?)"
check "touch creates" "yes" "$(touch new; [ -f new ] && echo yes)"
check "test -nt" "yes" "$(sleep 1; touch newer; [ newer -nt new ] && echo yes)"
check "date format" "1" "$(date '+%Y-%m-%d' | grep -c '^20[0-9][0-9]-[01][0-9]-[0-3][0-9]$')"
check "env -i" "" "$(env -i sh -c 'echo $HOME')"
check "uname" "Kestrel" "$(uname)"
check "id" "0" "$(id -u)"
check "kill -l" "TERM" "$(kill -l 143)"
check "true and false" "0 1" "$(true; a=$?; false; echo $a $?)"
check "yes | head" "y y y" "$(echo $(yes | head -n 3))"
check "tee" "hi hi" "$(echo $(echo hi | tee t1; cat t1))"
check "cat -" "x" "$(echo x | cat -)"
check "/bin/[ program" "yes" "$(/bin/[ a = a ] && echo yes)"
check "/bin/test program" "1" "$(/bin/test 1 -gt 2; echo $?)"

# sed
check "sed s///" "hello there" "$(echo hello world | sed 's/world/there/')"
check "sed s///g and &" "[a][b][c]" "$(echo abc | sed 's/./[&]/g')"
check "sed groups" "world hello" "$(echo hello world | sed 's/\(.*\) \(.*\)/\2 \1/')"
check "sed -E" "2-1" "$(echo 1-2 | sed -E 's/([0-9])-([0-9])/\2-\1/')"
check "sed -n p with address" "fig" "$(sed -n 3p fruit)"
check "sed /re/d" "pear fig" "$(echo $(sed '/apple/d' fruit))"
check "sed range" "apple fig" "$(echo $(sed -n '2,3p' fruit))"
check "sed \$" "apple" "$(sed -n '$p' fruit)"
check "sed y" "HELLO" "$(echo hello | sed 'y/ehlo/EHLO/')"
check "sed hold space" "c b a" "$(printf 'a\nb\nc\n' | sed -n '1!G;h;$p' | tr '\n' ' ' | sed 's/ $//')"
check "sed a and i" "<x> y" "$(echo y | sed 'i\
<x>' | tr '\n' ' ' | sed 's/ $//')"
check "sed = and q" "1 pear" "$(sed -n '=;p;q' fruit | tr '\n' ' ' | sed 's/ $//')"
check "sed N and D" "pear apple" "$(sed -n '1{N;p;}' fruit | tr '\n' ' ' | sed 's/ $//')"
check "sed branch loop" "a,b,c" "$(printf 'a\nb\nc\n' | sed ':x;N;$!bx;s/\n/,/g')"

# find and xargs
mkdir -p tree/sub && touch tree/one.c tree/sub/two.c tree/sub/three.h
check "find -name" "tree/one.c tree/sub/two.c" "$(echo $(find tree -name '*.c' | sort))"
check "find -type d" "tree tree/sub" "$(echo $(find tree -type d | sort))"
check "find ! -o" "tree/sub/three.h" "$(find tree -type f ! -name '*.c')"
check "find -exec ;" "one.c" "$(find tree -name one.c -exec basename {} \;)"
check "find -exec +" "3" "$(find tree -type f -exec echo {} + | wc -w | (read n; echo $n))"
check "find -maxdepth" "tree tree/one.c tree/sub" "$(echo $(find tree -maxdepth 1 | sort))"
check "xargs" "a b c" "$(printf 'a\nb\nc\n' | xargs echo)"
check "xargs -n" "a b|c|" "$(printf 'a b c' | xargs -n 2 printf '%s %s|' | sed 's/ |/|/g')"
check "xargs -I" "<a> <b>" "$(printf 'a\nb\n' | xargs -I @ echo '<@>' | tr '\n' ' ' | sed 's/ $//')"

# expr, cmp, stty, ps
check "expr arithmetic" "7" "$(expr 1 + 2 \* 3)"
check "expr comparison" "1" "$(expr abc \< abd)"
check "expr match" "3" "$(expr abcdef : 'abc')"
check "expr substring" "def" "$(expr abcdef : 'abc\(.*\)')"
check "expr null result fails" "1" "$(expr 0 \& 1 >/dev/null; echo $?)"
check "cmp equal" "0" "$(cp fruit f2; cmp fruit f2; echo $?)"
check "cmp different" "1" "$(echo x >> f2; cmp -s fruit f2; echo $?)"
check "ps lists itself" "1" "$(ps -e | grep -c ' ps$')"
check "/proc/self names the reader" "(cut)" "$(cut -d' ' -f2 /proc/self/stat)"

cd /
rm -rf $d
finish
