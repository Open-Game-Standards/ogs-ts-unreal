# 3. A motion frame may go up to a quarter of an interval early

Date: 2026-11-27. Status: accepted, not yet confirmed in a game.

## Decision

A motion frame is sent on a tick that arrives up to a quarter of an interval
before its due time. Without this, a host running close to the motion rate
skipped frames and sent less than the declared rate. The reasons, measurements
and consequences are in `ogs-ts-dotnet`'s
`docs/adr/0003-motion-frames-may-go-early.md`.

The conformance program doesn't cover the engine component's schedule. The
UE4SS, UEVR and Cyberpunk smoke tests cover the same logic in their
publishers.
