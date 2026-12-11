#include "../src/arena_internal.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static as_arena *new_arena(size_t size, unsigned records) {
    as_arena *a = NULL;
    assert(as_create(&a, size, records) == AS_OK);
    assert(a != NULL);
    return a;
}

static as_stats stats(const as_arena *a) {
    as_stats s;
    assert(as_snapshot(a, &s, NULL, 0, NULL) == AS_OK);
    return s;
}

static void expect_byte(const void *ptr, size_t n, unsigned char byte) {
    const unsigned char *data = ptr;
    for (size_t i = 0; i < n; ++i) {
        assert(data[i] == byte);
    }
}

static void test_resize(void) {
    as_arena *a = new_arena(8192, 32);
    void *p, *blocker;
    assert(as_alloc(a, 160, 256, &p) == AS_OK);
    assert(as_alloc(a, 100, 16, &blocker) == AS_OK);
    assert((uintptr_t)p % 256u == 0);
    memset(p, 55, 160);
    size_t before = stats(a).reserved;
    void *original = p;
    assert(as_resize(a, p, 64, &p) == AS_OK && original == p);
    assert(stats(a).reserved < before);
    assert(as_resize(a, p, 128, &p) == AS_OK && original == p);
    expect_byte(p, 64, 55);
    memset(p, 81, 128);
    assert(as_resize(a, p, 2048, &p) == AS_OK && original != p);
    assert((uintptr_t)p % 256u == 0);
    expect_byte(p, 128, 81);
    assert(as_free(a, original) == AS_BAD_POINTER);
    assert(as_free(a, (unsigned char *)p + 16) == AS_BAD_POINTER);
    int foreign = 0;
    assert(as_free(a, &foreign) == AS_BAD_POINTER);
    assert(as_free(a, NULL) == AS_OK);
    size_t peak = stats(a).peak_requested;
    assert(peak == 2148);
    void *saved = p;
    assert(as_resize(a, p, SIZE_MAX, &p) == AS_NO_SPACE && saved == p);
    assert(stats(a).peak_requested == peak);
    expect_byte(p, 128, 81);
    assert(as_free(a, blocker) == AS_OK);
    assert(as_resize(a, p, 0, &p) == AS_OK && p == NULL);
    assert(as_check(a, NULL) == AS_OK);
    as_stats finished = stats(a);
    assert(finished.free_bytes == 8192 && finished.largest_free == 8192);
    assert(finished.free_spans == 1 && finished.live_allocations == 0);
    as_destroy(a);
}

static void test_exhaustion(void) {
    as_arena *a = new_arena(256, 1);
    void *p, *other = NULL;
    assert(as_alloc(a, 16, 0, &p) == AS_OK);
    as_stats s = stats(a);
    assert(s.reserved == 256 && s.internal_overhead == 240 && s.active_records == 1);
    assert(as_alloc(a, 1, 16, &other) == AS_NO_SPACE && other == NULL);
    assert(as_resize(a, p, 1, &p) == AS_OK && stats(a).reserved == 256);
    assert(as_free(a, p) == AS_OK);
    assert(as_free(a, p) == AS_BAD_POINTER);
    assert(as_alloc(a, 1, 3, &other) == AS_BAD_ARGUMENT);
    assert(as_alloc(a, 0, 0, &other) == AS_BAD_ARGUMENT);
    assert(as_resize(a, NULL, 64, &p) == AS_OK);
    assert(as_resize(a, NULL, 0, &other) == AS_OK && other == NULL);
    assert(as_free(a, p) == AS_OK);
    as_destroy(a);

    a = new_arena(1024, 32);
    void *slots[4];
    for (size_t i = 0; i < 4; ++i) {
        assert(as_alloc(a, 128, 0, &slots[i]) == AS_OK);
    }
    assert(as_free(a, slots[0]) == AS_OK && as_free(a, slots[2]) == AS_OK);
    s = stats(a);
    assert(s.free_bytes == 704 && s.largest_free == 384);
    assert(as_alloc(a, 640, 0, &other) == AS_NO_SPACE && other == NULL);
    assert(as_free(a, slots[1]) == AS_OK && as_free(a, slots[3]) == AS_OK);
    assert(stats(a).largest_free == 1024);
    as_destroy(a);
}

static void test_guards_and_validation(void) {
    as_arena *a = new_arena(1024, 12);
    void *p;
    assert(as_alloc(a, 31, 0, &p) == AS_OK);
    as_issue issue;
    unsigned char *bytes = p;
    bytes[31] ^= 1u; /* Fault inside the real allocation, outside the advertised payload. */
    assert(as_check(a, &issue) == AS_CORRUPT && issue.kind == AS_ISSUE_SUFFIX);
    assert(as_free(a, p) == AS_CORRUPT);
    as_span view[12];
    size_t count;
    assert(as_snapshot(a, NULL, view, 0, &count) == AS_SHORT_BUFFER && count == 2);
    assert(as_snapshot(a, NULL, view, count, &count) == AS_OK);
    assert(!view[0].guards_ok && view[0].ticket == issue.ticket);
    bytes[31] ^= 1u;
    bytes[-1] ^= 1u;
    assert(as_check(a, &issue) == AS_CORRUPT && issue.kind == AS_ISSUE_PREFIX);
    bytes[-1] ^= 1u;
    assert(as_check(a, &issue) == AS_OK && issue.kind == AS_ISSUE_NONE);

    uint16_t id = a->starts[view[0].payload_offset / AS_QUANTUM];
    a->starts[0] = id;
    assert(as_check(a, &issue) == AS_CORRUPT && issue.kind == AS_ISSUE_START_MAP);
    a->starts[0] = 0;
    assert(as_free(a, p) == AS_OK);
    a->regions[1].link_next = 1;
    assert(as_check(a, &issue) == AS_CORRUPT && issue.kind == AS_ISSUE_BINS);
    a->regions[1].link_next = 0;
    assert(as_check(a, NULL) == AS_OK);
    ++a->limit;
    assert(as_check(a, &issue) == AS_CORRUPT && issue.kind == AS_ISSUE_COUNTERS);
    assert(as_alloc(a, 1, 0, &p) == AS_CORRUPT);
    --a->limit;
    a->capacity += AS_QUANTUM;
    assert(as_snapshot(a, NULL, view, count, &count) == AS_CORRUPT);
    a->capacity -= AS_QUANTUM;
    assert(as_check(a, NULL) == AS_OK);
    as_destroy(a);
}

enum { ARENA_BYTES = 4096, LIVE_HANDLES = 24, STEPS = 1200 };

typedef struct {
    void *address;
    size_t requested;
    size_t alignment;
    unsigned char byte;
} model_slot;

static uint32_t random_word(uint32_t *seed) {
    uint32_t n = *seed;
    n ^= n << 13u;
    n ^= n >> 17u;
    n ^= n << 5u;
    *seed = n;
    return n;
}

static void check_occupancy(as_arena *arena, const model_slot state[LIVE_HANDLES]) {
    size_t requested = 0;
    unsigned live = 0;
    uintptr_t anchor = UINTPTR_MAX;
    unsigned char claimed[ARENA_BYTES] = {0};
    for (size_t i = 0; i < LIVE_HANDLES; ++i) {
        if (state[i].address != NULL && (uintptr_t)state[i].address < anchor) {
            anchor = (uintptr_t)state[i].address;
        }
    }
    for (size_t i = 0; i < LIVE_HANDLES; ++i) {
        model_slot slot = state[i];
        if (slot.address == NULL) {
            continue;
        }
        uintptr_t address = (uintptr_t)slot.address;
        assert(address % slot.alignment == 0 && address - anchor < ARENA_BYTES);
        size_t start = (size_t)(address - anchor);
        assert(slot.requested <= ARENA_BYTES - start);
        for (size_t offset = start; offset < start + slot.requested; ++offset) {
            assert(claimed[offset] == 0);
            claimed[offset] = 1;
        }
        expect_byte(slot.address, slot.requested, slot.byte);
        requested += slot.requested;
        ++live;
    }
    assert(as_check(arena, NULL) == AS_OK);
    as_stats current = stats(arena);
    assert(current.requested == requested && current.live_allocations == live);
    assert(current.reserved + current.free_bytes == ARENA_BYTES);
}

static void test_oracle(uint32_t seed, unsigned records) {
    as_arena *arena = new_arena(ARENA_BYTES, records);
    model_slot model[LIVE_HANDLES] = {0};
    for (size_t step = 0; step < STEPS; ++step) {
        uint32_t random = random_word(&seed);
        model_slot *slot = &model[random % LIVE_HANDLES];
        size_t requested = (random >> 14u) % 470u + 1u;
        if (slot->address == NULL) {
            size_t alignment = (size_t)16u << ((random >> 9u) % 5u);
            as_result result = as_alloc(arena, requested, alignment, &slot->address);
            if (result == AS_OK) {
                slot->requested = requested;
                slot->alignment = alignment;
                slot->byte = (unsigned char)random;
                memset(slot->address, slot->byte, requested);
            } else {
                assert(result == AS_NO_SPACE && slot->address == NULL);
            }
        } else if (random & 512u) {
            void *old = slot->address;
            as_result result = as_resize(arena, old, requested, &slot->address);
            if (result == AS_OK) {
                expect_byte(slot->address, requested < slot->requested ? requested : slot->requested,
                            slot->byte);
                slot->requested = requested;
                slot->byte = (unsigned char)(random >> 8u);
                memset(slot->address, slot->byte, requested);
            } else {
                assert(result == AS_NO_SPACE && slot->address == old);
            }
        } else {
            assert(as_free(arena, slot->address) == AS_OK);
            *slot = (model_slot){0};
        }
        check_occupancy(arena, model);
    }
    for (size_t i = 0; i < LIVE_HANDLES; ++i) {
        assert(as_free(arena, model[i].address) == AS_OK);
    }
    assert(stats(arena).largest_free == ARENA_BYTES);
    as_destroy(arena);
}

int main(void) {
    test_resize();
    test_exhaustion();
    test_guards_and_validation();
    for (uint32_t seed = 34; seed < 38; ++seed) {
        test_oracle(seed, seed % 2 == 0 ? 64u : 8u);
    }
    as_arena *unused = NULL;
    assert(as_create(&unused, SIZE_MAX, 1) == AS_BAD_ARGUMENT && unused == NULL);
    puts("Arenasift: 4,800 oracle steps plus focused allocator cases passed");
    return 0;
}
