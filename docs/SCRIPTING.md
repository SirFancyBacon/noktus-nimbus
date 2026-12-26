# Scripting

A pack can run its own code: Luau scripts (Luau 0.740, `port/src/script/`), on the game's tick, sandboxed, each pack within a
budget of time and memory. The script API so far is the runtime's own: subscribing to events and waiting some ticks. The
calls into the game's frameworks, scripts attached to things by ID, script state in saves and the hooks' script handlers
come next (roadmap phase C), with the events they send.

## A pack's scripts

`scripts/main.luau` in a pack is its main script. As the game starts, after every pack's documents are read, each loaded
pack's main script runs once, in the packs' load order (`datapacks.json`), in a thread of the pack's own. It sets up what
the pack does, mostly by subscribing functions to events:

```lua
game.events.subscribe("game.runtime.started", function(event)
    print("running on", event.game, "API", event.api_major)
end)
```

The game compiles each script from its source itself; it never loads compiled bytecode. A main script that doesn't compile,
or that stops with an error before it first waits, leaves its pack's scripts off for the session, and what it had subscribed is
dropped; once it has waited, an error stops it as it would a handler.

## Events

`game.events.subscribe(name, fn)` calls `fn(payload)` each time the event is sent, and returns a token;
`game.events.unsubscribe(token)` stops it, returning `true`. A name is 2 to 96 of `a-z`, `0-9`, `_`, `.` and `-`; a name the
game doesn't send can be subscribed to and never fires. A pack may subscribe to one event at most 128 times, and hold at most
1,024 subscriptions. The payload is a read-only table, the same one every handler of the event sees.

The game posts events as the tick runs and delivers them once a tick, at its end (`MGEndFrame`), never between ticks: each
pack in load order hears, in turn, every event posted since its last turn, in the order posted, each of its handlers in the
order subscribed. A handler subscribed after an event was posted doesn't hear that one; one unsubscribed before its turn
doesn't run.

| Event | Payload | When |
|---|---|---|
| `game.runtime.started` | `game` (`"noktus-nimbus"`), `api_major` (the mod API, as a pack's manifest states it) | once, on the first tick: every pack's main script has run |
| `game.runtime.stopping` | `game`, `frame` (the game's frame count) | once, as the game closes, at once rather than on a tick: the last thing scripts hear |

Jeffie's API (its `tools/modapi`) names these two `runtime.started` and `runtime.stopping`; those names subscribe to them too.
As the game stops, handlers waiting don't resume, and events posted before aren't delivered.

## Waiting

`game.runtime.wait(ticks)` suspends the handler (or the main script) it's called in for a whole number of ticks, 1 to
5,184,000 (a day at 60 a second), and it goes on at that tick's delivery, before the events posted since. It waits only in the
thread the game started the handler or the main script in: called in a coroutine of the script's own, a metamethod or a
library's callback, it returns `nil, message, "phase_violation"` and doesn't wait. A handler that yields any other way
(`coroutine.yield`) is stopped, and that's reported.

## Failures

A call that fails returns `nil, message, code` and changes nothing, so `assert(game.events.subscribe(...))` raises the
message. The codes are Jeffie's: `invalid_argument` (a call given what it doesn't take) and `phase_violation` (a call where it
can't be made).

A script error never stops the game. It's written to the log as `luau: <pack>/scripts/main.luau:<line>: <message>` with a
traceback, and to the mod report as a problem of the pack's (docs/DOCUMENTS.md, "What is reported"), once for each place it
happens however often it does, from at most 32 places a pack (an error raised with no place, `error(text, 0)`, is a place for
each text). The handler stops; the pack's other handlers and every other pack's still run. `print` writes to the log as
`luau: <pack>: <text>`.

## Time and memory

Each pack's scripts may take 1 ms of a tick (a starting number, to be set again once packs show what they need). A pack's
turn ends when its time does: a script still running then is stopped, as an error naming its line ("ran past the pack's time
this tick"; a `pcall` doesn't keep it going), and the pack's handlers left wait for its next turn, a tick later. A pack whose
scripts are stopped for their time 3 times within 600 ticks is suspended for the session: its handlers, waits and queued
events dropped. A main script has 50 ms as the game starts. On Windows the stop can come up to about 16 ms late, the system's
timer step; a pack that keeps to its time isn't affected.

Every pack's scripts together take 4 ms of a tick before the rest wait: no pack's turn starts once that's spent, and the next
tick starts with the packs whose turn didn't come. A turn already started has its pack's own time, so a tick can go a pack's
time past the 4 ms; no pack's script is stopped for time another pack took.

A pack's scripts may hold 48 MB live, 64 MB counting garbage not yet collected: past 64 MB the garbage is collected, and the
script goes on if its pack is left at 48 MB or less (so its next collection comes only after it has allocated another 16);
otherwise it's stopped and its pack suspended. The VM as a whole (the game's libraries and the events' payloads too) may hold
256 MB: past seven eighths of it, the same collection comes first, and if what the packs' scripts hold together is still past
that, the pack holding the most is suspended (at once if it's the one running, else once the script running ends); the line
isn't checked again until the VM has grown by another sixteenth, or, that close to the whole, until it falls back under the line. One allocation that would take the VM past the whole is refused,
which the script sees as running out of memory, and unless it catches that, its pack is suspended. Past 4,096 handlers waiting for its turn, a pack's further events are dropped, and that's
reported.

Each pack's script time goes into the log's hitch lines, where a tick takes the game longer than a tick:
`hitch: frame 1545, a tick of 16.7 ms took the game 21.0 ms (...); of it scripts 3.2 (mypack 3.0, other 0.2)`.

The budget costs a script nothing while it lasts: a thread of the host's stops a script once its pack's time is up, so
scripts run at the VM's full speed until then. A pack's turn with something to deliver costs about 1 µs of the game's
time, and each handler about 0.3 µs more; a tick with packs' scripts but nothing to deliver, about 10 ns (a release build on
the desktop, 2026-12-26).

## The sandbox

A pack's scripts share one VM with every other pack's, each pack in a thread whose globals are its own: a global a pack sets
is its own, and no pack sees another's. The libraries and `game` are read-only: `_G.x = 1`, `string.upper = nil` or
`game.events = nil` raise an error. There's no `load`, `loadstring`, `dofile`, `require`, `io` or other access to files, the
system or native code; `os` has only its time functions.
