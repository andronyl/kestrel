# The shell language.
. /test/lib.sh

# Quoting
check "single quotes are literal" '$HOME *' "$(echo '$HOME *')"
check "double quotes expand" "x=1" "$(x=1; echo "x=$x")"
check "backslash escapes" 'a$b' "$(echo a\$b)"
check "quotes inside words" "abcdef" "$(echo ab"cd"'ef')"
check "empty quoted argument is kept" "2" "$(set -- a ""; echo $#)"

# Parameters
set -- one "two three" four
check "\$#" "3" "$#"
check "\"\$@\" keeps words" "one|two three|four|" "$(for a in "$@"; do printf '%s|' "$a"; done)"
check "\$* joins with IFS" "one-two three-four" "$(IFS=-; echo "$*")"
check "unquoted \$@ splits" "4" "$(count() { echo $#; }; count $@)"
check "\"\$@\" with no parameters is nothing" "0" "$(set --; count() { echo $#; }; count "$@")"
check "shift" "two three" "$(shift; echo "$1")"
check "\${#var}" "5" "$(v=hello; echo ${#v})"
check "\${var:-default}" "dflt" "$(unset v; echo ${v:-dflt})"
check "\${var:=default} assigns" "set set" "$(unset v; echo ${v:=set} $v)"
check "\${var:+alt}" "alt" "$(v=x; echo ${v:+alt})"
check "\${var%pattern}" "file" "$(v=file.tar.gz; echo ${v%%.*})"
check "\${var%pattern} shortest" "file.tar" "$(v=file.tar.gz; echo ${v%.*})"
check "\${var#pattern}" "tar.gz" "$(v=file.tar.gz; echo ${v#*.})"
check "\${var##pattern}" "c" "$(v=a/b/c; echo ${v##*/})"
check "\${var:?} fails" "1" "$(sh -c 'unset v; : ${v:?missing}' 2>/dev/null; echo $?)"
check "\$? after false" "1" "$(false; echo $?)"
check "\$\$ is the shell's pid" "yes" "$(sh -c 'test $$ -gt 1 && echo yes')"

# Field splitting
check "IFS splitting" "a b c" "$(v='a:b:c'; IFS=:; set -- $v; echo $1 $2 $3)"
check "empty fields with non-space IFS" "3" "$(v='a::b'; IFS=:; set -- $v; echo $#)"
check "leading whitespace is not a field" "2" "$(v='  a  b  '; set -- $v; echo $#)"

# Arithmetic
check "arithmetic precedence" "14" "$((2 + 3 * 4))"
check "arithmetic with variables" "42" "$(x=6; echo $((x * 7)))"
check "arithmetic assignment" "5 5" "$(x=2; echo $((x += 3)) $x)"
check "comparison and logic" "1 0 1" "$((3 > 2)) $((1 && 0)) $((0 || 2))"
check "ternary" "yes" "$( [ $((5 > 3 ? 1 : 0)) = 1 ] && echo yes)"
check "division and modulo" "3 1 -3" "$((10 / 3)) $((10 % 3)) $((-10 / 3))"
check "hex and octal" "255 8" "$((0xff)) $((010))"
check "shift and bitwise" "16 6 3" "$((1 << 4)) $((7 & 14)) $((1 | 2))"

# Command substitution
check "nested command substitution" "inner" "$(echo $(echo inner))"
check "backquotes" "bq" "$(echo `echo bq`)"
check "trailing newlines stripped" "x" "$(printf 'x\n\n\n')"
check "substitution inside quotes keeps spaces" "a  b" "$(echo "$(echo 'a  b')")"

# Globbing
mkdir -p /tmp/globtest && cd /tmp/globtest && touch a.c b.c c.h .hidden
check "star glob, sorted" "a.c b.c" "$(echo *.c)"
check "bracket glob" "a.c c.h" "$(echo [ac].*)"
check "dot files need explicit dot" "c.h" "$(echo *.h)"
check "no match leaves pattern" "*.xyz" "$(echo *.xyz)"
check "quoted glob is literal" "*.c" "$(echo "*.c")"
check "set -f disables globbing" "*.c" "$(set -f; echo *.c)"
cd / && rm -rf /tmp/globtest

# Tilde
check "tilde expands to HOME" "$HOME/x" "$(echo ~/x)"
check "~user uses the password file" "/root" "$(echo ~root)"

# Redirections
f=/tmp/shtest.$$
echo first > $f
echo second >> $f
check "> and >>" "first second" "$(echo $(cat $f))"
check "< input" "first" "$(head -n 1 < $f)"
check "2>&1" "err" "$( (echo err >&2) 2>&1)"
check "fd duplication order" "" "$( (echo err >&2) 2>/dev/null)"
check "here-document with expansion" "x is 1" "$(x=1; cat <<END
x is $x
END
)"
check "quoted here-document is literal" 'x is $x' "$(cat <<'END'
x is $x
END
)"
check "<<- strips tabs" "tabbed" "$(cat <<-END
	tabbed
	END
)"
exec 3>$f
echo via3 >&3
exec 3>&-
check "exec opens and closes descriptors" "via3" "$(cat $f)"
check "noclobber" "1" "$(set -C; (echo x > $f) 2>/dev/null; echo $?)"
check ">| overrides noclobber" "y" "$(set -C; echo y >| $f; cat $f)"
rm -f $f

# Compound commands
check "if/elif/else" "two" "$(x=2; if [ $x = 1 ]; then echo one; elif [ $x = 2 ]; then echo two; else echo other; fi)"
check "while loop" "3" "$(i=0; while [ $i -lt 3 ]; do i=$((i+1)); done; echo $i)"
check "until loop" "3" "$(i=0; until [ $i -ge 3 ]; do i=$((i+1)); done; echo $i)"
check "for over words" "a-b-c-" "$(for x in a b c; do printf '%s-' $x; done)"
check "break and continue" "1 3 " "$(for i in 1 2 3 4; do [ $i = 2 ] && continue; [ $i = 4 ] && break; printf '%s ' $i; done)"
check "break 2" "x" "$(for a in 1 2; do for b in 1 2; do echo x; break 2; done; done)"
check "case with patterns" "c-file" "$(f=x.c; case $f in *.h) echo h;; *.c|*.cc) echo c-file;; *) echo other;; esac)"
check "case falls to *" "other" "$(case zzz in a*) echo a;; *) echo other;; esac)"
check "subshell isolates variables" "1" "$(x=1; (x=2); echo $x)"
check "brace group shares them" "2" "$(x=1; { x=2; }; echo $x)"
check "&& and ||" "ok" "$(false && echo bad || echo ok)"
check "! negates" "0" "$(! false; echo $?)"
check "pipeline status is the last command's" "0" "$(false | true; echo $?)"

# Functions
f() { echo "f got $# args: $*"; return 3; }
check "function call" "f got 2 args: a b" "$(f a b)"
check "function return status" "3" "$(f >/dev/null; echo $?)"
check "positional parameters restored" "one" "$(set -- one; f x y >/dev/null; echo $1)"
fact() { if [ $1 -le 1 ]; then echo 1; else echo $(( $1 * $(fact $(($1 - 1))) )); fi; }
check "recursion" "120" "$(fact 5)"
check "unset -f" "127" "$(g() { :; }; unset -f g; g 2>/dev/null; echo $?)"

# Builtins
check "read splits into variables" "a|b c" "$(echo 'a b c' | { read x y; echo "$x|$y"; })"
check "read -r keeps backslashes" 'a\b' "$(printf '%s\n' 'a\b' | { read -r x; printf '%s' "$x"; })"
check "export reaches children" "exported" "$(export V=exported; sh -c 'echo $V')"
check "plain variables do not" "" "$(V=local; sh -c 'echo $V')"
check "prefix assignment" "tmp" "$(V=tmp sh -c 'echo $V')"
check "eval" "6" "$(eval 'x=$((2*3))'; echo $x)"
check "set -e exits on failure" "1" "$(sh -c 'set -e; false; echo no' ; echo $?)"
check "set -e ignores conditions" "yes" "$(sh -c 'set -e; if false; then :; fi; false || true; echo yes')"
check "set -u" "1" "$(sh -c 'set -u; echo $nope' 2>/dev/null; echo $?)"
check "trap EXIT" "bye" "$(sh -c 'trap "echo bye" EXIT; exit 0')"
check "trap a signal" "caught" "$(sh -c 'trap "echo caught" USR1; kill -USR1 $$; :')"
check "getopts" "a b:val c" "$(sh -c 'r=; while getopts ab:c o; do case $o in b) r="$r b:$OPTARG";; *) r="$r $o";; esac; done; echo $r' sh -a -bval -c)"
check "command -v" "/bin/ls" "$(command -v ls)"
check "type of a builtin" "cd is a shell builtin" "$(type cd)"
check "unknown command status" "127" "$(nosuchcommand 2>/dev/null; echo $?)"
check "non-executable status" "126" "$(/etc/passwd 2>/dev/null; echo $?)"
check "script via #!" "from script" "$(printf '#!/bin/sh\necho from script\n' > /tmp/s.$$; chmod +x /tmp/s.$$; /tmp/s.$$; rm /tmp/s.$$)"
check "script without #! runs in sh" "plain" "$(printf 'echo plain\n' > /tmp/p.$$; chmod +x /tmp/p.$$; /tmp/p.$$; rm /tmp/p.$$)"
check "cd and pwd" "/etc /" "$(cd /etc; a=$(pwd); cd ..; echo $a $(pwd))"
check "cd -" "/etc" "$(cd /etc; cd /; cd - )"
check "umask" "0027" "$(umask 027; umask)"

# Background jobs
check "background job and wait" "done 5" "$( (sleep 0.1; exit 5) & wait $!; echo done $?)"
check "\$! is set" "yes" "$(sleep 0 & [ -n "$!" ] && echo yes; wait)"

finish
