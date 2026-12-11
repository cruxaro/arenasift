#define _POSIX_C_SOURCE 200809L

#include "arena_internal.h"

#include <stdlib.h>
#include <string.h>

_Static_assert(AS_QUANTUM % _Alignof(max_align_t) == 0,
               "Arenasift needs fundamental alignments compatible with 16 bytes");
_Static_assert(AS_MAX_RECORDS < UINT16_MAX, "descriptor index overflow");

static size_t round_up(size_t value, size_t unit) {
    return (value + unit - 1u) & ~(unit - 1u);
}

unsigned as_bin_for(size_t length) {
    size_t units = length / AS_QUANTUM;
    unsigned bin = 0;
    while (units > 1u) {
        units >>= 1u;
        ++bin;
    }
    return bin;
}

static int valid_alignment(size_t alignment) {
    return alignment >= AS_QUANTUM && alignment <= AS_MAX_ALIGNMENT &&
           (alignment & (alignment - 1u)) == 0;
}

static uint64_t stamp(const as_arena *a) {
    return (((uint64_t)a->capacity << 16u) | a->limit) ^
           UINT64_C(0x7e13fc25aa2c6d84);
}

int as_dimensions_valid(const as_arena *a) {
    return a->regions != NULL && a->starts != NULL && a->data != NULL &&
           a->capacity >= AS_MIN_CAPACITY && a->capacity <= AS_MAX_CAPACITY &&
           a->capacity % AS_QUANTUM == 0 && a->limit >= 1 &&
           a->limit <= AS_MAX_RECORDS && a->dimension_stamp == stamp(a);
}

int as_valid_region(const as_arena *a, const region *r) {
    if (r->offset > a->capacity || r->offset % AS_QUANTUM ||
        r->length == 0 || r->length % AS_QUANTUM ||
        r->length > a->capacity - r->offset) {
        return 0;
    }
    if (r->kind == AVAILABLE) {
        return r->payload == 0 && r->request == 0 && r->alignment == 0 &&
               r->ticket == 0;
    }
    if (r->kind != LIVE || !valid_alignment(r->alignment) || r->request == 0 ||
        r->ticket == 0 || r->ticket > a->serial || r->payload % r->alignment) {
        return 0;
    }
    size_t end = r->offset + r->length;
    return r->payload >= r->offset + AS_GUARD && r->payload <= end &&
           r->request <= end - r->payload &&
           AS_GUARD <= end - r->payload - r->request;
}

static uint64_t scramble(uint64_t value) {
    value ^= value >> 30u;
    value *= UINT64_C(0xbf58476d1ce4e5b9);
    value ^= value >> 27u;
    value *= UINT64_C(0x94d049bb133111eb);
    return value ^ (value >> 31u);
}

static void marker(const region *r, uint64_t salt, unsigned char out[AS_GUARD]) {
    uint64_t start = scramble(r->ticket ^ (uint64_t)r->payload ^ salt);
    uint64_t end = scramble(start ^ (uint64_t)r->request ^ UINT64_C(0x24fedc7657782910));
    memcpy(out, &start, sizeof start);
    memcpy(out + sizeof start, &end, sizeof end);
}

as_issue_kind as_guard_issue(const as_arena *a, const region *r) {
    unsigned char wanted[AS_GUARD];
    marker(r, UINT64_C(0xeb81972ed36a68f5), wanted);
    if (memcmp(a->data + r->payload - AS_GUARD, wanted, AS_GUARD) != 0) {
        return AS_ISSUE_PREFIX;
    }
    marker(r, UINT64_C(0x26f429faa39b936d), wanted);
    if (memcmp(a->data + r->payload + r->request, wanted, AS_GUARD) != 0) {
        return AS_ISSUE_SUFFIX;
    }
    return AS_ISSUE_NONE;
}

static void write_guards(as_arena *a, const region *r) {
    marker(r, UINT64_C(0xeb81972ed36a68f5), a->data + r->payload - AS_GUARD);
    marker(r, UINT64_C(0x26f429faa39b936d), a->data + r->payload + r->request);
}

static void put_bin(as_arena *a, uint16_t id) {
    region *r = &a->regions[id];
    unsigned bin = as_bin_for(r->length);
    r->link_prev = 0;
    r->link_next = a->bins[bin];
    if (r->link_next != 0) {
        a->regions[r->link_next].link_prev = id;
    }
    a->bins[bin] = id;
}

static void take_bin(as_arena *a, uint16_t id) {
    region *r = &a->regions[id];
    if (r->link_prev != 0) {
        a->regions[r->link_prev].link_next = r->link_next;
    } else {
        a->bins[as_bin_for(r->length)] = r->link_next;
    }
    if (r->link_next != 0) {
        a->regions[r->link_next].link_prev = r->link_prev;
    }
    r->link_prev = r->link_next = 0;
}

static void discard_record(as_arena *a, uint16_t id) {
    region *r = &a->regions[id];
    region *prev = &a->regions[r->prev];
    prev->next = r->next;
    if (r->next != 0) {
        a->regions[r->next].prev = r->prev;
    }
    *r = (region){.link_next = a->unused};
    a->unused = id;
}

static void split_tail(as_arena *a, uint16_t id, size_t end) {
    region *r = &a->regions[id];
    size_t old_end = r->offset + r->length;
    if (old_end == end) {
        return;
    }
    if (r->next != 0 && a->regions[r->next].kind == AVAILABLE) {
        uint16_t right_id = r->next;
        region *right = &a->regions[right_id];
        take_bin(a, right_id);
        right->offset = end;
        right->length += old_end - end;
        put_bin(a, right_id);
    } else if (a->unused != 0) {
        uint16_t tail = a->unused;
        a->unused = a->regions[tail].link_next;
        a->regions[tail] = (region){.offset = end, .length = old_end - end,
                                   .prev = id, .next = r->next, .kind = AVAILABLE};
        if (r->next != 0) {
            a->regions[r->next].prev = tail;
        }
        r->next = tail;
        put_bin(a, tail);
    } else {
        return;
    }
    r->length = end - r->offset;
}

as_result as_create(as_arena **out, size_t capacity, unsigned record_limit) {
    if (out == NULL || capacity < AS_MIN_CAPACITY || capacity > AS_MAX_CAPACITY ||
        capacity % AS_QUANTUM || record_limit < 1 || record_limit > AS_MAX_RECORDS) {
        return AS_BAD_ARGUMENT;
    }
    as_arena *a = calloc(1, sizeof *a);
    if (a == NULL) {
        return AS_NO_SPACE;
    }
    a->regions = calloc((size_t)record_limit + 1u, sizeof *a->regions);
    a->starts = calloc(capacity / AS_QUANTUM, sizeof *a->starts);
    void *memory = NULL;
    if (a->regions == NULL || a->starts == NULL ||
        posix_memalign(&memory, AS_MAX_ALIGNMENT, capacity) != 0) {
        as_destroy(a);
        return AS_NO_SPACE;
    }
    a->data = memory;
    a->capacity = capacity;
    a->limit = (uint16_t)record_limit;
    a->dimension_stamp = stamp(a);
    a->regions[1] = (region){.length = capacity, .kind = AVAILABLE};
    put_bin(a, 1);
    if (record_limit > 1) {
        a->unused = 2;
        for (unsigned i = 2; i < record_limit; ++i) {
            a->regions[i].link_next = (uint16_t)(i + 1u);
        }
    }
    *out = a;
    return AS_OK;
}

void as_destroy(as_arena *a) {
    if (a != NULL) {
        free(a->data);
        free(a->starts);
        free(a->regions);
        free(a);
    }
}

static int fit(size_t payload, size_t bytes, size_t bound, size_t *end) {
    if (payload > bound || bytes > bound - payload ||
        AS_GUARD > bound - payload - bytes) {
        return 0;
    }
    *end = round_up(payload + bytes + AS_GUARD, AS_QUANTUM);
    return 1;
}

static void note_peak(as_arena *a) {
    if (a->requested > a->peak) {
        a->peak = a->requested;
    }
}

static as_result reserve(as_arena *a, size_t bytes, size_t alignment, uint16_t *out) {
    if (bytes > a->capacity - 2u * AS_GUARD || a->serial == UINT64_MAX) {
        return AS_NO_SPACE;
    }
    unsigned walked = 0;
    for (unsigned bin = as_bin_for(bytes + 2u * AS_GUARD); bin < AS_BINS; ++bin) {
        for (uint16_t id = a->bins[bin]; id != 0; id = a->regions[id].link_next) {
            if (id > a->limit || ++walked > a->limit) {
                return AS_CORRUPT;
            }
            region *r = &a->regions[id];
            if (r->kind != AVAILABLE || !as_valid_region(a, r)) {
                return AS_CORRUPT;
            }
            size_t payload = round_up(r->offset + AS_GUARD, alignment);
            size_t end;
            if (!fit(payload, bytes, r->offset + r->length, &end)) {
                continue;
            }
            take_bin(a, id);
            r->kind = LIVE;
            r->payload = payload;
            r->request = bytes;
            r->alignment = alignment;
            r->ticket = ++a->serial;
            split_tail(a, id, end);
            a->starts[payload / AS_QUANTUM] = id;
            a->requested += bytes;
            write_guards(a, r);
            *out = id;
            return AS_OK;
        }
    }
    return AS_NO_SPACE;
}

as_result as_alloc(as_arena *a, size_t bytes, size_t alignment, void **out) {
    if (alignment == 0) {
        alignment = AS_QUANTUM;
    }
    if (a == NULL || out == NULL || bytes == 0 || !valid_alignment(alignment)) {
        return AS_BAD_ARGUMENT;
    }
    if (!as_dimensions_valid(a)) {
        return AS_CORRUPT;
    }
    uint16_t id;
    as_result result = reserve(a, bytes, alignment, &id);
    if (result == AS_OK) {
        note_peak(a);
        *out = a->data + a->regions[id].payload;
    }
    return result;
}

static as_result identify(const as_arena *a, const void *ptr, uint16_t *out) {
    uintptr_t address = (uintptr_t)ptr;
    uintptr_t base = (uintptr_t)a->data;
    if (address < base || address - base >= a->capacity) {
        return AS_BAD_POINTER;
    }
    size_t offset = (size_t)(address - base);
    if (offset % AS_QUANTUM) {
        return AS_BAD_POINTER;
    }
    uint16_t id = a->starts[offset / AS_QUANTUM];
    if (id == 0) {
        return AS_BAD_POINTER;
    }
    if (id > a->limit) {
        return AS_CORRUPT;
    }
    const region *r = &a->regions[id];
    if (r->kind != LIVE || !as_valid_region(a, r) || r->payload != offset ||
        as_guard_issue(a, r) != AS_ISSUE_NONE) {
        return AS_CORRUPT;
    }
    *out = id;
    return AS_OK;
}

static void release(as_arena *a, uint16_t id) {
    region *r = &a->regions[id];
    a->starts[r->payload / AS_QUANTUM] = 0;
    a->requested -= r->request;
    r->kind = AVAILABLE;
    r->payload = r->request = r->alignment = 0;
    r->ticket = 0;
    if (r->prev != 0 && a->regions[r->prev].kind == AVAILABLE) {
        uint16_t previous = r->prev;
        take_bin(a, previous);
        a->regions[previous].length += r->length;
        discard_record(a, id);
        id = previous;
        r = &a->regions[id];
    }
    if (r->next != 0 && a->regions[r->next].kind == AVAILABLE) {
        uint16_t next = r->next;
        take_bin(a, next);
        r->length += a->regions[next].length;
        discard_record(a, next);
    }
    put_bin(a, id);
}

as_result as_free(as_arena *a, void *ptr) {
    if (a == NULL) {
        return AS_BAD_ARGUMENT;
    }
    if (!as_dimensions_valid(a)) {
        return AS_CORRUPT;
    }
    if (ptr == NULL) {
        return AS_OK;
    }
    uint16_t id;
    as_result status = identify(a, ptr, &id);
    if (status == AS_OK) {
        release(a, id);
    }
    return status;
}

static int extend(as_arena *a, uint16_t id, size_t end) {
    region *r = &a->regions[id];
    size_t old_end = r->offset + r->length;
    if (end <= old_end) {
        split_tail(a, id, end);
        return 1;
    }
    if (r->next == 0 || a->regions[r->next].kind != AVAILABLE ||
        a->regions[r->next].length < end - old_end) {
        return 0;
    }
    uint16_t next = r->next;
    region *right = &a->regions[next];
    take_bin(a, next);
    size_t take = end - old_end;
    r->length += take;
    if (right->length == take) {
        discard_record(a, next);
    } else {
        right->offset += take;
        right->length -= take;
        put_bin(a, next);
    }
    return 1;
}

as_result as_resize(as_arena *a, void *ptr, size_t bytes, void **out) {
    if (a == NULL || out == NULL) {
        return AS_BAD_ARGUMENT;
    }
    if (!as_dimensions_valid(a)) {
        return AS_CORRUPT;
    }
    if (ptr == NULL && bytes != 0) {
        return as_alloc(a, bytes, 0, out);
    }
    if (bytes == 0) {
        as_result status = as_free(a, ptr);
        if (status == AS_OK) {
            *out = NULL;
        }
        return status;
    }
    uint16_t id;
    as_result status = identify(a, ptr, &id);
    if (status != AS_OK) {
        return status;
    }
    region *r = &a->regions[id];
    size_t end;
    if (fit(r->payload, bytes, a->capacity, &end) && extend(a, id, end)) {
        a->requested -= r->request;
        a->requested += bytes;
        r->request = bytes;
        write_guards(a, r);
        note_peak(a);
        *out = a->data + r->payload;
        return AS_OK;
    }
    uint16_t target;
    status = reserve(a, bytes, r->alignment, &target);
    if (status != AS_OK) {
        return status;
    }
    unsigned char *moved = a->data + a->regions[target].payload;
    size_t keep = bytes < r->request ? bytes : r->request;
    memcpy(moved, a->data + r->payload, keep);
    release(a, id);
    note_peak(a);
    *out = moved;
    return AS_OK;
}

const char *as_result_name(as_result status) {
    switch (status) {
    case AS_OK: return "ok";
    case AS_BAD_ARGUMENT: return "bad-argument";
    case AS_NO_SPACE: return "no-space";
    case AS_BAD_POINTER: return "bad-pointer";
    case AS_CORRUPT: return "corrupt";
    case AS_SHORT_BUFFER: return "short-buffer";
    }
    return "unknown";
}

const char *as_issue_name(as_issue_kind kind) {
    switch (kind) {
    case AS_ISSUE_NONE: return "none";
    case AS_ISSUE_SPANS: return "span-coverage";
    case AS_ISSUE_BINS: return "free-bins";
    case AS_ISSUE_RECORDS: return "record-coverage";
    case AS_ISSUE_START_MAP: return "start-map";
    case AS_ISSUE_COUNTERS: return "counters";
    case AS_ISSUE_PREFIX: return "prefix-guard";
    case AS_ISSUE_SUFFIX: return "suffix-guard";
    }
    return "unknown";
}
