# 1. Velocity from positions uses new poses and a median

Date: 2026-11-26. Status: accepted. A Hot Wheels Unleashed drive through
`ue4ss-ogs-ts`, from positions only, had one surge change over 100 m/s²
between frames in 1,929 moving frames. The earlier two-sample calculation gives
413 on the same positions.

## Decision

`BodyDynamicsDeriver` in `OgsTelemetryFrame.h` is the C++ twin of the C# class
in `ogs-ts-dotnet`. Without a velocity measurement, it takes a velocity each
time the position changes and derives acceleration from the median of the last
five. The reasons, measurements and consequences are in that repo's
`docs/adr/0001-velocity-from-positions.md`.

The conformance program covers uneven physics steps, a sudden hit and a single
position jump.
