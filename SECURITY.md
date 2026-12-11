# Diagnostic boundaries

Use the explicit API for trusted callers in a single process. Serialize access
to an arena and its exposed payloads. Each returned pointer is valid only for
the live allocation's requested bytes, until it moves, is freed, or the arena
is destroyed. Initialize memory before reading or exposing it. Keep output
variables and inspection buffers in separate live storage.

Invalid-free detection covers representable foreign or interior addresses and
repeated frees before address reuse. A stale pointer can have the same numeric
address as a subsequent allocation. The allocator cannot diagnose the use of
an indeterminate C pointer or repair prior arbitrary memory corruption.

Guard checks detect changes to the 16 bytes on either side of a live requested
payload when those guards are examined. Inline guards do not catch every
out-of-bounds access. A damaged guard preserves the allocation and causes
free or resize to fail. Backing memory and library metadata are distinct
allocations. Manual diagnostics validate the span model and guard regions,
assuming the opaque arena object and underlying allocation pointers are valid.

The replay CLI reads bounded trace input and prints offsets and aggregate
statistics. Its `fill` operation is restricted to the requested extent and
`assert-byte` only checks the prefix the trace initialized. The file interface
verifies the opened descriptor is a regular file and also accepts stdin.

Report suspected security issues privately to the repository owner.
