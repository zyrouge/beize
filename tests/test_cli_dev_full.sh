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

if [ ! -e /dev/full ]; then
    echo "SKIP: /dev/full is not available"
    exit 0
fi

tmpdir=$(mktemp -d)
trap 'rm -rf "$tmpdir"' EXIT

printf 'print(1);\n' > "$tmpdir/input.beize"

status=0
if "$cli" "$tmpdir/input.beize" > /dev/full 2> "$tmpdir/stderr"; then
    status=0
else
    status=$?
fi

if [ "$status" -ne 1 ]; then
    echo "FAIL: expected exit status 1 for /dev/full, got $status" >&2
    exit 1
fi

diagnostic=$(cat "$tmpdir/stderr")
expected="error: failed to write output"
if [ "$diagnostic" != "$expected" ]; then
    echo "FAIL: expected stderr '$expected', got '$diagnostic'" >&2
    exit 1
fi

exit 0
