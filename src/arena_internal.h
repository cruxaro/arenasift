#ifndef ARENA_INTERNAL_H
#define ARENA_INTERNAL_H

#include "arenasift.h"

#define AS_GUARD 16u
#define AS_BINS 21u

typedef enum { UNUSED, AVAILABLE, LIVE } state;

typedef struct {
    size_t offset;
    size_t length;
    size_t payload;
    size_t request;
    size_t alignment;
    uint64_t ticket;
    uint16_t prev;
    uint16_t next;
    uint16_t link_prev;
    uint16_t link_next;
    state kind;
} region;

struct as_arena {
    unsigned char *data;
    region *regions;
    uint16_t *starts;
    size_t capacity;
    size_t requested;
    size_t peak;
    uint64_t serial;
    uint64_t dimension_stamp;
    uint16_t limit;
    uint16_t unused;
    uint16_t bins[AS_BINS];
};

unsigned as_bin_for(size_t length);
int as_dimensions_valid(const as_arena *a);
int as_valid_region(const as_arena *a, const region *r);
as_issue_kind as_guard_issue(const as_arena *a, const region *r);

#endif
