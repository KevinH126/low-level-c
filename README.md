# low-level-c

Four systems programming projects written from scratch in C99, with no
dependencies beyond libc and the POSIX API. Each rebuilds a piece of
infrastructure that is normally handed to you: the heap allocator, the shell,
the socket server.

| Project | What it is | Key ideas |
|---|---|---|
| [`p1-malloc`](p1-malloc/) | A drop-in `malloc`/`free` replacement over a static 4 KiB heap | First-fit allocation, chunk splitting, bidirectional coalescing, double-free and invalid-pointer detection, leak reporting at exit |
| [`p2-file-similarity`](p2-file-similarity/) | Computes Jensen–Shannon distance between the word distributions of every pair of files | Custom tokenizer, sorted linked-list frequency maps, recursive directory traversal, O(n²) pairwise analysis |
| [`p3-shell`](p3-shell/) | `mysh`, a Unix shell with pipelines, redirection, and globbing | `fork`/`exec`/`pipe`/`dup2`, hand-written tokenizer and parser, wildcard expansion, built-ins, interactive and batch modes |
| [`p4-chat-server`](p4-chat-server/) | `chatd`, a single-threaded multi-client chat server | `poll()`-based I/O multiplexing, per-client read buffers, partial-message framing, a text wire protocol |

## Building

Every project is self-contained with its own `Makefile`:

```sh
cd p1-malloc && make
cd p2-file-similarity && make
cd p3-shell && make
cd p4-chat-server && make
```

All four target Linux/macOS and build with `gcc -Wall`. `make clean` removes
binaries.

## Notes

These are deliberately from-scratch implementations — no `getline`, no `glob`,
no `strtok`, no hash-map library. Buffer management, memory ownership, and
error paths are all handled explicitly, and the code is checked under Valgrind
and AddressSanitizer where relevant.
