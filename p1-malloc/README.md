# mymalloc — a heap allocator from scratch

A drop-in replacement for `malloc()` and `free()` built on a static 4096-byte
heap. Including `mymalloc.h` redirects the standard calls via macros:

```c
#define malloc(X) mymalloc(X, __FILE__, __LINE__)
#define free(X)   myfree(X, __FILE__, __LINE__)
```

Because every call site carries its file and line, error messages point at the
exact line that misused the allocator rather than at the allocator itself.

## Building

```sh
make            # builds memgrind (default target)
make clean      # removes all executables
```

Individual test programs build via their own targets, e.g. `make test_coalesce`.

## Design

### Heap layout

The heap is a 4096-byte static array declared as a union with `double` to
guarantee 8-byte alignment. It is modeled as a contiguous sequence of chunks,
each an 8-byte header followed by a payload whose size is always a multiple
of 8.

```c
typedef struct {
    int size;       /* payload size in bytes, multiple of 8 */
    int allocated;  /* 1 = in use, 0 = free */
} header;
```

Chunks are contiguous, so the next chunk is found by adding
`sizeof(header) + size` to the current chunk's address — no explicit next
pointer is stored.

### Allocation

First-fit: walk the chunk list and return the first free chunk large enough.
Requested sizes round up to the nearest multiple of 8, minimum 8 bytes. If the
chosen chunk has room left over for a new header plus at least 8 payload bytes,
it is split; otherwise the whole chunk goes to the caller.

### Deallocation

`myfree` validates the pointer by walking the chunk list and confirming it
matches the payload address of an in-use chunk. Three errors are detected, each
printing to `stderr` and exiting with status 2:

- pointer is not at the start of any chunk's payload
- pointer refers to an already-freed chunk (double free)
- pointer is not inside the heap at all

After marking a chunk free it coalesces forward (merging the next chunk if
free) and backward (merging into the previous chunk if free), which keeps
fragmentation from accumulating across alloc/free cycles.

### Initialization and leak detection

A static flag tracks whether the heap has been initialized. The first call to
either entry point sets up the heap as one free chunk and registers a leak
detector via `atexit()`. At exit the detector walks the chunk list and reports
the count and total payload size of anything still marked allocated.

## Tests

| Program | Verifies |
|---|---|
| `memtest` | `malloc` returns non-overlapping memory — 64 objects filled with distinct byte patterns, all verified intact |
| `reusetest` | `free` releases memory for reuse — fills the heap, frees everything, refills, checks integrity |
| `coalescingtest` | Adjacent free chunks merge — fills the heap with 8-byte objects, frees all, then allocates a single 4000-byte object, which can only succeed if coalescing worked |
| `doublefreetest` | Double free is caught (error on stderr, exit status 2) |
| `invalidpointertest` | Freeing a stack address is caught (error on stderr, exit status 2) |
| `offsetpointertest` | Freeing an interior pointer `p+1` is caught (error on stderr, exit status 2) |
| `leaktest` | Leaks are reported — allocates 100, 200, and 50 bytes without freeing, expects a report of 360 bytes across 3 objects |

### Stress test

`memgrind` runs five workloads 50 times each and reports mean execution time
per run:

1. `malloc` then immediately `free` a 1-byte object, 120 times
2. Allocate 120 1-byte objects, then free them all
3. Random interleaving of 120 allocations and frees
4. Allocate 120 random-sized (1–16 byte) objects, free in shuffled order
5. LIFO stack simulation with random pushes/pops of random sizes
