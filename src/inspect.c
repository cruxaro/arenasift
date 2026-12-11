#include "arena_internal.h"

static as_result damage(as_issue *issue, as_issue_kind kind, const region *r) {
    if (issue != NULL) {
        *issue = (as_issue){kind, r == NULL ? 0 : r->offset, r == NULL ? 0 : r->ticket};
    }
    return AS_CORRUPT;
}

static as_result structure(const as_arena *a, as_stats *out, as_issue *issue) {
    if (a == NULL) {
        return AS_BAD_ARGUMENT;
    }
    if (a->regions == NULL || a->starts == NULL || a->data == NULL ||
        a->capacity < AS_MIN_CAPACITY || a->capacity > AS_MAX_CAPACITY ||
        a->capacity % AS_QUANTUM || a->limit == 0 || a->limit > AS_MAX_RECORDS) {
        return damage(issue, AS_ISSUE_COUNTERS, NULL);
    }
    unsigned char seen[AS_MAX_RECORDS + 1] = {0};
    as_stats stats = {.capacity = a->capacity, .peak_requested = a->peak,
                      .record_limit = a->limit,
                      .metadata_bytes = sizeof *a + ((size_t)a->limit + 1u) * sizeof *a->regions +
                                        a->capacity / AS_QUANTUM * sizeof *a->starts};
    size_t offset = 0;
    uint16_t prev = 0;
    int previous_free = 0;
    for (uint16_t id = 1; id != 0; id = a->regions[id].next) {
        if (id > a->limit || seen[id] != 0) {
            return damage(issue, AS_ISSUE_SPANS, NULL);
        }
        seen[id] = 1;
        const region *r = &a->regions[id];
        if (!as_valid_region(a, r) || r->offset != offset || r->prev != prev ||
            (r->kind == AVAILABLE && previous_free)) {
            return damage(issue, AS_ISSUE_SPANS, r);
        }
        offset += r->length;
        prev = id;
        previous_free = r->kind == AVAILABLE;
        ++stats.active_records;
        if (previous_free) {
            stats.free_bytes += r->length;
            if (r->length > stats.largest_free) {
                stats.largest_free = r->length;
            }
            ++stats.free_spans;
        } else {
            if (a->starts[r->payload / AS_QUANTUM] != id || r->link_prev != 0 ||
                r->link_next != 0) {
                return damage(issue, AS_ISSUE_START_MAP, r);
            }
            stats.reserved += r->length;
            stats.requested += r->request;
            ++stats.live_allocations;
        }
    }
    if (offset != a->capacity) {
        return damage(issue, AS_ISSUE_SPANS, NULL);
    }
    for (unsigned bin = 0; bin < AS_BINS; ++bin) {
        prev = 0;
        for (uint16_t id = a->bins[bin]; id != 0; id = a->regions[id].link_next) {
            if (id > a->limit || seen[id] != 1) {
                return damage(issue, AS_ISSUE_BINS, NULL);
            }
            const region *r = &a->regions[id];
            if (r->kind != AVAILABLE || r->link_prev != prev || as_bin_for(r->length) != bin) {
                return damage(issue, AS_ISSUE_BINS, r);
            }
            seen[id] = 2;
            prev = id;
        }
    }
    for (uint16_t id = a->unused; id != 0; id = a->regions[id].link_next) {
        if (id > a->limit || seen[id] != 0) {
            return damage(issue, AS_ISSUE_RECORDS, NULL);
        }
        const region *r = &a->regions[id];
        if (r->kind != UNUSED || r->prev || r->next || r->link_prev ||
            r->offset || r->length || r->payload || r->request || r->alignment ||
            r->ticket) {
            return damage(issue, AS_ISSUE_RECORDS, r);
        }
        seen[id] = 3;
    }
    for (uint16_t id = 1; id <= a->limit; ++id) {
        if (seen[id] == 0) {
            return damage(issue, AS_ISSUE_RECORDS, &a->regions[id]);
        }
        if (a->regions[id].kind == AVAILABLE && seen[id] != 2) {
            return damage(issue, AS_ISSUE_BINS, &a->regions[id]);
        }
    }
    for (size_t i = 0; i < a->capacity / AS_QUANTUM; ++i) {
        uint16_t id = a->starts[i];
        if (id == 0) {
            continue;
        }
        if (id > a->limit || seen[id] != 1 || a->regions[id].kind != LIVE ||
            a->regions[id].payload != i * AS_QUANTUM) {
            return damage(issue, AS_ISSUE_START_MAP, NULL);
        }
    }
    if (stats.requested != a->requested || a->peak < a->requested ||
        a->peak > a->capacity || stats.reserved + stats.free_bytes != a->capacity) {
        return damage(issue, AS_ISSUE_COUNTERS, NULL);
    }
    stats.internal_overhead = stats.reserved - stats.requested;
    if (out != NULL) {
        *out = stats;
    }
    return AS_OK;
}

as_result as_check(const as_arena *a, as_issue *issue) {
    if (issue != NULL) {
        *issue = (as_issue){0};
    }
    as_result result = structure(a, NULL, issue);
    if (result != AS_OK) {
        return result;
    }
    for (uint16_t id = 1; id != 0; id = a->regions[id].next) {
        const region *r = &a->regions[id];
        if (r->kind == LIVE) {
            as_issue_kind kind = as_guard_issue(a, r);
            if (kind != AS_ISSUE_NONE) {
                return damage(issue, kind, r);
            }
        }
    }
    return AS_OK;
}

as_result as_snapshot(const as_arena *a, as_stats *stats,
                      as_span *spans, size_t span_capacity, size_t *count) {
    if ((spans == NULL && span_capacity != 0) ||
        (stats == NULL && spans == NULL && count == NULL)) {
        return AS_BAD_ARGUMENT;
    }
    as_stats computed;
    as_result result = structure(a, &computed, NULL);
    if (result != AS_OK) {
        return result;
    }
    if (count != NULL) {
        *count = computed.active_records;
    }
    if (spans != NULL && span_capacity < computed.active_records) {
        return AS_SHORT_BUFFER;
    }
    if (spans != NULL) {
        size_t index = 0;
        for (uint16_t id = 1; id != 0; id = a->regions[id].next) {
            const region *r = &a->regions[id];
            spans[index++] = (as_span){
                r->offset, r->length, r->payload, r->request, r->alignment, r->ticket,
                r->kind == AVAILABLE || as_guard_issue(a, r) == AS_ISSUE_NONE
            };
        }
    }
    if (stats != NULL) {
        *stats = computed;
    }
    return AS_OK;
}
