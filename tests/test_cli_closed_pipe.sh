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

i=0
while [ "$i" -lt 10000 ]; do
    printf 'print("a");\n'
    i=$((i + 1))
done > "$tmpdir/input.beize"

mkfifo "$tmpdir/output.fifo"

"$cli" "$tmpdir/input.beize" > "$tmpdir/output.fifo" 2> "$tmpdir/stderr" &
cli_pid=$!
head -c 1 < "$tmpdir/output.fifo" > "$tmpdir/first_byte" &
head_pid=$!

wait "$head_pid" || true
status=0
if wait "$cli_pid"; then
    status=0
else
    status=$?
fi

if [ "$status" -ne 141 ]; then
    echo "FAIL: expected SIGPIPE wait status 141, got $status" >&2
    exit 1
fi

size=$(wc -c < "$tmpdir/stderr")
if [ "$size" -ne 0 ]; then
    echo "FAIL: expected empty stderr on closed pipe, got $size bytes" >&2
    exit 1
fi

exit 0
