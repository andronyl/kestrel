# Helpers for shell-level tests, in TAP style like the C tests.
n=0
failed=0

# check DESCRIPTION EXPECTED ACTUAL
check() {
	n=$((n + 1))
	if [ "$2" = "$3" ]; then
		echo "ok $n - $1"
	else
		echo "not ok $n - $1"
		echo "#   expected: [$2]"
		echo "#   got:      [$3]"
		failed=$((failed + 1))
	fi
}

# check_status DESCRIPTION EXPECTED_STATUS command...
check_status() {
	desc=$1 want=$2
	shift 2
	"$@" >/dev/null 2>&1
	check "$desc" "$want" "$?"
}

finish() {
	[ "$failed" -eq 0 ]
	exit $?
}
