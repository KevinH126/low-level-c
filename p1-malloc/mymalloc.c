/*
 * mymalloc.c
 *
 * Manages a 4096-byte static heap using a first-fit allocation strategy.
 * Chunks are stored contiguously, each with an 8-byte header containing
 * the payload size and allocation status. Includes error detection for
 * invalid free calls and leak detection at program exit.
 */

#include <stdlib.h>
#include <stdio.h>
#include "mymalloc.h"

#define MEMLENGTH 4096

static union {
    char bytes[MEMLENGTH];
    double not_used;
} heap;

/*
 * Chunk header: stored at the start of each chunk.
 * size      — payload size in bytes (always a multiple of 8)
 * allocated — 1 if in use, 0 if free
 * Total header size is 8 bytes, preserving 8-byte alignment.
 */
typedef struct {
    int size;
    int allocated;
} header;

// Flag to track whether the heap has been initialized
static int initialized = 0;

/*
 * leak_check — registered with atexit() to run at program termination.
 * Walks the chunk list and reports any chunks still marked as allocated.
 */
static void leak_check(void) {
    header *current = (header*)heap.bytes;

    int allocated_count = 0;
    size_t total_size = 0;

    while ((char *)current < heap.bytes + MEMLENGTH) {
        if (current->allocated) {
            allocated_count++;
            total_size += current->size;
        }
        
        current = (header *)((char *)current + sizeof(header) + current->size);
    }

    if (allocated_count > 0) {
        fprintf(stderr, "mymalloc: %zu bytes leaked in %d objects\n", total_size, allocated_count);
    }
}

/*
 * mymalloc_init — initializes the heap as a single free chunk
 * spanning the entire array (minus the header). Registers the
 * leak detector to run at exit.
 */
void mymalloc_init() {
    if (!initialized) {
        header *initial_header = (header *)heap.bytes;
        initial_header->size = MEMLENGTH - sizeof(header);
        initial_header->allocated = 0;
        initialized = 1;
        atexit(leak_check);
    }
}

/*
 * mymalloc — allocates at least 'size' bytes from the heap.
 * Uses first-fit: walks the chunk list and returns the first free
 * chunk large enough. Splits the chunk if there is enough leftover
 * for a new header plus at least 8 bytes of payload.
 * Returns a pointer to the payload, or NULL on failure.
 */
void * mymalloc(size_t size, char *file, int line) {
    size_t original_size = size;

    // Round up to nearest multiple of 8 for alignment
    size = (size + 7) & ~7;
    if (size < 8) size = 8;

    if (!initialized) {
        mymalloc_init();
    }

    //Walk the chunk list looking for a free chunk large enough
    header *current = (header *)heap.bytes;
    while ((char *)current < heap.bytes + MEMLENGTH) {
        if (!current->allocated && current->size >= size) {
            int old_size = current->size;
            int leftover = old_size - size - sizeof(header);

            if (leftover >= 8) {
                current->size = size;
                header *next = (header *)((char *)current + sizeof(header) + size);
                next->size = leftover;
                next->allocated = 0;
            }
            current->allocated = 1;
            return (void *)(current + 1);
        }
        current = (header *)((char *)current + sizeof(header) + current->size);
    }

    // No suitable chunk found
    fprintf(stderr, "Unable to allocate %zu bytes (%s:%d)\n", original_size, file, line);
    return NULL;
}

/*
 * myfree — frees a previously allocated chunk.
 * Validates that ptr points to the start of an allocated chunk's payload.
 * Detects and reports: invalid pointers, offset pointers, and double frees.
 * After freeing, coalesces with adjacent free chunks (forward and backward).
 */
void myfree(void *ptr, char *file, int line) {
    if (ptr == NULL) {
       return;
   }

    if (!initialized) {
        mymalloc_init();
    }

    // Walk the chunk list to find a chunk whose payload matches ptr
    header *current = (header *)heap.bytes;

    while((char *)current < heap.bytes + MEMLENGTH) {
        if ((void *)(current + 1) == ptr) {
            if(current->allocated == 0) {
                fprintf(stderr, "free: Inappropriate pointer (%s:%d)\n", file, line);
                exit(2);
            }
            current->allocated = 0;

            // Coalesce forward: merge with next chunk if it is free
            header *next = (header *)((char *)current + sizeof(header) + current->size);
            if ((char *)next < heap.bytes + MEMLENGTH && !next->allocated) {
                current->size += sizeof(header) + next->size;
            }

            // Coalesce backward: find the previous chunk and merge if free
            header *prev = (header *)heap.bytes;
            while ((char *)prev < (char *)current) {
                if (!prev->allocated && (char *)prev + sizeof(header) + prev->size == (char *)current) {
                    prev->size += sizeof(header) + current->size;
                    break;
                }
                prev = (header *)((char *)prev + sizeof(header) + prev->size);
            }
            return;
        }
        current = (header *)((char *)current + sizeof(header) + current->size);
    }

    // ptr did not match any chunk payload — invalid pointer
    fprintf(stderr, "free: Inappropriate pointer (%s:%d)\n", file, line);
    exit(2);
}