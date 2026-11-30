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

cd /
rm -rf $d
finish
