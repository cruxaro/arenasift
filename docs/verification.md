# Verification and benchmark protocol

```sh
make -j1 test
make -j1 sanitize
make -j1 fuzz
build/arenasift bench 10000 34 5
```

The verification suite compares 4,800 bounded operations to a separate byte
ownership oracle for each active payload. It checks nonoverlap, alignment,
payload contents, resize atomicity, and reported totals. Additional cases
exercise two-ended coalescing, capacity and descriptor exhaustion, arithmetic
inputs, guard errors, allocator metadata diagnostics, CLI parsing and replay.
The sanitizer target runs the complete suite with ASan and UBSan. The fuzz
target requires a Clang build with libFuzzer support and limits the run to
2,500 allocator sequences and at most 256 bytes per input.

The CLI benchmark uses a fixed 32 KiB arena, 256 records and 64 workload IDs.
It resets the arena and random seed for each sample, measures mixed allocate,
resize and free operations with a monotonic clock, and validates after timing.
Initialization and the inspection that gathers reported totals are outside the
timed section. There is no explicit warmup. Record compiler, flags, operating
system, CPU, samples, seed, operations and arena/metadata bytes. The reported
arena and metadata sizes describe allocator-owned capacity, separate from
process RSS. The fixture does not establish performance relative to another
allocator.
