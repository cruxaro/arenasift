# Engineering discussion

- Why segregated bins? The allocator skips known-small spans, then checks real
  alignment and guard costs for the remaining candidates. An address-order
  list makes both-neighbor coalescence straightforward.
- Why an exact-start table? Looking up an integer offset avoids deriving a
  metadata pointer from an untrusted address. It costs two bytes per 16-byte
  quantum plus separate span records.
- What is failure-atomic resize? Only successful moves release the original
  block. In-place growth checks all of its space requirements before changing
  the span partition. Resize preserves a byte prefix and the alignment.
- Why expose two fragmentation metrics? A large total free byte count can be
  divided among several small ranges. Guards, alignment gaps and descriptor
  limits can also make reserved bytes exceed requested bytes.
- What does a canary prove? A mismatch proves that guard bytes changed. It
  cannot identify which write changed them or catch writes that skip them,
  and address reuse limits stale-pointer diagnosis.
- What did review catch? In-range changes to the arena dimensions could send
  validation beyond the allocated tables. A redundant geometry stamp catches
  that inconsistency first. Replay now tracks initialized bytes separately and
  uses a distinct exit status for its work budget.
- What changes at larger scale? Sparse address maps or tree indexes would
  reduce out-of-band cost. Per-thread caches or arenas would require a different
  synchronization and retention model. A comparison would require equivalent
  workloads and independently measured memory.
