# Custom Memory Allocator in C

An educational heap allocator inspired by Alejandro Nadal's **"Malloc is not magic — Implementing my own memory allocator"**.

The project follows the article's core ideas while using an independently written implementation with safer alignment, `pthread_mutex_t` synchronization, and a slightly cleaner API.

## What it implements

- Heap growth using Linux `sbrk()`
- A doubly linked list of heap blocks
- Block metadata stored immediately before user memory
- Best-fit allocation
- Block splitting
- Adjacent free-block coalescing
- Returning unused whole pages to the OS
- Thread-safe allocation/free
- `calloc()` and `realloc()`
- Allocator statistics
- Heap visualization/debug dumping
- Automated tests

## Architecture

```text
process heap
┌─────────────────────────────────────────────────────────────┐
│ allocator header                                            │
│ magic | page count | block count | mutex                   │
├─────────────────────────────────────────────────────────────┤
│ block header                                                 │
│ magic | used | size | prev | next                          │
├─────────────────────────────────────────────────────────────┤
│ user payload                                                 │
├─────────────────────────────────────────────────────────────┤
│ block header                                                 │
├─────────────────────────────────────────────────────────────┤
│ user payload                                                 │
├─────────────────────────────────────────────────────────────┤
│ ...                                                         │
└─────────────────────────────────────────────────────────────┘
```

The user receives only the payload pointer. `an_free()` walks back to the
metadata header.

## Allocation strategy

The allocator scans all free blocks and chooses the **smallest block that
can satisfy the request** (best fit).

If a block is substantially larger than requested, it is split:

```text
before:
[ FREE ------------------------------- ]

after allocating 100 bytes:

[ USED 100 ][ FREE ------------------- ]
```

When neighboring blocks become free, they are merged:

```text
[ FREE ][ FREE ][ USED ]

       ↓ coalesce

[ FREE ---------------- ][ USED ]
```

If the free block reaches the end of the process heap, whole 4096-byte pages
can be returned with `sbrk(-N)`.

## Build

This project targets Linux/WSL because it uses `sbrk()`.

```bash
make
```

Run the demo:

```bash
./demo
```

Run the tests:

```bash
make test
```

## Important limitations

This is an educational allocator, **not a production replacement for libc
malloc**.

It intentionally keeps the design understandable. It does not implement
advanced allocator techniques such as:

- segregated free lists
- bins
- arenas
- per-thread caches
- mmap-based large allocations
- guard pages
- canaries/red zones
- hardened metadata
- sophisticated fragmentation control

Also, `sbrk()` is obsolete on modern systems and should not be used as the
basis of a production allocator.

## Suggested extensions

If you want to turn this into a stronger systems project:

1. Add first-fit and compare it against best-fit.
2. Add allocation statistics and fragmentation metrics.
3. Add a stress-test generator with random allocate/free sequences.
4. Add AddressSanitizer/Valgrind testing.
5. Add guard/canary bytes to detect buffer overflows.
6. Implement segregated free lists.
7. Replace `sbrk()` with `mmap()` for large allocations.
8. Benchmark against libc `malloc()`.

## Project structure

```text
.
├── allocator.c
├── allocator.h
├── demo.c
├── Makefile
├── README.md
└── tests/
    └── test_allocator.c
```
