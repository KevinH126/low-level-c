# chatd — a multi-client chat server

A single-threaded chat server that handles many concurrent clients with
`poll()` rather than threads or processes. Clients pick a screen name, set a
status, send broadcast or private messages, and query who is online.

## Building

```sh
make          # builds ./chatd
make clean
```

## Usage

```sh
./chatd <port>
```

The listening socket is created through `getaddrinfo()` with `SO_REUSEADDR` so
the port can be rebound immediately after a restart. Any client that speaks the
wire protocol below will work; testing was done with a raw byte-level client
and a scripted end-to-end client.

## Design

**Multiplexing.** One `pollfd` array holds the listening socket at index 0 and
up to `MAX_CLIENTS` (128) connected clients after it. The main loop polls,
accepts new connections, and services readable clients in a single thread —
no locking, no context switching, and no thread-per-client memory overhead.

**Message framing.** TCP is a byte stream, so message boundaries are not
guaranteed to line up with `read()` calls. Each client owns a 64 KiB read
buffer that accumulates bytes until a complete message (header plus body) is
present; only then is the message processed and consumed. A message arriving
split across several packets is buffered until whole, and several messages
arriving in one packet are processed in turn.

**Limits.** Names are capped at 32 characters, statuses at 64, and message
bodies at 80. Exceeding any of these returns an error rather than truncating.

## Wire protocol

Messages are versioned and typed, with a body terminated by `|`. Clients must
send `NAM` to claim a screen name before any other message type is accepted.

| Type | Purpose |
|---|---|
| `NAM` | Claim a screen name; the server replies with a welcome message |
| `MSG` | Send to `#all` (broadcast) or to a specific screen name (private) |
| `SET` | Set your status; broadcasts a `#all is now` notice to everyone |
| `WHO` | `WHO #all` lists every named user with their status; `WHO <name>` queries one |

Error codes returned via `ERR`:

| Code | Meaning |
|---|---|
| 0 | Protocol error — unknown version or type, malformed body, or a message sent before `NAM`. The connection is closed. |
| 1 | Screen name already in use |
| 2 | No such user |
| 3 | Illegal characters in a name or status |
| 4 | Length limit exceeded, or an empty name |

## Testing

**Connectivity** — start the server, connect, send `NAM`, confirm the welcome
message arrives.

**Name validation** — a valid name is accepted; a duplicate returns `ERR 1`;
names containing spaces or `@` return `ERR 3`; names over 32 characters or
empty return `ERR 4`.

**Broadcast** — with two clients connected, a `MSG` to `#all` reaches both,
including the sender, with the sender field set correctly.

**Private messages** — a directed `MSG` reaches only its target and no third
party; addressing an unknown user returns `ERR 2`.

**Status** — a valid `SET` broadcasts the change to everyone; control
characters return `ERR 3`; a status over 64 characters returns `ERR 4`; an
empty status broadcasts nothing.

**WHO** — `WHO #all` lists all named users with statuses, `WHO <name>` returns
that user's status or `No status`, and an unknown name returns `ERR 2`.

**Protocol errors** — unknown version (`2|NAM|...`), unknown type (`1|FOO|...`),
a body not terminated with `|`, and any message sent before `NAM` all return
`ERR 0` and disconnect.

**Concurrency and edge cases** — many simultaneous clients with rapid
broadcasts; a mid-session disconnect leaving other clients unaffected; header
bytes delivered in chunks to confirm the server waits for a complete message; a
large `WHO #all` response with many users and long statuses; and boundary
checks at exactly 80 characters (accepted) and 81 (`ERR 4`).
