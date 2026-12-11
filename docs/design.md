# Span model

Arena-based callers often need to diagnose fragmented capacity and reproduce
the lifetime pattern behind it. Arenasift uses one aligned backing allocation
and keeps bookkeeping outside that backing store. An address-ordered list
partitions the complete arena into adjacent live or free spans. A size-binned
free list selects a candidate, then verifies its actual padding, guards and
aligned fit. Allocation splits a tail, and deallocation coalesces both free
neighbors. Descriptor exhaustion can cause the allocator to reserve a whole
span even when the payload occupies only a small part.

The explicit API and diagnostics differ from a process-wide allocator.
Historic dlmalloc describes bin searches and coalescing. Jemalloc documents
size classes and arena controls. Mimalloc shows how per-page sharding supports
general concurrent allocation. Arenasift uses one serialized arena and avoids
concurrent free lists and thread caches.
[Doug Lea](https://gee.cs.oswego.edu/dl/html/malloc.html),
[jemalloc](https://jemalloc.net/jemalloc.3.html),
[mimalloc research](https://www.microsoft.com/en-us/research/publication/mimalloc-free-list-sharding-in-action/)

The POSIX backing allocation is 4,096-byte aligned. Computed offsets determine
the payload alignment. The allocator never subtracts or relationally compares
an external C pointer against an arena pointer. It classifies representable
addresses through integer range checks and an exact-start table. All internal
reads and writes then use the real arena base and validated offsets. The
supported platforms provide flat numerical addresses and `uintptr_t`.
[POSIX allocation contract](https://man7.org/linux/man-pages/man3/posix_memalign.3.html),
[WG14 alignment discussion](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n2293.htm),
[WG14 pointer semantics discussion](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n2222.htm)

Both canaries are within their live span and are outside its requested bytes.
In-place resize moves the suffix guard. It can also take part or all of an
adjacent free span. A moving resize allocates the replacement before releasing
the old span. Only successful public operations contribute to the recorded peak
requested bytes. New bytes and newly allocated bytes have unspecified contents.

Metadata validation checks a redundant geometry stamp before indexing either
allocated table. It also checks exact coverage, no adjacent free spans, link
symmetry, exactly one bin per free span, complete descriptor membership,
bidirectional agreement with the exact-start offset map, and counter totals.
Allocation scans bounded candidates. Neighbor-based merge uses constant work.
Full validation walks records and the numerical start table.

Internal overhead is all reserved live bytes minus requested live bytes.
It includes guards, rounding and unused padding. External fragmentation in
the CLI is one minus the share of free bytes in the largest free span, or zero
with no free space. Raw capacity is distinct from bytes available to an aligned
request. Metadata bytes measure the library's explicit out-of-band allocations.
