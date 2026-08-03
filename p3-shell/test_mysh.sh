PASS=0
FAIL=0
MYSH=./mysh

check() {
    local desc="$1"
    local expected="$2"
    local actual="$3"
    if [ "$expected" = "$actual" ]; then
        echo "PASS: $desc"
        PASS=$((PASS + 1))
    else
        echo "FAIL: $desc"
        echo "  expected: $(echo "$expected" | head -5)"
        echo "  actual:   $(echo "$actual" | head -5)"
        FAIL=$((FAIL + 1))
    fi
}

# ------- Basic execution -------

out=$(echo 'echo hello' | $MYSH 2>&1)
check "basic echo" "hello" "$out"

out=$(printf 'echo hello\necho world\n' | $MYSH 2>&1)
check "multiple commands" "hello
world" "$out"

# ------- Built-ins -------

out=$(printf 'pwd\n' | $MYSH 2>&1)
check "pwd" "$(pwd)" "$out"

out=$(printf 'cd /tmp\npwd\n' | $MYSH 2>&1)
check "cd absolute" "/tmp" "$out"

out=$(printf 'cd\npwd\n' | $MYSH 2>&1)
check "cd home" "$HOME" "$out"

out=$(printf 'cd /nonexistent_dir_xyz\n' | $MYSH 2>&1)
check "cd bad dir" "cd: No such file or directory" "$out"

out=$(printf 'cd too many args\n' | $MYSH 2>&1)
check "cd too many args" "cd: too many arguments" "$out"

out=$(printf 'which ls\n' | $MYSH 2>&1)
check "which ls" "/usr/bin/ls" "$out"

out=$(printf 'which cd\n' | $MYSH 2>&1)
check "which builtin fails" "" "$out"

out=$(printf 'which nonexistent_prog_xyz\n' | $MYSH 2>&1)
check "which not found" "" "$out"

# ------- Exit -------

out=$(printf 'echo before\nexit\necho after\n' | $MYSH 2>&1)
check "exit stops execution" "before" "$out"

# ------- Comments -------

out=$(printf '# just a comment\necho visible\n' | $MYSH 2>&1)
check "comment line" "visible" "$out"

out=$(printf 'echo hello # comment\n' | $MYSH 2>&1)
check "inline comment" "hello" "$out"

# ------- Output redirection -------

TMPOUT=/tmp/mysh_test_out_$$
out=$(printf "echo redirected > $TMPOUT\n" | $MYSH 2>&1)
check "output redirection" "redirected" "$(cat $TMPOUT)"
rm -f $TMPOUT

# ------- Input redirection -------

TMPIN=/tmp/mysh_test_in_$$
echo "from_file" > $TMPIN
out=$(printf "cat < $TMPIN\n" | $MYSH 2>&1)
check "input redirection" "from_file" "$out"
rm -f $TMPIN

# ------- Combined redirection -------

TMPIN=/tmp/mysh_test_in_$$
TMPOUT=/tmp/mysh_test_out_$$
echo "data" > $TMPIN
printf "cat < $TMPIN > $TMPOUT\n" | $MYSH 2>&1
check "combined redirection" "data" "$(cat $TMPOUT)"
rm -f $TMPIN $TMPOUT

# Reversed order
TMPIN=/tmp/mysh_test_in_$$
TMPOUT=/tmp/mysh_test_out_$$
echo "data2" > $TMPIN
printf "cat > $TMPOUT < $TMPIN\n" | $MYSH 2>&1
check "combined redirection reversed" "data2" "$(cat $TMPOUT)"
rm -f $TMPIN $TMPOUT

# ------- Pipes -------

out=$(printf 'echo hello world | cat\n' | $MYSH 2>&1)
check "simple pipe" "hello world" "$out"

out=$(printf 'echo foo bar baz | wc -w\n' | $MYSH 2>&1)
check "pipe wc" "3" "$(echo $out)"

out=$(printf 'echo abc | cat | cat | cat\n' | $MYSH 2>&1)
check "multi-pipe" "abc" "$out"

# ------- Wildcards -------

mkdir -p /tmp/mysh_glob_test_$$
touch /tmp/mysh_glob_test_$$/alpha.txt /tmp/mysh_glob_test_$$/beta.txt /tmp/mysh_glob_test_$$/gamma.log
out=$(printf "echo /tmp/mysh_glob_test_$$/*.txt\n" | $MYSH 2>&1)
check "wildcard *.txt" "/tmp/mysh_glob_test_$$/alpha.txt /tmp/mysh_glob_test_$$/beta.txt" "$out"

out=$(printf "echo /tmp/mysh_glob_test_$$/*.nonexist\n" | $MYSH 2>&1)
check "wildcard no match" "/tmp/mysh_glob_test_$$/*.nonexist" "$out"

# Hidden files should not match * at start
touch /tmp/mysh_glob_test_$$/.hidden
out=$(printf "echo /tmp/mysh_glob_test_$$/*\n" | $MYSH 2>&1)
# Should NOT include .hidden
echo "$out" | grep -q '\.hidden'
if [ $? -ne 0 ]; then
    echo "PASS: hidden files excluded from wildcard"
    PASS=$((PASS + 1))
else
    echo "FAIL: hidden files excluded from wildcard"
    FAIL=$((FAIL + 1))
fi
rm -rf /tmp/mysh_glob_test_$$

# ------- Path-based execution -------

out=$(printf '/usr/bin/echo pathbased\n' | $MYSH 2>&1)
check "path-based exec" "pathbased" "$out"

# ------- Syntax errors -------

out=$(printf '< <\necho recovered\n' | $MYSH 2>&1)
check "syntax error recovery" "syntax error
recovered" "$out"

out=$(printf '| echo bad\necho ok\n' | $MYSH 2>&1)
check "pipe syntax error" "syntax error
ok" "$out"

out=$(printf 'echo hello >\necho ok\n' | $MYSH 2>&1)
check "redirect no file" "syntax error
ok" "$out"

# ------- Command not found -------

out=$(printf 'nonexistent_cmd_xyz\n' | $MYSH 2>&1)
check "command not found" "nonexistent_cmd_xyz: command not found" "$out"

# ------- Batch mode from file -------

TMPSCRIPT=/tmp/mysh_test_script_$$
printf 'echo from_file\npwd\n' > $TMPSCRIPT
out=$($MYSH $TMPSCRIPT 2>&1)
expected="from_file
$(pwd)"
check "batch from file" "$expected" "$out"
rm -f $TMPSCRIPT

# ------- Builtin redirection -------

TMPOUT=/tmp/mysh_test_out_$$
printf "pwd > $TMPOUT\n" | $MYSH 2>&1
check "pwd redirection" "$(pwd)" "$(cat $TMPOUT)"
rm -f $TMPOUT

TMPOUT=/tmp/mysh_test_out_$$
printf "which ls > $TMPOUT\n" | $MYSH 2>&1
check "which redirection" "/usr/bin/ls" "$(cat $TMPOUT)"
rm -f $TMPOUT

# ------- Exit in pipeline -------

out=$(printf 'echo before\necho foo | exit\necho after\n' | $MYSH 2>&1)
check "exit in pipeline" "before" "$out"

# ------- Exit status -------

ret=$($MYSH /nonexistent_file_xyz 2>/dev/null; echo $?)
check "exit failure on bad file" "1" "$ret"

ret=$(printf 'echo ok\n' | $MYSH 2>/dev/null >/dev/null; echo $?)
check "exit success normal" "0" "$ret"

# ------- Summary -------

echo ""
echo "============================="
echo "Results: $PASS passed, $FAIL failed"
echo "============================="

if [ $FAIL -gt 0 ]; then
    exit 1
fi
exit 0
