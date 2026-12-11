#include "arenasift.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *bytes, size_t count) {
    if (count > 256) {
        return 0;
    }
    as_arena *arena;
    assert(as_create(&arena, 1024, 24) == AS_OK);
    void *handles[16] = {0};
    for (size_t i = 0; i + 2 < count; i += 3) {
        size_t id = bytes[i] % 16u;
        size_t size = bytes[i + 1u];
        if (handles[id] == NULL && size != 0) {
            size_t alignment = (size_t)16u << (bytes[i + 2u] % 5u);
            as_result status = as_alloc(arena, size, alignment, &handles[id]);
            assert(status == AS_OK || status == AS_NO_SPACE);
            if (status == AS_OK) {
                memset(handles[id], bytes[i], size);
            }
        } else if (handles[id] != NULL && (bytes[i + 2u] & 128u) == 0) {
            as_result status = as_resize(arena, handles[id], size, &handles[id]);
            assert(status == AS_OK || status == AS_NO_SPACE);
        } else {
            assert(as_free(arena, handles[id]) == AS_OK);
            handles[id] = NULL;
        }
        assert(as_check(arena, NULL) == AS_OK);
    }
    as_destroy(arena);
    return 0;
}
