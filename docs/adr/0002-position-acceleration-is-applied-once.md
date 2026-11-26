# 2. A change in the position velocity is applied once

Date: 2026-11-27. Status: accepted, not yet confirmed in an Unreal game.

## Decision

Without a velocity measurement, each change in the median velocity is divided
by the tick it appears on and applied on that tick only. It replaces holding
the value until the next change, which made stops report up to about twice the
speed lost. The reasons, measurements and consequences are in
`ogs-ts-dotnet`'s `docs/adr/0002-position-acceleration-is-applied-once.md`.

The conformance program checks that a move from rest to rest reports no net
speed change, with even and uneven frame times.
