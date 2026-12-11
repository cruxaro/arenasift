#ifndef ARENASIFT_H
#define ARENASIFT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AS_MIN_CAPACITY 64u
#define AS_MAX_CAPACITY (16u * 1024u * 1024u)
#define AS_MAX_RECORDS 4096u
#define AS_QUANTUM 16u
#define AS_MAX_ALIGNMENT 4096u

typedef struct as_arena as_arena;

typedef enum {
    AS_OK = 0,
    AS_BAD_ARGUMENT,
    AS_NO_SPACE,
    AS_BAD_POINTER,
    AS_CORRUPT,
    AS_SHORT_BUFFER
} as_result;

typedef enum {
    AS_ISSUE_NONE = 0,
    AS_ISSUE_SPANS,
    AS_ISSUE_BINS,
    AS_ISSUE_RECORDS,
    AS_ISSUE_START_MAP,
    AS_ISSUE_COUNTERS,
    AS_ISSUE_PREFIX,
    AS_ISSUE_SUFFIX
} as_issue_kind;

typedef struct {
    as_issue_kind kind;
    size_t offset;
    uint64_t ticket;
} as_issue;

typedef struct {
    size_t offset;
    size_t reserved;
    size_t payload_offset;
    size_t requested;
    size_t alignment;
    uint64_t ticket; /* Zero on free spans. */
    int guards_ok;   /* One for valid live guards and for free spans. */
} as_span;

typedef struct {
    size_t capacity;
    size_t requested;
    size_t reserved;
    size_t free_bytes;
    size_t largest_free;
    size_t internal_overhead;
    size_t metadata_bytes;  /* Explicit allocations, excluding libc overhead. */
    size_t peak_requested;  /* At successful public operation boundaries. */
    unsigned live_allocations;
    unsigned free_spans;
    unsigned active_records;
    unsigned record_limit;
} as_stats;

/* Output arguments are written only on success, except snapshot's count
 * and check's issue. A live arena requires external serialization. */
as_result as_create(as_arena **out, size_t capacity, unsigned record_limit);
void as_destroy(as_arena *arena);

/* Requested size must be nonzero. Alignment 0 selects AS_QUANTUM. */
as_result as_alloc(as_arena *arena, size_t bytes, size_t alignment, void **out);
/* A null pointer is accepted. On guard failure the allocation remains live. */
as_result as_free(as_arena *arena, void *ptr);
/* Retains original alignment and requested prefix. Zero size frees; a null
 * pointer with nonzero size allocates. On failure ptr and *out are unchanged. */
as_result as_resize(as_arena *arena, void *ptr, size_t bytes, void **out);

/* Check structural invariants and guards. issue may be null. */
as_result as_check(const as_arena *arena, as_issue *issue);
/* Capture counters and address-ordered spans. On AS_SHORT_BUFFER, count
 * contains the required slots and spans remain untouched. Pass spans == NULL
 * and span_capacity == 0 to query count and/or stats without copying spans.
 * Snapshots allow inspection of damaged guards but reject broken metadata. */
as_result as_snapshot(const as_arena *arena, as_stats *stats,
                      as_span *spans, size_t span_capacity, size_t *count);

const char *as_result_name(as_result result);
const char *as_issue_name(as_issue_kind issue);

#ifdef __cplusplus
}
#endif
#endif
