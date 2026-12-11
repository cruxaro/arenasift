# Release notes

## 0.1.0

- Add a bounded native arena with segregated free spans, explicit alignment,
  coalescing and failure-atomic resize.
- Validate span metadata and live canaries, and expose fragmentation and
  allocation tracking.
- Add deterministic workload replay and an allocation benchmark CLI.
