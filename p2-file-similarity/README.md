# compare — file similarity by Jensen–Shannon distance

Computes the Jensen–Shannon distance between the word-frequency distributions
of every pair of files in a set. JSD is a bounded, symmetric measure derived
from KL divergence: 0 means the two files have identical word distributions,
and higher values mean more divergence.

## Building

```sh
make          # builds ./compare
make clean
```

## Usage

```sh
./compare <file|directory> ...
```

Directories are traversed recursively and every `.txt` file found is added to
the analysis set. Files named directly on the command line are included
regardless of suffix. Hidden files and directories (names beginning with `.`)
are skipped. At least two files must be collected or the program exits with an
error.

```sh
./compare corpus/                    # every .txt under corpus/
./compare a.txt b.txt notes/         # mix of files and directories
```

Output is one line per file pair, sorted by decreasing combined word count so
the most substantial comparisons appear first.

## Design

**Word frequency distributions** are stored as sorted singly-linked lists keyed
lexicographically by word. Keeping them sorted means JSD for a pair is computed
by walking both lists simultaneously in a single linear pass, rather than
looking each word up in the other distribution.

**Tokenization** reads files in 4 KiB chunks with `open`/`read`/`close`. Letters,
digits, and dashes accumulate into a dynamically grown buffer; whitespace ends
a word; all other characters are skipped silently. So `can't` becomes `cant`,
`thieves'` becomes `thieves`, and `well-known` stays a single word. Words are
lowercased as they are read, so `Hello` and `HELLO` collapse to one entry.

**Analysis** allocates an array of `n*(n-1)/2` comparison structs, fills in the
JSD and combined word count for each pair, then sorts with `qsort()` in
decreasing order of combined word count.

All memory is released before exit.

## Testing

- **Correctness against a worked example.** Two small files (`hi there hi there`
  and `hi hi out there`) produce a JSD of ~0.39450, matching a hand computation.
- **Tokenizer edge cases.** Leading and trailing whitespace, runs of multiple
  whitespace characters, embedded punctuation, mixed case, dashes as word
  characters, and files not ending in a newline.
- **Directory traversal.** Nested directories with `.txt` files at several
  levels, hidden entries skipped, non-`.txt` files ignored, symlinks, and
  directories that fail to open (verifying `perror()` is called).
- **Sorting.** Three or more files of varying length, confirming output order
  follows decreasing combined word count.
- **Error handling.** Nonexistent arguments print an error and processing
  continues; fewer than two files exits with `EXIT_FAILURE`; empty files with
  zero words are handled without dividing by zero.
- **Memory safety.** Clean under `valgrind --leak-check=full` and under
  `-fsanitize=address,undefined` — no leaks, no out-of-bounds access, no
  undefined behavior.
- **Scale.** Verified on full-length Project Gutenberg texts.
