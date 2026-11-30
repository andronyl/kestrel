# zsh, the ported shell (skipped if it is not installed).
. /test/lib.sh

if [ ! -x /bin/zsh ]; then
	echo "ok 1 - zsh is not installed; skipped"
	finish
fi

z() {
	zsh -fc "$1" 2>&1
}

check "version" "5.9" "$(z 'echo $ZSH_VERSION')"
check "floating-point arithmetic" "7.5 0.333" "$(z 'echo $((2.5 * 3)) $(printf %.3f $((1.0/3)))')"
check "math functions" "1.4142" "$(z 'zmodload zsh/mathfunc; printf "%.4f" $(( sqrt(2) ))')"
check "arrays are 1-based" "b 3" "$(z 'a=(a b c); echo $a[2] $#a')"
check "associative arrays" "1 2" "$(z 'typeset -A h; h=(x 1 y 2); echo $h[x] $h[y]')"
check "parameter flags" "ABC c,b,a" "$(z 'v=abc; a=(a b c); echo ${(U)v} ${(j:,:)${(Oa)a}}')"
check "brace ranges" "1 2 3 a b" "$(z 'echo {1..3} {a,b}')"
check "glob qualifiers" "group passwd" "$(z 'cd /etc; echo (gr|pa)*(.)')"
check "recursive glob" "1" "$(z 'mkdir -p /tmp/zg/a/b; touch /tmp/zg/a/b/f.x; print -l /tmp/zg/**/*.x | wc -l; rm -r /tmp/zg' | tr -d ' ')"
check "extended glob" "b.c" "$(z 'setopt extendedglob; cd /tmp; mkdir zx; cd zx; touch a.h b.c; echo ^*.h; cd ..; rm -r zx')"
check "functions and local" "inner outer" "$(z 'v=outer; f() { local v=inner; echo $v; }; f; echo $v' | tr '\n' ' ' | sed 's/ $//')"
check "here-string" "olleh" "$(z 'rev() { read x; echo ${(j::)${(Oa)${(s::)x}}}; }; rev <<< hello')"
check "process substitution" "3" "$(z 'wc -l < <(print -l a b c)' | tr -d ' ')"
check "job control in scripts" "done" "$(z 'sleep 0.2 & wait; echo done')"
check "zmodload" "yes" "$(z 'zmodload zsh/datetime && (( EPOCHSECONDS > 1600000000 )) && echo yes')"
check "autoloaded functions" "/usr/share/zsh/5.9/functions" "$(z 'echo ${fpath[(r)*5.9*]}')"
check "compinit loads" "yes" "$(z 'autoload -Uz compinit && compinit -u -D && (( $+functions[compdef] )) && echo yes')"

finish
