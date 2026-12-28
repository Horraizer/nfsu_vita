# Vita build and local shader cache

Build the shader tool in a separate directory using the same VitaSDK
toolchain and Ninja as the main application. The tool compiles only the
nine Cg sources here, including extra variants for cutouts and materials
that use fewer textures.
It requires the owner's local libshacccg.suprx
in ur0:data, ur0:data/external or ux0:data. No system module is included.
The tool writes its log and versioned GXP files to ux0:data/nfsu.

    cmake -S vita -B build-vita-shaders -G Ninja -DCMAKE_TOOLCHAIN_FILE=$env:VITASDK/share/vita.toolchain.cmake -DCMAKE_BUILD_TYPE=Release -DDRIVE_SHADER_TOOL=ON
    cmake --build build-vita-shaders

Run Vita-Shaders.vpk once. Check vita-gxp.log for one successful write
per entry in build-vita-shaders/sources.inc, with matching byte counts.
Copy all matching vita-*.gxp files to out/vita-gxp on the PC. Ignore
older versions whose names do not appear in the current build.
Rebake after editing shaders. The cache keys use LF-normalized source.
The game and emulator load the same precompiled programs.

    cmake -S vita -B build-vita -G Ninja -DCMAKE_TOOLCHAIN_FILE=$env:VITASDK/share/vita.toolchain.cmake -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG" -DDRIVE_GXP=out/vita-gxp -DDRIVE_GAME=ON -DDRIVE_VITA2D_SOURCE=path/to/libvita2d -DDRIVE_CAPTURE=OFF -DDRIVE_BENCH=OFF -DDRIVE_MENU_BENCH=OFF -DDRIVE_RADIO_PROBE=OFF -DDRIVE_MSAA=ON -DDRIVE_PIPELINE=ON -DDRIVE_KEEP_CPU=ON -DDRIVE_SKIN=ON -DDRIVE_PREP=ON -DDRIVE_STAGE=ON -DDRIVE_POSE_JOB=ON -DDRIVE_TRACK_JOB=ON -DDRIVE_TRACK_LEAD=ON -DDRIVE_MOVERS=ON -DDRIVE_LOOKAHEAD=ON -DDRIVE_CULL=OFF -DDRIVE_MIX_TILE=ON -DDRIVE_CADENCE=ON -DDRIVE_GROUND_LIGHT=ON -DDRIVE_CITY=OFF -DDRIVE_BLOCKS=OFF
    cmake --build build-vita

Game builds require DRIVE_VITA2D_SOURCE pointing to the local libvita2d
directory containing source/vita2d.c and include. The build uses a private
copy to share depth between the world and the actors across the Quality
filter. It also fixes the duplicate depth-buffer release if present. Bake
speedreducef, speedradialf and speedf along with the existing shaders.
Set DRIVE_ART to the owner's icon0.png, bg0.png and startup.png directory.
Game data goes in ux0:data/nfsu separately. Keep private binaries, game
files and credentials out of the repository.

DRIVE_CAPTURE enables scripted input and separate nfsu-vita-test saves.
It advances six fixed steps per presentation and writes screenshots.
With DRIVE_BENCH also enabled, the game uses normal clock progression,
measures 480 race presents and writes one screen after the timed window.
DRIVE_MENU_BENCH chooses the profile and prologue route instead of
direct solo launch. The script presses Cross at boot. Do not use it to
judge startup movie playback. For regular testing use DRIVE_CAPTURE=OFF.
DRIVE_RADIO_PROBE with scripted input holds Right and then Left for ten
frames each. Check VITA_RADIO in the log for one change and one return.
For hardware measurements with this probe, enable DRIVE_MENU_BENCH too.
Do not compare timing against a run with different input.
DRIVE_MSAA applies 2x to the display only. Set it OFF for an A/B test.
The Vita default initializes six reflection faces and refreshes one
per frame. An explicit choice in the presentation options takes precedence.

Compare time on device only. GPU record is CPU command encoding time.
Swap includes queue waits. Neither is a direct GPU timestamp.

## Material checks

With DRIVE_BENCH, DRIVE_CAPTURE and DRIVE_PAIR enabled, set
DRIVE_SHADER_PAIR=ON to compare the full shader and the selected
variant on the same optimized geometry. Set DRIVE_LIGHT_CONE=OFF for
the original equivalence check. Enabling the simplified cone instead
measures an intentional change to projected light on non-cutout roads.
Keep DRIVE_QUEUE, DRIVE_COMPARE
and DRIVE_FENCES off. Check VITA_COMPARE, VITA_TARGET and VITA_WORK.
VITA_VARIANTS reports the draws using each specialization, not the
number of texture reads. The base-only road variant has neither projected
effect. It preserves the road vertex and color math for groups beyond
the conservative bounds of the lamp. Use a separate presentation run
for timing.

With DRIVE_COMMAND_PAIR=ON instead of DRIVE_SHADER_PAIR, compare the
Vita 13 main pass to the new command path. Check the display and both
auxiliary targets on every pair. The main pass can omit road groups
entirely outside a clip plane, so its index and call counts can drop.
Auxiliary work must match. VITA_COMMANDS reports prepared road plans,
rejected road groups (including the synchronous fallback), and reused
body transforms. Each body draw still owns its own uniform range.
Individual draws do not wait for unpublished entries. The renderer
cancels any remaining preparation and joins the worker before the HUD.
That final wait is included in gpu_record.

## Vita 06 frame pacing

Keep DRIVE_KEEP_CPU=ON for gameplay. OFF is an experiment using the
application CPU frequency request. The GPU clock during a race can
differ from the one at program start. Check VITA_BENCH at race entry,
VITA_LIVE during the measured window and VITA_CLOCK on a normal exit.
Never use the CPU/GPU pair requested by the build as the measured pair.

DRIVE_PIPELINE overlaps GXM submission on CPU 1 with game logic on
CPU 0. Audio output uses CPU 2. The race allows only one outstanding
frame. The renderer borrows the HUD, song and geometry until the next
join, before the streams are rewritten. The simulation pools are
separate from those streams. Pause, display changes and exit drain
outstanding work. A failure to create the worker uses synchronous
presentation. With the pipeline enabled, main thread PERF command
time only describes main thread work. Read VITA_COMPLETE for sampled
worker times and VITA_WINDOW for totals. Do not add those totals to
simulation time. The workers overlap. Compare VITA_END over identical
route, clock, driver and radio settings. The emulator checks control
flow, never the real console frame rate.

## Vita 08 rendering

DRIVE_SKIN uploads the unlit start crowd in bind pose. Use local bone
indices with the palette belonging to each material. The shader accepts
three weights. The CPU still evaluates the authored skeleton clock and
grounds the starter. OFF uses the existing CPU stream.
DRIVE_CULL walks two contiguous section ranges, joining them in original
order. The second kernel thread is only active during frame preparation.
DRIVE_BATCH groups adjacent compatible track draws in the main race view.
Repeated objects use one instance stream. Distinct meshes share a vertex
pool and keep their own clip matrices. Slot conflicts, larger meshes and
full index pages fall back to ordinary draws. The sky, illuminated road,
car materials and reflection views retain their existing passes.

For a controlled run set DRIVE_BENCH, DRIVE_CAPTURE and DRIVE_MENU_BENCH.
Compare VITA_BATCH with VITA_WINDOW in the same 60-frame groups. Joined
and instanced count saved draw calls, groups counts the resulting draws,
and skin counts crowd material submissions. Compare like-for-like clocks
and avoid reading logs during the timed window.

## Vita 09 reflection candidates and mixer timing

With DRIVE_CULL, a car cube face starts from an ordered list of section
roots for a 32-unit cell. The candidate set is independent of the main
camera zone. A larger far plane, non-square aspect or different field
of view uses the full set. The ordinary and road views have their own
filters. The cell list is allocated during track preparation.

The PCM mixer keeps the 48 kHz output, per-sample ramps, interpolation
and limiter. Within each block it accumulates consecutive samples from
one voice at a time. VITA_MIXER in game benchmarks measures elapsed
time on the simulation thread around mutex acquisition (wait_us) and
from acquisition to return (work_us). Both include preemption. They
are part of VITA_TICK sound_us, not additional frame costs. No timer
is read by the audio callback for this probe. The game mixes voices in
chunks of 256 frames inside each output block. The producer can update
controls between chunks. On the normal audio path it launches the pose
job after taking the voice lock. This keeps the higher priority job
from preempting an audio thread that still owns the lock needed by
the producer. Pose dispatch is then included in both work_us and
sound_us. Do not add it a second time. A missing mixer or inactive
output still schedules the pose job. CPU 2 runs bounded physics and
pose jobs above audio output, with a fallback to normal priority.

Outside profiling and the diagnostic panel, avoid a periodic heap walk
and formatted performance report in the middle of a live race.

Vita log output uses two bounded buffers. During gameplay the supervisor
flushes pending output twice a second and drains it on normal shutdown.
VITA_LOG dropped records queue overflow. Partial writes are retried at
the next flush. A persistent device failure or abrupt process termination
may lose the tail. DRIVE_BENCH also flushes from reporting threads after
the measured capture ends. No production timing window uses that path.

## Controls

In a race, R accelerates and L brakes. Steer with the left stick.
In drag, flick the right stick up or down to shift and re-center it
between shifts. Tap the left or right D-pad button once for the previous
or next song. Holding the button does not repeat or change lanes.
The menu still uses the D-pad for navigation.

Cross confirms or uses nitrous, Circle cancels or applies the handbrake,
Triangle changes the camera and Square sounds the horn. START pauses
and SELECT resets the car. In the garage, tap the upper left or right
corner of the front touchscreen to change the paint finish.

## Vita 10 command timing and validation

Use the prologue route above with DRIVE_MENU_BENCH, DRIVE_CAPTURE,
DRIVE_BENCH, DRIVE_MSAA and DRIVE_PIPELINE enabled. Keep the CPU setting,
radio input, shader cache and race settings fixed. Use separate builds.

- Enable DRIVE_GXM_TRACE to split the record interval. VITA_PASS sums
  elapsed microseconds over n ordinary frames per 60-interval window.
  Each pass includes setup and teardown. VITA_DETAIL counts separate
  frames (interval 6 of every 12), including timer overhead. VITA_HITS
  reports the number of samples in each stage. The batch stage includes
  adjacent candidate checks, transforms, indices and instanced calls.
  The draw stage only covers the ordinary indexed calls. Selection
  includes loop control. Report each population separately.
- VITA_BUSY compares kernel runClocks deltas between worker wakeups to
  the previous recording intervals. It includes worker bookkeeping and
  swap on the CPU side. A zero count means no usable pairs. It cannot
  measure GPU execution or attribute a wait to a specific GXM call.
- Enable DRIVE_PAIR for image equivalence. The same frame is submitted
  twice at five positions, first using the earlier scalar transforms,
  full palettes and scalar index conversion. Both renders retain the
  same MSAA, shader binaries, draw order, traffic, crowd and HUD inputs.
  Inspect VITA_COMPARE for coverage, counts, changed RGB pixels and peak.
  Readbacks can trigger pause and reload. Discard the entire run for
  timing. DRIVE_COMPARE is a separate test of the older crowd and batch
  paths and cannot be used together with DRIVE_PAIR.
- For production timing disable DRIVE_GXM_TRACE, DRIVE_PAIR and
  DRIVE_COMPARE. Use VITA_WINDOW, VITA_END, VITA_PIPE and the exit log.
  The live driver uses elapsed time. Later intervals may cover different
  positions even with identical input. Use the first stationary window
  and scene draw count alongside aggregate results.

DRIVE_PREP is enabled by default for the game. During the reflection
passes, a lower priority CPU 2 worker prepares a bounded prefix of
the immutable track list. Each pass consumes only published entries
of this frame. A late, unavailable or failed worker leaves the normal
path active. It cannot access GXM or publish beyond 2048 entries.
The frame guard cancels and joins outstanding work before changing
any input. VITA_PREP counts matrices actually used by the renderer.
Use DRIVE_PREP=OFF for the same draw path without the helper.

## Vita 11 scene preparation and display timing

With DRIVE_ROAD enabled, CPU 1 computes halo placements and the wet
reflection list after the previous presentation has drained. The section
walker on that core has priority. The caller joins the road job before
publishing the result or releasing its inputs, including on retries.
Failure to start a helper uses the serial calculation. Use DRIVE_ROAD=OFF
to compare. DRIVE_INLINE selects -O3 on the Release graphics units while
retaining the existing floating-point settings.

With DRIVE_PIPELINE the next HUD and map can use a second slot while GXM
reads the first. The map history is committed once, after the dimensions
are known. Drag and drift retain the previous HUD clock and transitions.
The song and frame-rate overlays still follow the join.

VITA_SCENE counts batches of 60 scene updates after the initial frame.
Only compare their frame numbers with VITA_WINDOW when every interval
has exactly one update. Times are means in ms. The cull group includes
vehicle placement, shadows and lights up to the end of the visibility
walk. The scene total also covers work before the first stage timer.
Road is a child of combine. With DRIVE_ROAD alone, road includes the
remaining wait for the road worker. With DRIVE_PARALLEL_SCENE, the road
worker may write the particle suffix while the main thread fills the car
prefix, records cube faces and selects local lights. The car group then
includes fx and the join before the first read of the particle suffix.
In the serial fallback, fx remains part of combine.

DRIVE_SCENE_LEAD carries up to half a display period of late wake time
into the next live wait. Pausing, resuming or changing the presentation
resets that carry. Recorded steps keep their own timing. The first low
reflection capture initializes all faces before the next partial refresh.
When the vehicle alpha pool is busy, Vita can group up to six nearby
similar puffs per car. Tire smoke and both rough-ground dust layers
use three separate groups. The vehicle alpha count includes other
particles, but only those three effects are eligible for this visual
approximation. Isolated puffs, water and sparks keep their separate quads.

To reduce overdraw, dense wheel spray uses four depth bands in the existing
soft atlas. The nearest three use a depth clamped to the particles in each
band. Objects inside the same band can intersect the mist approximately.
The distant band keeps stencil repair. Bound each composite to its padded
projected plume. An uncertain projection keeps that entire band full-screen.
Do not rescale its contents to the cropped rectangle. Distant-only and
sparse spray retain the normal path. Particle generation is unchanged.

In Performance, nearby dense tire smoke can use the same four layers at
160x96 per layer when wheel spray has not claimed them. For distant dense
fountains only the visual stream fades to a weighted subset per emitter.
The threshold counts water across jets, with a guard for sparse emitters.
Near jets keep their individual sprites. Small static details can leave
the scene earlier in this mode; the main silhouettes stay in the scene.
Skip the Performance speed resolve below a subpixel displacement.

With DRIVE_CADENCE, the static car probe in Performance can reuse four
settled presentations or three in motion. A camera cut forces a refresh
cycle. With matching projection and bounded cumulative camera motion, the
road target can be reused three times in Performance and a fourth time
when a cube face is due. A full cube refresh, as in Quality, prevents
reuse. The existing dense mirror exception permits up to eight holds
above 300 commands on eligible frames. Motion is
compared to the last capture. A new capture resets the budget.

Both race modes request a 320x180 road reflection target, with 160x90
as an allocation fallback.
In the default batched path, the road mirror can skip distant opaque
track details whose bounds fit below nine pixels on both axes of the
160x90 reference grid, independent of target size. The main view is
unchanged. Packed geometry uses a
byte for the matrix row offset. Per-instance offsets remain floats.

World contact profiling is opt-in. Midpoint searches use just the pose
after validating the endpoint hulls. Independent scenery queries can run
on the existing mover worker. Contact publication, ordering and impulse
resolution stay serial. See the issue checkpoint for comparison methods.

The Vita race transition releases redundant front-end data before loading
the starting scene, retaining any live stream index. Under CDRAM pressure
the renderer can map a tail of immutable textures in physically contiguous
memory while keeping the geometry pool available for draw batching.

Normally the scene total spans the end of drain to presentation setup. DRIVE_SCENE_LEAD releases the
scene after its last draw and the track job join. The next scene can
then overlap HUD encoding and the display queue wait. DRIVE_CITY uses
a separate snapshot handoff instead. Both modes exclude the remaining
drain before renderer update from the scene total. The early HUD measurement can overlap command recording.
VITA_PIPE stall_us includes both waits once. VITA_PAGES wait_us is
the handoff part of that sum. VITA_PAGES us is elapsed time in the
actor capture job. It can overlap gpu_record, which includes any wait
at the split between static track and actors. Do not add those times.
Use VITA_QUEUE to compare display cadence across configurations.

## Vita 16 scene and lamp controls

DRIVE_PARALLEL_SCENE needs DRIVE_ROAD. It can also overlap crowd
animation with actor preparation using the same worker in a separate
job. The caller joins before consuming the result or retrying.

DRIVE_LIGHT_CONE selects a cheaper wet or dry fragment program for
projected headlights on solid road draws. The light texture, near
fade, far cutoff and wet reflection stay in use. The outer edge rolls
off over a narrow band and a single line approximates the two far
slopes. Cutout draws retain the original shader. Bake both programs
with the shader tool before packaging this configuration.

DRIVE_QUEUE is an opt-in single-render benchmark. It timestamps the
display-queue request and the start and return of the library callback.
The final queue drain only runs after timing ends. In VITA_QUEUE, us
sums 60 callback completion intervals in microseconds. lt25, lt42 and
ge42 count intervals below 25 ms, from 25 to below 42 ms, and at least
42 ms. prior is the part of the request delay before the previous
callback returned. tail is the remaining delay before callback entry.
callback includes any wait for refresh. These durations overlap CPU
work. They do not provide standalone GPU execution times. Reject invalid
sequences, and keep this probe off for paired images and interactive use.

## Vita 17 integrated race path

DRIVE_CITY is opt-in. The integrated path reduced the number of
commands but regressed measured display cadence. Use -DDRIVE_CITY=OFF
to return to the earlier rendering path in an existing build directory.
DRIVE_CITY uses DRIVE_GAME, DRIVE_BATCH and DRIVE_PIPELINE. Frozen
comparisons and paired draws bypass it. The ground receiver test
limits geometry only. Both light paths sample the original projector
texture. Performance uses roadlamp for the shorter falloff calculation
when DRIVE_LIGHT_CONE is enabled. Quality keeps the full light program.

Race road materials use the existing smaller texture levels for distant
samples. They share the original allocation. The upload never synthesizes
new levels and keeps the single-level path for other textures. The road
reflection target and the surface texture are separate images.

- Prepare world positions for static opaque spans at upload. Keep the
  local mesh for moved props, out-of-budget spans and secondary views.
  VITA_CITY wanted and vertices report requested and resident counts.
- The GXM worker reads cube, mirror, atlas and static records while
  CPU 2 copies mutable actors. Join both readers before releasing the
  original lists. Failed capture keeps the producer waiting until
  presentation finishes. The section and road helpers share CPU 2
  below the audio priority. GPU stream buffers still use three slots.
- Reflection lists can use a second set of indices with clustered
  vertices. The main pass always uses the original topology.
- Opaque car draws can join compatible rigid parts. Moving a part
  across another requires disjoint bounds. Glass keeps its order.

VITA_CITY static and car count draws folded into other draws. The
small counter counts tiny reflection objects skipped. reduced_indices
counts individual indices saved by the secondary meshes, including
instance repetitions. lamp_filter counts candidates rejected before
the detailed projector test. These counters describe work, not time.

## Vita 20 race settings

The game command at the top includes the interactive settings.
Use a fresh build directory to avoid carrying over diagnostic switches.

DRIVE_MOVERS overlaps eligible full vehicle updates. Other plans use
the serial path. Shared effects keep the original order. DRIVE_TRACK_JOB
uses the pose worker to prepare the next visible list. DRIVE_CULL=OFF
disables only the second section walker. Frustum tests still run.
DRIVE_LOOKAHEAD skips transforms that the submission thread has already
passed. The consumer computes a missing transform on demand.

DRIVE_TRACK_LEAD starts that job before shadows and effects when the
view has one final visibility range. It only reads the validated track
prefix. The submitter joins or cancels the job before the next use of
the frame. With the option off, preparation starts at submission.

On Vita, the mirror cache stores an oriented box per placement. The
camera tests the maximum support of the box against each clip plane.
Uncertain projections and unavailable cache storage use the original
eight corners. A moved prop refreshes its own box.

Use separate builds for queue timing and interactive play. Pass each
boolean as an explicit ON or OFF. Check the cache before packaging.
In PowerShell, quote the entire argument when passing a variable to
CMake so a literal variable name cannot enable a diagnostic.

For display timing, enable DRIVE_CAPTURE, DRIVE_BENCH, DRIVE_MENU_BENCH
and DRIVE_QUEUE together. Check the post-race menu as well. Look for
a successful frame.present.returned after race.terminal and reject a
run with RACE MENU ERROR even if the timed section finished.

## Race reflection storage

Bake the bodyf_cube and bodyf_cube_cut entries with the shader tool.
For a borrowed race scene the renderer writes into six consecutive
128x128 swizzled RGBA faces. The seventh region holds scratch depth.
Use mipCount zero here. A positive count changes cube face stride even
with the minification filter set to linear. The face projection follows
the order and sign conventions in bodyf.cg. Showrooms and allocation
fallbacks still sample the 2D atlas. Existing caches need all updated
bodyf variants. No game assets need to change.

To check a new device build, compare a held camera with a reference
atlas for the same frame. Check all six directions and both derivatives
with a swizzled gradient. Count display callbacks on a separate timed
drive without paired draws or finish calls between frames.

## Launch and distance work

The Vita mover worker can run eligible built-in countdown and drag
steps. The shared gearbox sequence and contact publication still use
the ordered physics phase. Horn changes and music requests still go
to the mixer. Idle input polls skip the voice lock.

For a normal racing camera, small static track objects can be omitted
past the main view detail distances. The nearest extent of the complete
instance decides. Movable props, large structures, cars, reflection
captures and physics retain their previous treatment. Detail transitions
can still be visible on long straights.

Check display callbacks with a normal timer and without screenshots.
A fixed-step state comparison measures consistency. Capturing images to
storage during a drive can invalidate both sound and display measurements.
