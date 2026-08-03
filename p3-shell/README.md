# mysh — a Unix shell

A command-line shell supporting interactive and batch modes. It launches
external programs, wires up I/O redirection and pipelines, expands wildcards,
and implements `cd`, `pwd`, `which`, and `exit` internally.

## Building

```sh
make          # builds ./mysh
make clean
```

## Usage

```sh
./mysh                  # interactive mode, when stdin is a terminal
./mysh scriptfile       # batch mode from a file
cat script | ./mysh     # batch mode from piped stdin
```

In interactive mode the shell prints a welcome message, a prompt showing the
working directory (with `~` for home), and a status message when a command
fails. Batch mode suppresses all three and gives child processes `/dev/null`
as their default stdin.

```sh
ls *.txt | wc -l          # globbing into a pipeline
cat < in.txt > out.txt    # both redirections, either order
echo hi # trailing text   # comments run to end of line
```

## Design

The shell is a single source file, `mysh.c`, structured as a pipeline of
stages.

**Input reading.** `readline_fd()` pulls one byte at a time from a static
buffer, refilling with `read()` only when it runs dry. This matters for
interactive responsiveness: the shell never issues a `read()` after seeing a
newline but before executing the command, so it does not block waiting for
input it will not use.

**Tokenizer.** `tokenize()` splits a line into tokens. Whitespace separates
tokens; `<`, `>`, and `|` are always tokens of their own regardless of spacing;
`#` begins a comment that runs to end of line.

**Parser.** `parse_tokens()` turns the token list into a pipeline of `SubCmd`
structures, each holding an argument list (wildcards already expanded), an
optional input redirection file, and an optional output redirection file. Pipes
split the token stream into successive `SubCmd`s.

**Wildcard expansion.** `expand_wildcard()` handles tokens containing `*`. It
splits the token into a directory part and a `prefix*suffix` filename pattern,
opens the directory, matches entries, sorts the matches, and appends them to
the argument list. Files beginning with `.` are excluded when the pattern
itself starts with `*`. A pattern with no matches is passed through unchanged.

**Program resolution.** Bare names are searched in `/usr/local/bin`, `/usr/bin`,
and `/bin` using `access()`. Names containing `/` are used as paths directly.
Built-in names are handled by the shell without forking.

**Execution.** `exec_pipeline()` covers both single commands and pipelines. A
lone built-in runs directly in the shell process so that `cd` can actually
change the shell's directory. Everything else forks, sets up pipes with
`pipe()`/`dup2()`, applies redirection with `open()`/`dup2()`, and execs. The
shell waits for all children and reports the exit status of the last command
in the pipeline.

## Testing

Automated via `bash test_mysh.sh`. Coverage:

**Execution** — single commands, multiple sequential commands, absolute-path
invocation (`/usr/bin/echo`), and `command not found` for unresolvable bare
names.

**Built-ins** — `pwd` output; `cd` with an absolute path, with no argument
(goes to `$HOME`), with a nonexistent directory, and with too many arguments;
`which` resolving `/usr/bin/ls`, and failing silently for built-in names and
unknown programs; `exit` halting execution so later lines do not run.

**Redirection** — output redirection creating a file with correct contents,
input redirection, both combined in either order, and redirection applied to
built-ins (`pwd > file`, `which ls > file`).

**Pipes** — a two-process pipe, a pipe into `wc` to verify token counts, and a
four-stage pipeline.

**Wildcards** — `*.txt` matching only `.txt` files, `*.nonexist` passing
through unmatched, and `.hidden` excluded from `*`.

**Comments** — a comment-only line treated as empty, and an inline `#`
truncating the command.

**Syntax errors** — `< <`, a leading `|` with an empty left side, and a
trailing `>` with no filename; in each case the error is reported and the next
command still runs.

**Exit status** — `EXIT_FAILURE` for a nonexistent script file, `EXIT_SUCCESS`
after a normal run, and `echo foo | exit` terminating the shell after the
pipeline completes.
