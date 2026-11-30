/* Compile the real allocator in this translation unit so tests can supply a
 *
 * controlled bitmap without booting Limine. Unused boot paths are discarded. */
#include "../../kernel/arch/x86_64/pfa.c"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x)                                                \
    do {                                                        \
        if (!(x)) {                                             \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); \
            return 1;                                           \
        }                                                       \
    } while (0)
static uint32_t test_bitmap[9]; /* extra word detects writes beyond npages */
volatile struct limine_memmap_request mmap_request;

static void set_memory_map(struct limine_memmap_response *response,
                           struct limine_memmap_entry **entries, size_t count) {
    memset(response, 0, sizeof(*response));
    response->entries = entries;
    response->entry_count = count;
    mmap_request.response = response;
}
static void reset_bitmap(void) {
    memset(test_bitmap, 0, sizeof(test_bitmap));
    bitmap = test_bitmap;
    npages = 256;
    bm_set(0);
    test_bitmap[8] = 0xa5a5a5a5;
}
static int ranges(void) {
    const size_t counts[] = {1, 2, 31, 32, 33};
    for (size_t n = 0; n < sizeof(counts) / sizeof(counts[0]); ++n) {
        reset_bitmap();
        size_t count = counts[n];
        uintptr_t a = (uintptr_t)kalloc_frames(count);
        CHECK(a && a % PAGE_SIZE == 0);
        size_t start = a / PAGE_SIZE;
        CHECK(start + count < npages);
        for (size_t i = 0; i < count; ++i) CHECK(bm_test(start + i));
        CHECK(!bm_test(start + count));
        kfree_frames((void*)a, count);
        for (size_t i = 0; i < count; ++i) CHECK(!bm_test(start + i));
        CHECK(bm_test(0));
        CHECK(test_bitmap[8] == 0xa5a5a5a5);
    }
    return 0;
}
static int boundaries(void) {
    const size_t starts[] = {1, 30, 31, 32, 33, 63};
    const size_t counts[] = {1, 2, 31, 32, 33};
    for (size_t i = 0; i < sizeof(starts) / sizeof(starts[0]); ++i) {
        for (size_t j = 0; j < sizeof(counts) / sizeof(counts[0]); ++j) {
            reset_bitmap();
            memset(bitmap, 0xff, 8 * sizeof(*bitmap));
            size_t start = starts[i], count = counts[j];
            for (size_t k = 0; k < count; ++k) bm_clear(start + k);
            uintptr_t result = (uintptr_t)kalloc_frames(count);
            CHECK(result == start * PAGE_SIZE);
            for (size_t k = 0; k < count; ++k) CHECK(bm_test(start + k));
            kfree_frames((void*)result, count);
            for (size_t k = 0; k < count; ++k) CHECK(!bm_test(start + k));
            CHECK(bm_test(start - 1) && bm_test(start + count));
            CHECK(test_bitmap[8] == 0xa5a5a5a5);
        }
    }
    return 0;
}
static int exhaustion(void) {
    reset_bitmap();
    memset(bitmap, 0xff, 8 * sizeof(*bitmap));
    CHECK(kalloc_frames(1) == NULL);
    CHECK(kalloc_frames(0) == NULL);
    CHECK(test_bitmap[8] == 0xa5a5a5a5);
    return 0;
}
static int singles(void) {
    reset_bitmap();
    uintptr_t a = (uintptr_t)kalloc_frame(), b = (uintptr_t)kalloc_frame();
    CHECK(a && b && a != b && !(a % PAGE_SIZE) && !(b % PAGE_SIZE));
    kfree_frame((void*)a);
    kfree_frame((void*)b);
    CHECK(!bm_test(a / PAGE_SIZE) && !bm_test(b / PAGE_SIZE));
    return 0;
}
static int last_frame(void) {
    reset_bitmap();
    memset(bitmap, 0xff, 8 * sizeof(*bitmap));
    bm_clear(npages - 1);
    CHECK((uintptr_t)kalloc_frame() == (npages - 1) * PAGE_SIZE);
    CHECK(kalloc_frame() == NULL);
    CHECK(test_bitmap[8] == 0xa5a5a5a5);
    return 0;
}

static int memory_map(void) {
    struct limine_memmap_entry aligned = {
        .base = 0x1000, .length = 0x2000, .type = LIMINE_MEMMAP_USABLE
    };
    struct limine_memmap_entry partial = {
        .base = 0x5800, .length = 0x3000, .type = LIMINE_MEMMAP_USABLE
    };
    struct limine_memmap_entry reserved = {
        .base = 0xa000, .length = 0x2000, .type = LIMINE_MEMMAP_RESERVED
    };
    struct limine_memmap_entry *entries[] = {&aligned, &partial, &reserved};
    struct limine_memmap_response response;
    set_memory_map(&response, entries, 3);
    reset_bitmap();
    memset(bitmap, 0xff, 8 * sizeof(*bitmap));

    free_available_memory();

    /* Both complete frames count, including the one ending at 0x3000. */
    CHECK(bm_test(0));
    CHECK(!bm_test(1) && !bm_test(2));
    CHECK(bm_test(3));
    /* [0x5800, 0x8800) contains only frames 6 and 7 in full. */
    CHECK(bm_test(5));
    CHECK(!bm_test(6) && !bm_test(7));
    CHECK(bm_test(8));
    CHECK(bm_test(10) && bm_test(11));
    CHECK(test_bitmap[8] == 0xa5a5a5a5);
    return 0;
}

static int high_memory(void) {
    struct limine_memmap_entry usable = {
        .base = 0x100000000ULL, .length = 0x5000, .type = LIMINE_MEMMAP_USABLE
    };
    struct limine_memmap_entry reserved = {
        .base = 0x200000000ULL, .length = 0x1000, .type = LIMINE_MEMMAP_RESERVED
    };
    struct limine_memmap_entry *entries[] = {&usable, &reserved};
    struct limine_memmap_response response;
    set_memory_map(&response, entries, 2);
    CHECK(mem_high() == 0x100005000ULL);
    return 0;
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    if (!strcmp(argv[1], "single")) return singles();
    if (!strcmp(argv[1], "ranges")) return ranges();
    if (!strcmp(argv[1], "boundaries")) return boundaries();
    if (!strcmp(argv[1], "exhaustion")) return exhaustion();
    if (!strcmp(argv[1], "last_frame")) return last_frame();
    if (!strcmp(argv[1], "memory_map")) return memory_map();
    if (!strcmp(argv[1], "high_memory")) return high_memory();
    return 2;
}
