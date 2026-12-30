#!/bin/sh
set -eu

if [ "$#" -lt 1 ]; then
    echo "FAIL: expected path to beize_cli" >&2
    exit 1
fi

cli="$1"

if [ ! -f "$cli" ] || [ ! -x "$cli" ]; then
    echo "FAIL: CLI is missing or not executable: $cli" >&2
    exit 1
fi

tmpdir=$(mktemp -d)
trap 'rm -rf "$tmpdir"' EXIT

cat > "$tmpdir/basic.beize" <<'EOF'
s := "a\0b";
print(s);
print(1 + "x");
EOF

status=0
if "$cli" --run "$tmpdir/basic.beize" > "$tmpdir/actual" 2> "$tmpdir/stderr"; then
    status=0
else
    status=$?
fi
if [ "$status" -ne 0 ]; then
    echo "FAIL: expected exit status 0 for --run, got $status" >&2
    exit 1
fi
if [ -s "$tmpdir/stderr" ]; then
    echo "FAIL: expected empty stderr for --run" >&2
    exit 1
fi
printf 'a\000b\n1x\n' > "$tmpdir/expected"
if ! cmp -s "$tmpdir/actual" "$tmpdir/expected"; then
    echo "FAIL: --run stdout did not match expected bytes" >&2
    exit 1
fi

printf 'x := ;\n' > "$tmpdir/compile_error.beize"
status=0
if "$cli" --run "$tmpdir/compile_error.beize" > "$tmpdir/compile.out" 2> "$tmpdir/compile.err"; then
    status=0
else
    status=$?
fi
if [ "$status" -ne 1 ]; then
    echo "FAIL: expected exit status 1 for compile error, got $status" >&2
    exit 1
fi
if [ -s "$tmpdir/compile.out" ]; then
    echo "FAIL: expected empty stdout for compile error" >&2
    exit 1
fi
if [ ! -s "$tmpdir/compile.err" ]; then
    echo "FAIL: expected compile error diagnostic on stderr" >&2
    exit 1
fi

printf 'print(1);\n"x" - 1;\n' > "$tmpdir/runtime_error.beize"
status=0
if "$cli" --run "$tmpdir/runtime_error.beize" > "$tmpdir/runtime.out" 2> "$tmpdir/runtime.err"; then
    status=0
else
    status=$?
fi
if [ "$status" -ne 1 ]; then
    echo "FAIL: expected exit status 1 for runtime error, got $status" >&2
    exit 1
fi
printf '1\n' > "$tmpdir/runtime.expected_out"
if ! cmp -s "$tmpdir/runtime.out" "$tmpdir/runtime.expected_out"; then
    echo "FAIL: runtime error stdout did not match expected bytes" >&2
    exit 1
fi
printf 'error: line 2: operands must be numbers\n' > "$tmpdir/runtime.expected_err"
if ! cmp -s "$tmpdir/runtime.err" "$tmpdir/runtime.expected_err"; then
    echo "FAIL: runtime error stderr did not match expected bytes" >&2
    exit 1
fi

printf 'print(1);\n' > "$tmpdir/default.beize"
status=0
if "$cli" "$tmpdir/default.beize" > "$tmpdir/default.out" 2> "$tmpdir/default.err"; then
    status=0
else
    status=$?
fi
if [ "$status" -ne 0 ]; then
    echo "FAIL: expected default disassembly exit status 0, got $status" >&2
    exit 1
fi
if [ ! -s "$tmpdir/default.out" ]; then
    echo "FAIL: expected disassembly output by default" >&2
    exit 1
fi
if [ -s "$tmpdir/default.err" ]; then
    echo "FAIL: expected empty stderr for default disassembly" >&2
    exit 1
fi
if ! grep -q 'OP_PRINT' "$tmpdir/default.out"; then
    echo "FAIL: default disassembly did not contain OP_PRINT" >&2
    exit 1
fi

if [ -e /dev/full ]; then
    status=0
    if "$cli" --run "$tmpdir/basic.beize" > /dev/full 2> "$tmpdir/full.err"; then
        status=0
    else
        status=$?
    fi
    if [ "$status" -ne 1 ]; then
        echo "FAIL: expected exit status 1 for --run /dev/full, got $status" >&2
        exit 1
    fi
    printf 'error: failed to write output\n' > "$tmpdir/full.expected"
    if ! cmp -s "$tmpdir/full.err" "$tmpdir/full.expected"; then
        echo "FAIL: --run /dev/full stderr did not match expected bytes" >&2
        exit 1
    fi
fi

exit 0
