#!/bin/sh
set -eu
binary="$1"

result="$("$binary" replay examples/workload.trace)"
printf '%s\n' "$result" | grep -q 'resize no-space'
printf '%s\n' "$result" | grep -q 'requested=0 reserved=0 free=4096 largest-free=4096'
printf '%s\n' "$result" | grep -q 'free bad-pointer'
result="$(printf 'arena 64 1\nalloc 1 24\nexpect no-space alloc 2 1\n' | "$binary" replay -)"
printf '%s\n' "$result" | grep -q 'alloc no-space'
if printf 'arena 1024 8\nalloc 1 999999999999999999999\n' | "$binary" replay - >/dev/null 2>&1; then
    printf '%s\n' 'unexpected acceptance of overflowing trace value' >&2
    exit 1
fi
if printf 'arena 1024 8\nalloc 1 4\000\n' | "$binary" replay - >/dev/null 2>&1; then
    printf '%s\n' 'unexpected acceptance of NUL in trace' >&2
    exit 1
fi
"$binary" bench 20 34 1 | grep -q 'sample=1 seed=34 ops=20'
