# Development log | ports-50

The source and Windows builder are published together. Use the
[builder instructions](builder/README.md) to create a local installation.
The ports use supplied game data. This round did not change engine
heat accumulation, damage thresholds or the overheat rule.

## PS Vita

The public source includes the shared engine, the Vita graphics and audio
backends, memory management, frontend, profile handling and the VPK
packager. The release is NFSUT0001 version 01.50. The internal vita261
log string identifies the older runtime lineage.

- START used to cancel grid loading can no longer leak into the next
  menu as an exit request. Free Run and allocation failures use the
  same input handoff.
- The garage supports Cancel in parts and paint dialogs. Profile names
  render as literal text. Cleanup after failed profile creation is
  restricted to the empty directory created by that attempt.
- Audio shutdown checks for worker completion before releasing resources.
  Repeated identical pause states avoid unnecessary writes.
- The frame pipeline transfers only HUD transition state between slots.
  Boost ordering and collision resets avoid full-size temporary buffers.
  Expired scenery objects invalidate the relevant cached views.
- Quick Race uses the original traffic and grid draw order. Race traffic
  gates now account for direction and previous encounters. The visual
  clock follows elapsed frames. Drag results handle retirement timing
  at the finish and its effect on rewards.
- Regression tests separate pause and the finish fade, and report missing
  telemetry without attempting to read it.

## Verification

At c94b5287, the Windows desktop traffic comparison matched 4,781 aligned
samples from events 83 and 98 against the corrected reference, including
speed, RPM, distance and height. The finish tests covered 10 combinations
of normal finishes and injected terminal states. The launch checks also
compared Quick Race traffic and player grid order with the PC reference.

At c94b5287, host validation with the PC fixtures passed 433 default
and 436 Release cases across the initial runs and explicit repeats. An
intro timeout, the horn test and a texture-test scratch path rejection
were rerun successfully. No retail test was skipped. The VitaSDK build
used gameplay settings with a locally prepared shader cache.

The new gameplay VPK passed archive, application ID and version checks.
A separate silent Vita3K installation using the new data folder completed
all three intro clips and reached the title screen.

## Building from your PC copies

At 4cc1a2da, the Windows builder tests covered input selection, ambiguous
archives, a console disc, invalid executables and keeping useful conversion
reports after a failure. The same code ships in all three repositories.
Use the test script in builder/ to rerun these checks.

The donor path was exercised with a directory and PC archives. For ISO
coverage, a local test image containing the required installed PC files
was read through 7-Zip. That test does not cover original installer CDs.
The selected Underground files include the loading sprites in GLOBALA.BUN.
An earlier allow-list omitted this bank and the Vita smoke test caught
a failure between the opening movies and title. The current builder
checks the bank before staging the SD tree.

## Independent checks

At 99c10a3, the snapshot matched the independently reviewed runtime and
tests at 300fe4a8. Repeated Windows runs exposed a stack overflow in the
race session test. Its large session fixtures now use heap storage.
The game and stack limit were unchanged. The corrected executable
passed 128 successive starts per configuration.

At 300fe4a8, the desktop runs covered 433/433 default and 436/436
Release checks with the PC fixtures enabled. These totals include
targeted reruns after timeouts under load. At c94b5287, independent
full runs also passed in both configurations with the same gameplay
sources. The independent build verified VPK metadata and game settings.

## What remains to check

No new physical console run was made for this snapshot. There is no
measured FPS improvement claimed here. Recheck saves with a backup,
input response, a complete race and a return to the garage on the target
before relying on a new installation for an extended playthrough.
