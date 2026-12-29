#!/bin/sh
set -eu

cli="$1"

if [ ! -e /dev/full ]; then
    echo "SKIP: /dev/full is not available"
    exit 0
fi

tmpdir=$(mktemp -d)
trap 'rm -rf "$tmpdir"' EXIT

printf 'print(1);\n' > "$tmpdir/input.beize"

if "$cli" "$tmpdir/input.beize" > /dev/full 2> "$tmpdir/stderr"; then
    echo "FAIL: CLI returned success when disassembly output could not be written" >&2
    exit 1
fi

if [ ! -s "$tmpdir/stderr" ]; then
    echo "FAIL: CLI did not report the output write failure on stderr" >&2
    exit 1
fi

exit 0
