# Vita optimization notebook

Issue 342. Owner priority: finish Vita first. No Switch experiment is
scheduled. All measurements here belong to Vita unless labeled otherwise.
The companion 342-vita-d16.md checkpoint indexes the individual sessions,
raw evidence, rejected trials, validation and device state. Artifact paths
below use D = out/342-vita-d16 and R = X:/Games/nfs/vita-d16.

## Recording a change

Add the date, commit, problem, operation removed, condition for reuse,
fallback, scenario, before and after, inputs held equal and a failure case.
Preserve unsuccessful trials. Record the hardware and clocks. A computed
byte count cannot answer a timing question. Treat a benchmark that
returns to the menu without displaying the selected race as a failure.
Use identical event, car, upgrades, traffic, camera and route for timing.
Keep device logs separate from Vita3K and host results. Report loading
time separately from CPU preparation, GPU work and display cadence.

### Per-step record

- Identify the commit, parent and build flags. Record the suspected
  bottleneck, the operation changed and where the old path remains.
- Record the exact device or emulator, clock, route, car, installed
  parts and starting state. Compare the same markers on both builds.
- Link the raw result, record the delta, check failures and state
  keep, reject or investigate. If a group was measured together, do
  not attribute the group's gain to each individual change.
- For later Switch work, identify shared code already in use and any
  Vita-only guards. State the visual, memory and input risks and the
  smallest repeatable comparison. Leave results empty until measured.

The index includes all commits from e541b81 (exclusive) to d9176d3
(inclusive), in chronological order. Use the same range with the next
code head when refreshing the CSV. A commit is not necessarily a speedup.

## 2026-12-22 UTC - Vita 259 release the showroom on Quick Race launch

At d63da5679471, the 258 CDRAM fix still works. The next failure
is a CPU heap allocation inside track streaming. Quick Race stopped
the renderer but retained the room through both the frontend scene
and the entry reference. Drain jobs and renderer before using the
same release path as Underground. Reset preview identities, and
restore the selected ride before drawing the returning menu if the
showroom is absent. A setup exception must still restore the title.
This trades a showroom reload on return for heap headroom while racing.
No changes to track sections, texture detail, traffic, AI or Switch behavior.

Regression route on PS Vita at 333/222 MHz with the optional BMW:
1. On a test profile open Underground with a Civic, map near event 10.
   Back out after the map preview starts. Enter Quick Race, Circuit.
2. Select National Rail forward, two laps, Hard, traffic 3, opponents 3.
   Move right from Skyline to BMW M3 GTR. Verify the preview and launch.
3. Check the actual track, M3 flag, three opponents and post-GO frames.
   A car label or a return to the main menu is insufficient.
4. Repeat with quick BMW, Golf, BMW input. Leave the race, verify the
   selected BMW after returning, and launch again without restarting.
   Check the menu after the second exit. Inspect logs for stream and GPU
   failures even when the app returns a successful exit code.

Keep. Reproduced the owner section error on 258. At the same pre-grid
marker the 259 probe used about 43.6 MiB less live heap. Reached driving
in the single case and both repeated starts. See R/342-quickbmw259.
Use tests/switch_frontend_profile_tests.py for lifetime ordering and
negative controls only. Hardware is required for memory pressure.

## 2026-12-22 UTC - Vita 258 fragmented CDRAM on menu swaps

At d68e9e45dccc, keep the one-block fast path. When a larger
atlas sits between free regions, aggregate free pages cannot predict
whether a replacement car fits in one region. The old splitter chose
an empty texture suffix if total space looked sufficient, then tried
the entire upload in scarce general memory. After a failed reservation
try smaller primary blocks at distinct page sizes. Move whole immutable
textures only. Prefer a second CDRAM region and retain the physically
contiguous fallback with its own page size and system reserve. Release
partial allocations before retrying. No texture, draw or mip changes.

Keep. On the same Vita at 333/222 MHz, Quick Race with the optional M3,
the old probe failed after Skyline. Both BMW swaps in the new probe
used two CDRAM regions, with the same free memory before each load.
The separate grid run showed the BMW after GO. No speedup claim.
Use nfsu_texture_tests for the synthetic fragmented allocator and
out-of-space cases. Raw results under R/342-quickbmw258 in old-device.log,
fix-device.log and grid-device.log. This is a Vita GXM allocation issue.
Do not apply this allocator to the Switch renderer.

## 2026-12-21 UTC - Vita 257 Performance presentation timing

At a5f8ef05 over 311e65d2. Hardware and commands are in
R/342-asphalt256/342-cadence257-validation.txt. See cadence257.html
alongside it for display timing and the two pairs of images. Keep the
owner's lamp texture, road mip levels, native screen, MSAA, larger
road target and Performance speed blur from 256. No Switch change.

- Compare gas12 and gas12b with edge257, edge257b, edge257c and
  sprintproof257. Same Hard sprint, stock 240SX, traffic, three AI,
  throttle after GO, full HUD and audio. Read differences between
  adjacent display callbacks. Do not infer frame time from a game timer
  or from diagnostic readback. The cars follow slightly different paths.
- The earlier split257 controls reduced main work by isolating the track,
  actors, particles and auxiliary passes. Reducing the scene pixel count
  alone did little. Reject actor snapshot copies (lead257), stripping cars
  or dropping the whole reflection. No per-effect FPS claims from the
  combined change. probe257 identified several distant water jets in the
  same view. Counting each one separately missed the aggregate cost.
- Count non-additive environmental water across all jets. Assign a stable
  emission phase per child for rendering only. For dense jets gradually
  replace distant siblings with a wider, opacity-weighted sample. Retain
  sparse sources and any jet missing its eligible live sample. The
  missing-phase case has a private host fixture 342-cadence257-guard.cpp.
  The guard257 distance still showed a late hitch in the sprint. Keep
  the edge257 distance. Close spray, particle motion, RNG, vehicle water
  and other environmental effects retain their own paths.
- Reuse the depth bands for busy tire smoke only if wheel spray does not
  occupy them. Skip a subpixel speed resolve. Cull small static details
  earlier in Performance. This can make distant detail changes visible.
  Stagger partial cube and road captures under a motion bound. Reuse
  can cause lag in reflections. Full captures remain unconditional.
- Validate the grid separately with startproof257. For National Rail use
  waterproof257, two scripted wet entries in free run with nitrous.
  Keep canal257 out of comparisons: its display interval count was invalid.
  Compare the intermediate quality257 control against quality256 for
  the intentional Quality frame cap. These are short route and launch
  samples. They do not cover the rest of the campaign.
- Future Switch checks: profile overlapping alpha sprites before testing
  weighted jets or depth bands. Check temporal changes in the mirror
  separately. Vita timings cannot predict docked GPU cost.

## 2026-12-21 UTC - Texture filtering and projector cost, Vita 256

At a60c5d34 over 49b1daa6, followed up on the physical 255 comparison
below. H = R/342-asphalt256. Inputs, flags, raw queue histograms, clock
readings, checksums and the host test record are in
H/342-filter-validation.txt. H/filter.html compares the Switch reference,
255 with the full projector and 256 on the same simulation steps.
Use the underlying Vita files at native size for texture detail. The
downsampled Switch capture is a reference for lighting and framing only.

- The base upload already reserved the source chain. For shared wet road
  resources, swizzle and enable a bounded prefix of the smaller authored
  levels at load. No new file read or texture allocation. Do not create
  missing levels. Stop at the last complete payload before the small tail.
  A shared resource can affect mirror draws too. Keep non-road textures
  on their original single-level path.
- The softest bias removed too much distant detail. Retain the sharpest
  tested bias. Check the near road and markings as well as distant
  contrast. The contrast statistic is spatial, not a temporal alias score.
- Restore the projector sampler. In Performance use the precompiled
  roadlamp falloff. Keep the full projector in Quality. Restricting
  receivers by geometry is independent of the shader. Do not halve the
  mirror again. That control did not address the sprint slowdown.
- Compare full and optimized lighting at the grid with HUD, audio and
  opponents. The route pilot stays slow. Repeat the sprint with throttle
  held after GO and the same steering policy. Compare equal presentation
  counts and check speed. The runs can diverge spatially. Never use the
  screenshot or instrumented pass timing as an FPS trial.
- The Olympic Square grid recovered its previous cadence. The sprint can
  still miss refreshes. In profile12, the main scene dominates command
  recording even in windows with many particles. Next measure the CPU
  cost of constructing ordinary draw batches on a fixed high-speed
  packet before changing reflection resolution. Do not count renderer
  thread wall times as GPU execution time.
- Switch is unchanged. Check the Switch sampler and upload before porting
  anything. Its existing road mip selection and projector are the reference.

## 2026-12-21 UTC - Wet road and projected light on Vita 255

At 08ad941f, compared physical Switch cfd2e638 and Vita Performance on
Olympic Square. Use H = R/342-asphalt256. See the asphalt256 checkpoint
and H/342-asphalt256-evidence.txt. The brightness rectangles are shown
in H/asphalt.html. Match the camera and look at the same road patch with
and without reflections. Compare mirror pixels directly on Vita. This
separates the projected headlight term from the texture alpha mask.

The two-lobe ground approximation lights too much of the far road.
DRIVE_LIGHT_CONE=OFF reuses the full projector and light texture. The
large brightness error drops in each patch. Do not brighten or darken
the reflection term. Vita still lacks the Switch world mip filtering.
The smaller mirror trial did not recover the missed refreshes. Retain
the existing mirror. The real-time grid used the route driver, HUD,
opponents and Performance blur enabled. The low speeds left blur inactive
in the sampled frames. It is not the fixed-step camera
capture and has small timing-dependent deviations in vehicle positions.
The optional VPK is a local configuration. Keep the original as fallback.

## 2026-12-21 - Preparing track and grid on Vita 255

At 01b2da74 over b73dfcf9, see the
[hardware record](https://git.accad.pro/murzintsevav/nfsu-switch/issues/342#issuecomment-10144).
Use H = R/342-load255 and the controls in R/342-load254. The matching
logs, H/342-times.csv and H/342-validation.txt describe each variant.
All times here are seconds on the same physical Vita at CPU 333 MHz,
GPU 222 MHz and 2x MSAA. The endpoint is the first frame submission.
Start at run entry for all three columns. The last column allows five
seconds of simulated selection time before entry. The game adds no delay.

| Scenario | Previous or disabled | Immediate | Five seconds ahead |
| --- | ---: | ---: | ---: |
| Event 1 stock 240SX Hard | 31.845 | 28.942 | 24.616 |
| Event 1 level 3 Medium | 34.040 | 30.869 | 26.881 |
| Event 12 stock 240SX Hard | 44.847 | 41.557 | 37.669 |
| National Rail free drive | 27.996 | 26.646 | n/a |

- Controls are stock1, the final1 pair, sprintOff and the final45 pair.
  Immediate cases are cold3, tune3, sprintCold and free3. The last
  column uses fast4, tune4 and sprintMap. Samples are individual runs
  except the two control means. Count the five seconds separately for
  total elapsed work. Do not use map3 as the five-second case. It also
  overlaps startup art. None of these cases measures live menu input.
- Start one cancellable CPU job after a stable map selection, on briefing
  or at race entry. The foreground reuses the validated tables, decoded
  road and contact world. The worker finishes the immutable section
  selection, geometry, textures and scenery while the live grid resolves
  the final player, difficulty, rivals and traffic. Join before handing
  the scene over. No GPU commands, save writes or RNG on the worker.
  Match root, event, tournament round, grid mode and backing set. Quick
  Race can override laps, so it does not borrow a campaign course.
- Reject trial1. Aborting under transient heap pressure caused duplicate
  work. Waiting until the scene consumer (cold2) also held up the merge.
  Resume as soon as scratch memory is released. Cancellation releases a
  waiting worker, and a failed thread start never runs on the menu thread.
  Fault4 forced an exit between course and table publication. The weak
  reference expired before rebuilding the road. The fallback completed.
- Compare off4 and double3 by pass. The latter first cancelled a different
  selection. The second starts used the session city index and took 30.977
  and 27.427. The start camera and GO marker changed between passes in
  both versions. Section bytes and counts, car levels, rival setup, start
  markers, payload sizes and upload totals matched by pass. These checks
  say nothing about pixel equality or all routes.
- The grid can take longer in isolation. In event 12 its marker moved
  from 11.550 to 17.223 with concurrent readers even though the first
  submission arrived earlier. Avoid adding overlapping load intervals.
  For Switch, first compare serial and parallel reads with unchanged
  visuals, monitor memory pressure and map input, then test cancellation,
  different rounds and a second start. No Switch behavior change intended.

## 2026-12-21 - Race loading on Vita 254

At 287708d0 over e026b1b1, see the
[hardware record](https://git.accad.pro/murzintsevav/nfsu-switch/issues/342#issuecomment-10140).
H = R/342-load254. CPU 333 MHz, GPU 222 MHz, 960x544 with 2x MSAA.
Use the H/342-validation.txt protocol, the per-probe folders and the
matching *-device.log files. H/index.html links all launches. The
diagnostic builds use DRIVE_CAPTURE, DRIVE_BENCH and DRIVE_QUEUE.
Production disables all three. The stockbase1 label says 254 because
the test harness used the new title tag with the three old source paths.

- National Rail free drive, stock 240SX. Compare base45 and base45b
  with final45 and final45b. Mean entry to first frame submission fell
  from 31.921 to 27.996 s. In fast45 change only material resolution.
  Use the original resolver once per valid hash and immutable region,
  including negative and ambiguous results. Ignore invalid slots in
  the map and release it before moving textures. A real zero hash can
  follow an invalid slot. See nfsu_track_tests. The matched preparation
  means fell from 3.906 to 0.991 s. This is shared code in this checkout.
  First candidate to retest on Switch. Check temporary allocations,
  ambiguous claims and first-use texture order with both ownership modes.
- On Vita only, form the complete vertex color before the GPU store.
  Avoid reading a just-written color through an uncached pointer.
  Compare fast45 and gpu45. Mean initial upload in the two end-to-end
  pairs went from 2.946 to 1.832 s. No change to layout, channels,
  normals or draw order. The host harness compared the extracted loops
  for opaque and nonopaque mesh and track inputs. A different renderer
  needs an independent readback and timing check on Switch.
- For the Vita city walk, align the read window down to 4096 and reduce
  read-ahead from 128 to 32 KiB. A sparse cold directory competes with
  car I/O. Retain the full walk, bounds checks, session key and fallback.
  The extracted walker in H/342-load-compare.cpp matched every entry
  across five city files and INGAMEB. The largest city needed 43.38 MB
  instead of 56.89 MB, with more read requests. Do not assume the same
  choice works on another card. Check child headers crossing a window
  boundary, a final short read and the cold and warm starts separately.
- Event 1, grid with three rivals. Compare base1/base1b, city1 and
  final1/final1b. On the Medium level 3 setup the grid stage averaged
  11.348 to 10.556 s. Entry to first frame went from 36.019 to 34.040 s.
  One stock Hard pair, stockbase1 and stock1, took 33.811 and 31.845 s.
  These small samples do not establish a city-wide loading guarantee.
- Switch archive only. Use canal-ab-d14 from split-fx-d12 for National
  Rail (720p, metadata through render templates). Use dec10-all1080
  from race-radio-d9 for event 1 (1080p, metadata through session start).
  Compare the same marker within a row. Neither archive measures the
  whole entry interval. No new Switch result. Never add overlapping
  phase durations or compare the full Vita time with a partial Switch one.

## 2026-12-21 - Performance road resolution and spray bounds

At 0c74bc56 over 98f92f8a, B = R/342-compare237/settings248/index250,
P = B/road252, S = B/spray253. Version fd226591 only changes the
VPK metadata. Same executable. PS Vita hardware at CPU 333 MHz and
GPU 222 MHz. Native 960x544 with 2x MSAA. Use an isolated profile,
full HUD, 240SX with level 3 performance and fast Performance blur.
Use DRIVE_BENCH, DRIVE_CAPTURE, DRIVE_QUEUE for the probes only.
Instrument the display callback, count intervals of at least 25 ms
and check that one callback with one wait corresponds to each sample.
Read S/index.html, the individual *-device.log and same-name PNGs.
These are separate runs with the same button schedules. Time and poses
can vary. Capture the last frame after the measured intervals.

P/start160, P/canal160 and P/hold160 are the old Performance road
resolution. P/*320 uses only the larger road target. Keep the 160x90
allocation fallback, original reference culling grid and refresh policy.
Use the race environment flag so the normal garage keeps its old cost.
The two approaches use the National Rail free run via event 45, no
traffic, roadside poses from wet73. Boost at approach steps 36..145
and 36..257 respectively. Both 320 runs missed refreshes in the same
patch of spray, including after the shorter blur envelope had faded.

At 0c74bc56, on this Vita, the short and held runs went from 3 and 2
long intervals in 720 each (P/canal320, P/hold320) to zero (S/fullshort,
S/fullcrop). The separate S/default rerun with the filter disabled
after reading probe settings had zero in 720 as well. Check WATER alpha
and both, because CHECK248 prints before this override. Race 1 with
three opponents and boost from 335 through 439 went from 1 in 480 to
zero (P/start320 and S/start). That dry start is a control, not evidence
of a gain from spray clipping. These runs do not establish all-track FPS.

S/light reduced the 224x128 layers to 160x96, with one long interval.
S/tile and S/short reduced them to 128x64, with none. Reject both
resolution changes. S/crop added bounded composition to 160x96. It had
no misses and differed from S/light by at most one channel value in
their comparable final capture. S/fullcrop restored 224x128. Keep this
version. The front and back depths, far stencil repair, four bands,
coverage and particle input stay the same. Only composite the padded
rectangle of each band and map the original atlas coordinates. Fall back
to the complete viewport on any uncertain projection. S/bounds253.cpp
checks the extracted projection, padding and UV expressions with
synthetic billboards. It cannot substitute for GXM testing.

For Switch, first check whether the composite already uses projected
coverage. Preserve its occlusion logic, test near-camera crossings and
compare both directions at docked resolution before considering a port.
This change only affects Vita.

## 2026-12-21 - Session directories and Performance resolve

At 19020b68 over ecf71816, B = R/342-compare237/settings248/index250.
These trials use the paired Vita, normal CPU (333 MHz), GPU 222 MHz and
the same 960x544 2x display. Restore clocks and the installed binary
after each probe. Use only R/NFSU-Vita-251.vpk for this handoff. Earlier and diagnostic
packages in B are not for installation.

At a3ec0557 the on-disk experiment avoided the scan across launches.
Rejected: changing a mesh hash or scene outside the sampled windows
can preserve size and timestamps. Never publish a saved offset list on
this evidence. Also, scene.load already consumes some directories.
Do not wait unconditionally before scene.load, or unconditionally after it.

At ecf71816 reuse only the validated pre-order walk for this process,
including duplicate entries, table order and aligned solid hashes.
The worker joins at the first STREAM request, or after the scene if
there was no request. A miss or allocation failure keeps the live reader.
Compact records have a shared cap and eviction. No retained file handles.
The asset installation must stay immutable until the application exits.
Timestamp and sample checks are additional guards, not proof of identity.
Exercise nfsu_vita_city_cache_tests and nfsu_vita_city_cache_retail;
inspect B/prologue-device.log LIVE250 for the independent on-device walk
and B/drift-device.log for early consumers. The cache does not remove
the first scan. Drag and free drive skip this worker.

B/session/times.txt compares the authored grid for event 1.
Pair gridref-device.log (old path) with session-device.log (RAM warm).
The latter primes the index before race entry. Never subtract raw
end_us values across these runs. Measure enter_ms for the race session
and subtract the first loading presentation from the first completed
draw for loading-screen time. The simulated repeat seeds the live index without running a preceding
race. It is not a profile-to-profile timing.
The no-intro trials in B/../blur60/index are not career measurements.

At 19020b68 the 60 Hz Performance toggle defaults off. When enabled
it resolves once after the actors and before HUD / music card. This
filters cars and glows too. No world depth needs to survive a scene
boundary. Keep the original multi-pass order and forced depth store
and load for Quality. Preserve the no-target and disabled path.
Do not infer independent GPU timings from CPU recording and swap.

Compare B/session/blur.csv with B/final251/windows.csv. Test the
same 240SX L3, event 1 opponents, start scene and scripted throttle
and boost. Copies are separate launches. World positions may differ
as the engine advances with elapsed time. The window ending at 420
has sustained boost and a loaded grid. The earlier solo run masked
the cost. In copy, the same split keeps depth and samples just once.
In late, the four-tap resolve runs after the actors without the depth
round trip. Check record, swap, max and over20, not only mean FPS.
The 30 Hz trial covers a longer elapsed interval for the same number
of presentations. Compare the 60 Hz rows with each other. Swap time
includes scheduling and refresh waits. The mean per-frame record time
differs by a fraction of a millisecond between off251 and fast251 here.
This is not the isolated cost of the fragment shader. Pair the first
complete scene after the same load screen for load comparisons.
The benchmark measures only the beginning of a race, not the channel,
a complete lap or all events. A matching frame rate does not establish
pixel parity. The 60 Hz mode is intentionally an approximation.

Possible Switch follow-up: check whether its loading path already
shares the BUN directory. The depth tradeoff is specific to the GXM
render path. Do not move Switch actors into the filter by analogy.

## 2026-12-21 - Optional single pass at 60 Hz and city indexing

At d02a8459 on 9c6a6536, Performance has an opt-in radial pass. Read
four samples directly from a native world target in CDRAM. Approximate
the sum of the two radial displacements, modulated by the blend amount.
Reuse the radial shader with the display sample count. No half targets,
separate composite, actor blur or HUD blur. Keep the full Quality path.
The extra CDRAM allocation is optional and limited to the Performance
effect. On allocation failure the race renders without the effect.
Hard edges can show duplicate contours, especially during nitrous.
This is an approximation. Do not use the 248 full-filter pixel result
to claim equivalent output here. Switch keeps its existing stages.

A = R/342-compare237/settings248. B = A/blur60. See B/delivery/progress.txt
for the Vita CPU/GPU clocks, script, improvements and caveats. At the same
event 1 starting grid and tuning, compare the final three VITA_WINDOW
intervals in A/perf1-device.log, B/perfblur-device.log, B/fastblur-device.log,
B/oneblur-device.log and B/delivery/valid249-device.log. The full and
two-pass options missed refreshes. The single pass kept up on this
short sample. Check the worst interval too. Overloaded runs advance by
different amounts in world space. The final build was exercised by
reading a preference from the menu probe. Measure the channel and busy
starts before making a wider performance claim.

The diagnostic PASS249 loops after the measured interval synchronize with
the GPU. In the same CDRAM case compare passes=1,2,3,4. The passes=0
control still includes the full-screen composite. It is not blur off.
These times exclude world production, normal GPU overlap and actors.

B/index/control.cpp and overlap.cpp differ in when the loading thread
joins the city index worker. Pair INDEX249, VITA_LOADING enter_ms and
the first VITA_COMPLETE in the corresponding device logs. In the latter
trial the index job overlapped scene loading. The wait almost disappeared
but both readers slowed down and only a fraction of that time came off
the first frame. Do not infer a general speedup from one pair. Neither
probe changes the game VPK. The next candidate is reusing the immutable
directory with a verified asset identity and the existing fallback. Keep
chunk order, duplicates, camera headers and per-session handles distinct.
A zero early stream hit count does not imply the finish camera can omit
the index. These changes are Vita-specific.

## 2026-12-21 - Vita 248 race quality and filter order

At 6444e9d4 on dc4184dc, keep the 60 Hz Performance path as default.
Do not allocate speed-filter buffers for that path. Keep the staggered
environment and smaller wet road target. In Quality, pace race frames
over two refreshes, update all six cube faces and the larger wet road
target every frame. Keep the native display and MSAA. The menu is not
paced as a race. Quality still uses the Vita lighting and particle paths.

Reject the trial with overlaid blur on the complete scene. PC 409580
filters the world ahead of actors. Preserve display depth for the
following cars and draw HUD last. Reduce the world and ping-pong two
radial passes on the GPU. Composite at full resolution. A failed filter
target allocation releases partial resources and keeps normal drawing.
The game build now requires libvita2d source to expose its depth surface.
A single depth release must work as well as the older double-release
source. See A/depth248. There is no per-frame CPU readback in the game.

At this code tip, A = R/342-compare237/settings248. On the paired Vita,
event 1, 240SX, level 3 performance, same throttle script and clocks,
compare q4-device.log with perf1-device.log using VITA_END, VITA_WINDOW
and the reflection masks. Same presentation count covers different
elapsed times and parts of the route. Treat these as short cadence checks,
not an isolated GPU cost or a guarantee across races. Do not time q5
or gpu1 as the diagnostic build also captures buffers. Check q3 for
manual shifts. The initial scripted pedal had to be released once to
clear the controller reconnect guard, which remains enabled.

For filter accuracy, take the pre-filter world in A/gpu1src.rgba and
the result in A/gpu1.rgba at the same diagnostic presentation. Feed
the former to speed_blur_reference with the camera velocity recorded in
A/pixel_check.cpp. Compare RGB only. See A/progress.txt. The actual
Switch scene split already precedes actors. Do not transfer Vita frame
pacing, buffer sizes or GXM code to Switch. Next hardware comparison
should hold viewpoint, NOS duration and camera velocity constant.

## 2026-12-20 - Private 247 catalog and local race timing

At 20c00674 on e294ce35 and Switch 8a637ebb on 8a3926ea, replace
repeated scans for a single part and validation of purchased keys.
Build sorted record indices at catalog load. Keep database order for
equal names and apply car fitment and source-slot rules on lookup.
Wheel ownership uses family keys. An absent key is still invalid.
Filter slots before looking up each candidate. The catalog owns the
table and offsets survive preview copies. A catalog rebuild must
rebuild both indices. Trade-off: allocation and sorting during load.
Measure peak live catalog copies on the device before assuming a
startup gain. No rendering change.

At those commits, desktop Release, same retail catalog, five interleaved
before/after runs per port. See R/342-compare237/audit247/bench.cpp and
bench-results.txt for inputs, ordered digest and medians. The first
timer covers lookups. The second includes inventory construction and
profile validation. No device clocks or gameplay FPS measured. Keep
on both branches. Replay rim changes, layer replacement and reopening
the garage with owned parts when measuring on hardware.

At 4d5a66a5 and Switch a9f5c3dd, local checkpoint timing uses the
already loaded road lines rather than another track read. A map
failure rejects the local road loader, so keep the route sweep. Check both
directions and independent pad timing in gap-*.log and duo-*.log.
Switch also reuses the HUD archive and font data described below.
The Vita parallel loader is specific to Vita and did not move.

## 2026-12-20 - First race frame and world readiness

Private Vita code 651b5523, 1be1691e and 881882fa. Test-only fixture
storage e3450691. See J = R/342-compare237/sync245. No Switch change.

- Reuse the INGAMEB bytes and parsed texture descriptors for the dial,
  countdown and boost layers. Copy the lap fonts before releasing the
  language pack. The previous path read one language texture pack again
  and reopened the same gameplay archive as many as three more times.
  The drag-specific path retains its original font loading fallback.
  Compare J/hudold.sha256 and J/hudnew.sha256 for 73 host atlas variants.
- At 651b5523, start HUD loading on CPU1 in parallel with audio. In
  J/timed/device2.log the time spent in audio grew and largely offset
  the overlap. At 881882fa dispatch at the end of the start-camera
  callback, after the world images are released and before the brake-held
  grid is settled on CPUs 0 and 2. No camera means dispatch with audio.
  Read the boost flag and track on the caller thread. One job maximum,
  join on exit and cancellation, discard partial data on failure, retry
  serially. Thread creation failure runs the work on the caller.
  Watch peak memory on large cities. The end-of-run heap is not a peak.
- Simulate the elapsed world-ready interval underneath the load screen.
  Sample once from completion of RaceRun::start to the pre-scene gate.
  Preserve the minimum hold and the authored countdown. A sample above
  60 s is rejected. No frame is skipped to catch up and I/O is not
  slept through again. No per-track or per-car time adjustment. Replay,
  fixed captures, A/B, network and extra human inputs keep their fixed
  policy. See J/modes.log and nfsu_race_session_tests. This is a local
  readiness signal, not a reimplementation of the GC streamer. Short
  suspensions during the sample have no independent pause measurement.

Historical device comparison at 881882fa: actual Vita, 333 CPU / 222
GPU MHz in the live logs, MSAA 2x. Three separate private capture
launches, one per variant. Same order, disposable Hard Civic profile
without upgrades, same seeds, start cameras, three rivals and inputs.
J/control, J/timed and J/grid each contain device2.log. Use S181 begin
to sync.first and SYNC245 GO. At 881882fa the first submitted race frame
in events 1 and 12 was earlier than control by 1.91 and 1.54 s. First
frame excludes the previous menu transition, loading tip and display
queue delay. See J/vita.csv for all intervals. A lone live-mode sample
in J/control/device.log had no rivals and was excluded. Both measured
starts in each variant passed motion and shutdown. No full race or
steady FPS conclusion. Event 12 had the same actor roster and start
scene. The independent PC host reproduced its 12 XY positions to log
precision from the same seed and measured interval. See J/pc-grid.
The largest remaining phases are vehicle grid loading and section
reading/merging. Measure them separately before altering fidelity.

Switch candidate: verify byte reuse with the same HUD atlas corpus,
compare first-frame timing and peak memory, then decide whether a
worker helps under that platform's SD and CPU scheduling. Keep the
current halo and MSAA policies. X = R/342-compare237/traffic241.
Use paired blocks from X/mirror241.csv to investigate command reuse
on reflection refreshes; no graphic quality change was measured here.

## 2026-12-20 - Vita 237 player geometry and Stadium

At 90a16bd, D/342-d16-console242..247.log and R/342-compare237/hardware.csv.
Vita CPU 333 MHz, GPU 222 MHz in motion, MSAA2, temporary stock Civic.
Use grid.begin to loading.end, not process launch. Original test 242
to final test 247 on event 1 measured 32.46 to 31.97 seconds. On 21
use 243 as control because 242 held gas at connection. Measured 26.28
to 25.59 seconds. Stadium round three, 243 vs first 247 window, 34.75
to 33.98. Run order and card reads vary. The isolated player input
phase fell from about 0.78 to 0.21 seconds. These are single samples.

- Keep the original complete player geometry already read for collision
  only during this grid load, capped at 6 MiB. Consume through the same
  path check as the prefetched opponent body. Skip the discarded camera
  inspection path only when live grid contacts are provided. Ordinary
  body loading remains the fallback on misses and add-ons.
- Reject the trial concurrent course setup (243), extra texture prefetch
  and expanded parallel contact search (244), split traffic movers (245)
  and additional compiler inlining (246). No durable timing advantage.
  Position/speed samples do not certify every simulation state.
- On 247 the event 1 start has zero missed refreshes in 1076 measured
  intervals and 21 has two in 2719. Stadium straight and guided starts
  miss 26 and 46 refreshes. Sample 1321 on the guided start spends
  17.82 ms in simulation, including 9.41 ms on pairs and 3.81 ms
  moving traffic, versus 3.71 ms in command recording. No clock increase.
- The general route backing change affects the shared loader. The
  player I/O reuse and path skip are Vita-only. Switch retest should
  cover both Stadium directions, startup section identity, 48 MiB
  ceilings, add-on fallback and a reference frame before porting I/O.
  No Switch gain inferred. No Switch binary changed.

## 2026-12-20 - Vita 236 garage and loading

At cf85141 (private parent cd6d291), D/342-d16-console236.log
and D/342-d16-console237.log. The first uses the prefix refactor
without the additional cache and concurrent variant work. The second
has both. Hardware Vita, CPU 333 MHz and GPU 222 MHz during the race,
MSAA2. Temporary menu and stock Civic, game assets unchanged. Use the
G236 records for resolve + scene build + upload, in microseconds.
The cold comparison rebuilds the entire preview bank, as opposed to
clicking between already resident choices. This is a scripted route,
not a measurement of every interaction on the owner's car.

| Bank including base | 236 full (s) | 236 reuse (s) | 237 reuse (s) |
| --- | ---: | ---: | ---: |
| Bumper, 3 rides | 2.723 | 1.379 | 1.087 |
| Paint, 11 | 2.799 | 1.410 | 1.330 |
| Decals, 5 | 4.058 | 2.713 | 1.666 |

Keep the base scene, immutable source and GPU prefix only while the
installed signature and owner agree. Drain before retiring extra banks.
A transfer, source mismatch or failed partial upload uses the full path.
Per-source part tables are copied before adding the optional KR entry.
Retain at most one compact wheel and one vinyl archive, each <=512 KiB,
identified by path and exact ordered intersection of selected IDs with
the verified directory. On miss read and validate normally. Do not share
mutable palette work. Prepare independent same-car body and decal pairs
on two cores and merge in original order. The repeated tuned frame
test goes from factory to tuned to tuned with one cache, then uses the
consumed race inputs. The new path is for a future Switch experiment.
Only the notice and preview UI changes were brought to Switch now.

Event 1, Civic, 1003 forward. P231 art.begin to loading.end, including
the loading image. 236 took 34.755 s and 237 took 34.566 s. The last
crowd.track to crowd.common interval fell from 81.8 to 0.55 ms by
keeping the validated, bounded matching TRACKB decode. Drop it after
the crowd, and keep a bounded read/decompress fallback. The grid itself
still took 9.84 s. This is not a material whole-load improvement.
Private experiments 238 (HUD during audio) and 239 (HUD during camera)
gave 34.639 and 34.602 s and raise concurrent memory use. Rejected.
All 359 position, velocity, crash state and particle rows match across
these four trials at log precision. No player control recordings used.
The 238 display report was invalid because submission could still be
pending. 239 drained first and checked the hardware vblank counter.
It detected a single double-length refresh at sample 66 despite a mean
game submission rate of 59.77. Do not infer zero display gaps from CPU
timestamps alone.

At cf85141, physical Vita. D/342-d16-console240.log compared the
shipping road reflection policy to relaxing projection matching by
half a texel. 360 display callbacks per arm, one missed refresh each
at samples 115 and 68. All 359 logged motion and live particle rows
agreed. Rejected. Ignore per-command draw count and focal values in
this experiment: the diagnostic sampled them after command release.

D/342-d16-console241.log compared the production soft particle atlas
cutoff with a higher minimum projected area before using a separate
surface. Corrected the diagnostic to copy command fields before release.
Q238 reports 360 callbacks per arm, zero skipped refreshes on the
original and one on the candidate at sample 11, before contact at 27.
Both covered 25..169 in Q240. Mean CPU recording was 11.54 vs 11.67 ms.
The second arm dropped 22 post-run T234 output records. All 337 shared
rows agree for position, velocity, crash and live count. Do not call
this a full replay match. The two Q238 summaries finished, with the
sample count verified by the callback queue. Rejected. No change to
particle density, reflections or impact physics in game236. Delays
vary between runs, including a gap before the cloud. For follow-up,
isolate late scene publication vs GPU availability on a longer run
and throttle the post-run printout outside the measured window.

## 2026-12-19 - Vita 234, impact on the verge in event 1

At d9176d3 (parent 7f75976), inspected a sparse Hard race log
from game232. The driver reported a severe drop after hitting a
tree. One possible site on Olympic Square is road node 27 at about
0.90 lap progress. The log samples at frames 3001 and 3061 straddle
a large loss of speed. Surface IDs 15, 16 and 1 meet there. The small
solid around (733.3,166.2) uses collision material 23. The wall emitter
accepts 15, 17 or 20. Wheel slip is a separate source of large puffs.
This is an inferred location, not a recording of the owner's inputs.

Reproduction: D/342-d16-race235, two event 1 runs, Hard, stock Civic
on Vita3K. Reset the campaign seed at each entry. At GO place the
vehicle at ground (728.39,190,52.097), heading -1.36956 radians,
speed 48 m/s, reset chase, hold gas and advance at fixed steps for
six game seconds. No controller input replay. First disable the new
surface batch and then enable it. Log timings only after the sample
window. The private probes use S181 capture mode and do not save.
D/342-d16-emurun235/game.log and R/Vita-234-tree.csv.

At d9176d3, 359 matching sample pairs. X/Y position, X/Y velocity
(at logged precision), crash camera ID, live alpha pool size, and
visible grass/gravel spew count all matched. No crash shot. In
sample 173, before and after had 182 active alpha particles, with
155 vs 29 visible quads, covering 39.822 vs 6.896 screen equivalents.
Peak over the run dropped from 39.822 to 7.275. The sum of projected
areas fell 79.16 percent. Both arms exited cleanly, no missed logs.

Measurement is clipped screen area before texture alpha, occlusion
and soft-target processing. It is a proxy for overdraw, not actual
GPU pixels, GPU time or console FPS. See the hardware timing below.
Keep the optimization on Vita. Group dense
soft grass, dirt and rough-road skid clouds, rough wheel smoke and
dirt dust within the same owner and effect only. Retain individual
chips, blades and stones. The painter may approximate the shape and
opacity of a cloud. No change to generation, physics, sound or RNG.
For Switch, measure coverage and the existing low-resolution path
first. No change to the Switch renderer.

### Vita 234 - hardware confirmation, 2026-12-19

At d9176d3, replayed the same two arms of private probe 235 on
the paired physical Vita. Hard event 1, stock Civic, CPU 333 MHz,
GPU 222 MHz, MSAA2. The probe logs game frame intervals, not a
direct scanout counter. See D/342-d16-console235.log and
R/Vita-234-tree-device.csv. R/Vita-234-tree-device.svg places
each sliding 30-sample rate at the midpoint of the sample window.
FPS is 1,000,000 times the sample count divided by the sum of the
intervals in microseconds.

| Window, inclusive sample indices | Without clustering | With clustering |
| --- | ---: | ---: |
| All 359 intervals | 47.50 FPS | 59.77 FPS |
| First 60 after impact, 27 to 86 | 58.86 FPS | 59.12 FPS |
| At least 100 live alpha particles, 56 to 201 | 39.13 FPS | 59.81 FPS |
| Lowest original 30-frame window, 157 to 186 | 24.97 FPS | 59.94 FPS |
| Slowest individual interval after impact | 50.10 ms | 20.32 ms |
| Intervals above 25 ms after impact | 80 | 0 |

Both passes hit at sample 27, at about 171 km/h on approach. No
crash cutaway. Matched all 359 pairs on XY position and velocity
at logged precision, camera event, active alpha and grass/gravel
counts. Baseline visible quads equal emitted plus merged quads in
every sample. The new run's own slowest 30-frame window after impact
was 57.50 FPS, samples 43 to 72. Its one interval above 25 ms was
the first sample on repositioning, before contact. Keep this change.
This is one controlled collision, not a general frame-rate guarantee.

## 2026-12-19 - Vita 232, race entry

At d757e25 (parent 58f60bd), matched probes 231/232, one run per
build in that order, same Vita .93 at 333/222 MHz in the loading
logs, MSAA2, temporary stock Civic Hard, events 1 then 12.
Matching logged SEED189 states 305419896 and 3135261566.
See D/342-d16-console{231,232}.log and R/Vita-232-loading.csv.
P231 art.begin to loading.end measures loading through scene
readiness. It excludes the intro, countdown and run to the first
checkpoint. Do not compare this window with TIMED 6 or process boot.

| Portion (s) | Event 1 before / after | Event 12 before / after |
| --- | --- | --- |
| Loading artwork, ready to present | 2.045 / 0.603 | 2.052 / 0.601 |
| Grid, including traffic | 10.089 / 9.896 | 11.316 / 11.038 |
| Car input release to track table | 1.567 / 0.561 | 1.525 / 0.560 |
| Section stream through parse and merge | 4.081 / 4.074 | 9.226 / 9.351 |
| Entire window | 37.975 / 34.983 | 51.456 / 48.307 |

Keep as a group. Single samples cannot separate variation in SD
reads, heap layout or scene prep from the effects of concurrent I/O.
Do not assign the whole saving to prefetch. No reduction in scene
contents. RACE_PAYLOAD, RACE_START, upload sizes, draw counts, and
motion track/car counts and speed match for each pair.

- The Vita CPU loader rasterizes wide axis-aligned cards by mapping
  each column once and precomputing the exact integer tint. No new
  filtering. Text, corners, shear and GPU rendering keep their paths.
  Host reference and candidate hashes agree for 144 cases with row
  padding, six tips, four sizes and three times on two data sets.
- Reuse one directory listing per directory per manifest only in
  the path-only Vita track load. Keep case, order and ambiguous-path
  rejection. No persistent index across races or writes.
- One pending rival body at most. A failed lookahead, a body over
  6 MiB, or a different path takes the existing synchronous path.
  The job joins before each borrow ends. The extra raw buffer can
  increase temporary pressure during grid creation. These two events
  cannot bound peak memory with every custom car. No actor setup,
  collision, random, tuning or player input changes.

Later Switch question: measure its own card rendering, directory and
grid times first. Check the software path actually runs there. Keep
verification semantics and measure transient memory on a full roster.
No Switch changes tested. For Vita, profile the archive read and
parse work separately within the long stream window of event 12.

## 2026-12-19 - Vita 220, direct finish uploads

At 830e964, investigated the owner report from 743e540 on a Civic
Hard win in event 2 after events 3 and 4. The session had already
reported first place. The exception followed race.terminal and preceded
post.loading. Two earlier wins used the enhanced PC_LOAD sprite. The
owner log cannot name the exact failed allocation on the last win.

At 830e964, D/342-d16-emurun223 replayed the old finish code from
422b6e2 with the same temporary driver as D/342-d16-emurun222.
Both built with the current header and version string. The old path
never invokes the new writer. Both ran in Vita3K with MSAA2, Civic
Hard, stock equipment, the career tip screen before run(), menu heap
pressure, music and an accelerated terminal transition after motion.
Stock behavior loaded the source art, then threw std::bad_alloc
while packing it on both attempts at event 2. On 3 and 4, that step
consumed about 10.16 MiB each. See R/Vita-220-finish.csv for markers.
These are short functional checks, not lap times or full user replays.

At 830e964, separate packing coordinates from copying texels. The
GXM destination takes the rows and edge gutters synchronously, with
its own pitch. Preserve the animated bar and wait for the source
worker before upload. Results logging and upload use the existing
FrontendArt upload view, avoiding another 2.5 MiB CPU allocation.
No change to the 960x544 display, MSAA, loading clock or art policy.
ArtworkHD/c51ce6f1.nfa is optional. A 1536-square sprite and the
1024-square original have different packing dimensions. Both are
shown at the same display resolution. The layout step no longer
allocates the pixel array. In 222 all four result screens completed.
No assumption about the largest free block from total free bytes.
Do not count this as a guaranteed saving in frame time.

Trial 221 counted the loading screen twice on the final launch by
holding a synthetic extra buffer across the grid. That private setup
failed before the race and is excluded from the paired comparison.
The host test also covers a short pitch and row padding. Pre-change
and post-change host digests for both sets of artwork matched.
Switch keeps the ordinary CPU image. For a later Switch experiment,
compare identical loading frames, strides, spare bytes and peak heap
while changing texture source lifetime. Do not retain a source on a
deferred uploader. No Switch test or performance claim in this run.

At 830e964 on the paired Vita (333/222 MHz, native MSAA2), trial
222 reproduced the same sequence with four successful finishes.
D/342-d16-console222.log shows the enhanced background on the first
three and the original on the fourth. In order, net heap growth
across planning was 16, 24, 16, 24 bytes. This excludes source
decoding and final GPU storage. The times are unrelated to FPS
during a full race. The measurements are in R/Vita-220-finish.csv.

## 2026-12-19 - Vita 216, mixer scheduling

At 1e0c2e7, trial 215 reused the menu-free launch driver and counted
physical display holds on the paired Vita at 333/222 MHz. In each
two-second GO window the main thread recorded simulation, residency,
scene, wait to acquire the mixer and submission time before handing the
frame to the render thread. We joined those times to the display queue
index after draining, outside measurement. Each sampled frame had an associated queue entry.
The GPU callback delay includes work queued before the current frame.
A late frame can follow an earlier stall.

At event 110, 7th reverse, frames 50 through 56 each waited more than
three milliseconds for sound. The renderer could reacquire its lock
four times while controls were waiting. At 743e540 Vita takes a short
admission lock before the voice lock, drops the admission lock before
work and hands off after one complete 128-sample mixer tile. Music
decoding, output port size, gain, pitch, limiter and solver are unchanged.
Do not hold the admission lock during playback or control updates.
No strict FIFO guarantee is assumed. The check is the observed wait.
No Switch change. Before any later reuse measure the wait distribution
on the target, not only average sound work.

R/Vita-215-mixer.csv records the paired before and after launch
experiment in ABBA order. Base is the 256-frame renderer. Trial is
128 with admission control. Both factors changed together. At 110,
peak waits in ms went from 4.719 to 0.592 and missed refreshes from
five to zero. At 57, Bedard reverse, from 3.715 to 0.550 and four to
three. Neither version missed a streamed music frame in these windows.
The remaining Bedard misses in that trial waited 5, 3 and 3 us for
sound. At sample 91, simulation and scene alone took 11.923 and 6.136
ms. Lowering the audio quantum again would not solve this.
On the host with the current mixer implementation and unchanged
commands within each callback, D/342-d16-audio215-test compared
1,786,374 PCM samples and 3,200 voice and limiter states exactly.
A live command can take effect one tile earlier. No listening claim.


At 743e540 console217 repeated console214 at 1e0c2e7 with the same
course order, events, rounds, seeds, rival settings, display counter
and the same two-second driving window. These are measured refreshes,
not whole-race averages. See R/Vita-216-starts.csv. Binaries 214 and
217 are launch probes for normal packages 213 and 216 respectively.

| Course | Display FPS before | Display FPS after | Holds before | Holds after |
| --- | ---: | ---: | ---: | ---: |
| Stadium | 59.44 | 59.44 | 1 | 1 |
| Bedard Bridge reverse | 58.43 | 58.44 | 3 | 3 |
| 7th & Sparling reverse | 57.44 | 59.44 | 5 | 1 |
| 7th & Sparling | 59.44 | 59.44 | 1 | 1 |

These launches kept the original audio and video settings. The 216
production run uses the same mixer gate without timing probes.

## 2026-12-19 - Vita 213, scenery contacts and traffic poses

Private #342, b3d13b5 through 1e0c2e7. The hardware is the paired
Vita at 333/222 MHz, native 960x544, 2x MSAA. No new clock setting.
See R/Vita-213-starts.csv and the per-run sources it names in D.
Match by course, direction, event and round. The window covers only
the first two seconds of driving. The earlier 52-route sweep used
18668af. No all-route or whole-race 60 FPS claim for this revision.

| Change | Reason and boundary | Check before reuse |
| --- | --- | --- |
| 6651bb6 | Only awake scenery initiates contact scans. The old loop hit its work cap on dormant water barrels. Every active body can still hit and wake them in the current step. | Preserve ordering, follow-up hits and resets. Check the PC init and wake flags in the session log. Do not filter inert targets. |
| 81d39ab, 05c852e | Construct contact buffers on the first hit. Empty snapshots no longer copy full reserved arrays. Moved large host test fixtures to heap after a test stack overflow. | Empty, partial and full ranges, copy and reset, sorted playback and no allocations per contact. Host keeps eager storage. |
| 88f4028, 0787388 | Defer traffic visual poses until the final view. Reject distant lamp work early. Hidden cars still simulate. Invalidate both ground caches when skipping a pose so an overpass cannot leave a stale shadow. | Keep the view margin and the full path when uncertain. Include bridges, both camera directions and the first visible frame. |
| 1e0c2e7 | Normal Vita package and build tag. | No private input driver, display probe, trace, benchmark or capture in the game. |

History on the paired device, matched private launches. At 05c852e,
console201 vs the 18668af baseline improved Stadium reverse from
33.29 to 60.06 frames/s at submission. Its mean simulation fell from
21.139 to 6.235 ms. Intermediate console200 at 6651bb6 gave 52.56 and
8.982 ms. Twelve of sixteen selected starts averaged at least 59
at submission, formerly zero. Submission intervals do not measure
individual screen refreshes.

For that distinction, SCAN204 reads the display callback counter.
At 05c852e console205, Stadium, Bedard reverse and 7th reverse lost
11, 10 and 13 refreshes. At 88f4028 console206 they lost 1, 3 and 4.
Stadium reverse, Port Royal, Market Street and Broadway had no holds
during their sampled starts. At 1e0c2e7 console214 with reduced
instrumentation the three counts were 1, 3 and 5. Forward 7th lost
one. No consecutive double hold. Short real-time runs vary. Compare
the same cohorts, not the sum of an eight-route and a three-route set.
Vita3K fixed-time comparisons were separate. Traffic and vehicle
traces matched on 354 samples over eight starts in 207 vs 202.
The inactive prop fix deliberately changes invalid contact work.

Unshipped trials. Console210 based on 0787388 tightened geometry and
wet light rejection. Eight misses across four starts vs nine in 206
on that subset was not a consistent improvement. Trial 211 tried
precomputed particle atlas corners. A host check matched 119 cells,
476 corners and 256 alpha values. Hardware logging stopped after
worker setup in both 211 and its 212 control without the table.
No timing inference from either. Trial 214 used the diagnostic app
supervisor, reduced race instrumentation and logged first submission.
It finished all four starts. This does not isolate the cause of the
earlier incomplete captures. Do not ship the table on that evidence.
No Switch build or data change. For a later comparison keep vehicle
simulation, visible lights and audio enabled and count display holds.

## 2026-12-19 - Vita 195, race load and all route starts

Local changes since 3974a1c. R/Vita-185-loading.csv records the matched
Civic 11, Civic 12 and BMW 13 sequence. Start at TIMED 6 on the selection
screen, end at the first completed race frame. Console at 333/222 MHz.
Compare the private control 178 with 182. Audio, grid population, upload
counts and scene choices are retained. See D/342-d16-console{178,182}.log.

| Revision | Work avoided | Reuse limits / fallback |
| --- | --- | --- |
| 1cc456f, ab34ceb | Let the loader read a following section while the current one parses. Reuse the grid world in the track preparation path. Settle brake-held rivals on copies while the main thread settles the player. | Single extra read up to 1 MiB. Check remaining file bytes before prefetch (F78). A miss, read error, worker refusal or different request order uses the ordinary reader. Preserve all brake steps and install prepared sessions before the original gearbox RNG and registration calls. A failed copy takes the original serial path. |
| 6d52987 | Keep the selected track draw order after a movable object changes position. | Cull again each frame. Include the mask, moved suffix, section and instance indices, distance levels, capacity, final view and residency in the decision. Continue to publish positions and expiry each frame. Never use an invalid duplicate-section instance. |
| 8478ac0 with 163d53b | Share impacted traffic integration with the existing rival worker when at least three physical traffic cars are present. | The worker owns separate sessions. The main loop publishes intervals in original order and joins before contact search or frame cleanup. F79 found that a nearest-lane reset can read live neighbor poses. The follow-up excludes such frames from dispatch on both entry paths. Do not ship 8478ac0 separately. |
| 56589f7, 18668af | Local package version markers. | The menu package excludes the private harness, capture and benchmark paths. |

At ab34ceb the event 12 start time changed from 60.553 to 55.181 s.
The table-to-prepared interval changed from 21.834 to 19.088 s and
session startup from 5.341 to 2.827 s. Grid asset time stayed near
11.44 s. The same selection-to-first-frame measurement changed from
34.175 to 32.765 s in 11 and 25.347 to 25.374 s in 13. No meaningful
drift win. The rejected 179 experiment ran two entire loaders at once.
It reduced time in 11 but failed allocation in 12. The 183 diagnostic
also forced queue drain after frame 480. Discard its timing.

Static data study at 56589f7 / 6d52987, PC only. See D/342-d16-plan185b.cpp,
its log and D/342-d16-positions190.cpp. The read-ahead experiment compared
7,914 scheduled reads with serial data over the 52 reference courses. All
22 paired directions used the same record order, offsets and lengths.
This only describes input blocks. Signs, starting markers, physics,
traffic and visibility are not interchangeable. A host LZ4 size study of
Broadway reduced 79,128,352 bytes to 53,020,679 in memory. There is no
installed compressed archive or measured decompression gain.
R/Vita-grid-positions.csv contains 166 projected grid sites. The reverse
1201, 1206, 1210 and 1214 markers can lie well above the road. Keep
the road selection rules. All 166 projections together took 0.2793 ms
on this PC with the collision data loaded. No Vita time is inferred.
A fixed placement is not a replacement for the vehicle-specific chassis
and contact state. The next useful offline experiment is to serialise
the invariant decoded track and texture batches, with source and format
validation and a bounded fallback. Test it independently on Switch later.

Device sweep A, D/342-d16-console184.log, ab34ceb with a private harness
and the older vita177 label. 52/52 launches from the catalogue, one event
and stage per track and direction. Sweep B, D/342-d16-console194.log, same
device, 18668af and private driver, 10/10 targeted launches. Both at
333/222 MHz, 960x544, 2x MSAA. No full-lap or finish claims. From S181 begin
to VITA_COMPLETE frame=1, then the countdown and about two seconds under
throttle. Require positive car and track draw counts, finite motion and
menu return for each case and shutdown rc=0 for the sequence. The sweep
does not include navigating from the event menu. Do not compare its load
time directly with the TIMED 6 data. Live intervals vary in timed runs.
B restores the campaign seed for each selected case. These are single
runs, not confidence intervals. FPS below uses mean presentation intervals.

| Track | A FPS | B FPS |
| --- | ---: | ---: |
| Stadium | 36.77 | 46.22 |
| Stadium reverse | 32.78 | 33.29 |
| Market Street | 47.09 | 55.34 |
| Port Royal | 45.97 | 49.62 |
| 7th & Sparling reverse | 40.14 | 45.06 |
| Terminal reverse | 53.90 | 57.25 |
| Spillway | 52.92 | 54.78 |
| Broadway | 56.05 | 55.67 |
| 1st Ave. Truck Stop | 59.94 | 59.94 |
| Highway 1 | 60.17 | 59.94 |

R/Vita-185-tracks.csv is A. R/Vita-195-tracks.csv and the interactive
R/Vita-195-tracks.html use B where measured and retain A elsewhere.
Median race entry 39.619 s, range 20.728 to 58.706. 37 of 52 start
windows reached 58 FPS. The most expensive one remains Stadium reverse.
At 6d52987 the list proof in D/342-d16-emurun188/game.log independently
rebuilt and compared the selected order on moved-object hits during 16
starts. Emulated sweeps 181 and 189 each started all 52. Do not use
emulator timings for performance. For 163d53b, compare
D/342-d16-emurun193/game.log at a fixed step. Eight matched pairs with
traffic delegation disabled then enabled. 354 matching sampled digests
cover actor positions, velocities, RPM, yaw rates, traffic flags,
candidate and impulse counts at 16-step intervals. The live-clock
192 probe varied its inputs and cannot establish physical equivalence.

One lead for the next session. At 18668af, private fixed-step probe
D/342-d16-emurun196/game.log reproduced Stadium reverse event 59.
Steps 781 and 841 each used all 20 response slots followed by a total
of 97 affected pair searches per step. Eighteen responses per step
involved scenery against polygons 7026, 7027, 8824 and 8825. Two were
between props 125 and 126. On the Vita in B, candidate creation,
searches, response and subsequent searches took about 12 ms at both
samples. The sampling clocks differ. Do not infer identical ticks.
Before changing this path check contact admission and registration
against the reference. Do not disable props or skip responses based
on position alone. Time, cache history and response order matter.

## 2026-12-19 - Event 12, track streaming and grid

At 1d45a17 and e64f631, compare private probes 175 and 176b. Use
R/Vita-177-loading.csv for each run and its raw log path. The event
number is the career selection, not a track ID. The session opens
drag 11 and sprint 12 in a tuned Civic, then drift 13 in the optional
M3 on a disposable profile. Count the interval from TIMED 6 after
MIX157 selected to VITA_COMPLETE frame=1 end_us. This includes the
transition and excludes driving. Require the presentation, 45 submitted
frames, pause exit and race.return for each event, then BACK132 and
shutdown rc=0 for the sequence. No completed race or save is implied.

| Code | Operation and scope | Fallback or risk |
| --- | --- | --- |
| 602a0d0 | Reparse the car type table from the immutable GLOBALB already open for the Vita grid. Reuse GLOBALB, shared car textures, brake and plate geometry among untuned traffic vehicles in that one roster. | Require the same path, byte size and uncompressed image for table reuse. Otherwise use the original file reader. Replace body geometry and textures for each vehicle. Never reuse tuning, physics, collision, RNG or a player's skin across actors. |
| 73756e1 | In the bounded Vita stream loader, keep the first eligible pure texture source until decoding. Read later sources through one reader per archive. | Limit retention to a single source of at most 20 MiB. This can increase memory during the first scan. Release it before the next source. Check mixed Civic and M3 runs for allocation failures. |
| 73756e1, e64f631 | Skip a validated geometry prefix on the second read, preserving 128-byte alignment. | Reject the initial shortcut for JDLZ or mixed packs, whose offsets refer to the original section. Only complete all-raw packs qualify. Unaligned and spillover reads keep their origin. |
| c6e7cec | Retain the displayed Vita loading frame when the only moving element would have exactly the same position. | Keep the original animation timing, first display, image change, cancel and HOME polls. The indicator is not a byte counter. |
| 3974a1c | Package as game177 with release switches and 01.28 metadata. | Same code as the corrected probe, with a new tag and without the test harness. |

D/342-d16-bytes176.log at e64f631 traces event 12, track 1103. Of
60,013,620 former texture reread bytes, the first source supplied
19,561,872 and validated prefixes saved another 28,410,240. The loader
requests 12,041,508 on this second pass. This excludes the initial
79,128,352 bytes across 348 sections, other archives and filesystem
overhead. D/342-d16-tracks176b.log compares the original and Vita
slice paths on the host across 52 track/direction pairs, 56,548
ordered texture payloads, material modes, mesh identity and sizes,
animation descriptors, instance and draw counts. It also checks an
interrupted first decode. Mesh counts do not establish pixel identity.

Physical Vita at 333/222 MHz. Use one complete matched sequence per
variant, D/342-d16-console175.log and D/342-d16-console176.log.
The second file is the corrected 176b executable. The diagnostic
overlay prints the previous tag in both. Identify them by VPK and log.

| Boundary, seconds | 175 | 176b | Saved |
| --- | ---: | ---: | ---: |
| 11 to first recorded frame | 44.836 | 34.195 | 10.641 |
| 12 to first recorded frame | 75.220 | 59.818 | 15.402 |
| 13 to first recorded frame | 26.983 | 25.269 | 1.714 |
| 12 all grid work | 18.895 | 11.461 | 7.434 |
| 12 three opponents within grid | 7.678 | 7.059 | 0.619 |
| 12 traffic within grid | 7.683 | 1.542 | 6.141 |
| 12 track table to scene prepared | 25.134 | 17.771 | 7.363 |
| 12 loading screen time inside multiple stages | 4.518 | 1.941 | 2.577 |

Do not add nested rows or time overlapped with the background city job.
The track interval uses sampled checkpoints. GXM upload bytes, draw
counts at upload, scene markers and AI setup matched all three starts.
Event 12 active heap at the GXM sample was 188,511,528 vs 188,510,376
bytes. The arena grew from 216,727,552 to 217,116,672 bytes. These are
snapshots, not peaks. The screen optimization also passed a 1,416-frame
pixel comparison on the host. Keep the combined changes for Vita.

D/342-d16-partial176b.log is separate. It reached event 11 and stopped
during event 12. The console was locked. Subsequent launch requests
also left the log unchanged, including after restoring game174. After
unlock the log restarted. The identical 176b completed all three
starts. Exclude the partial run from the comparison.

Vita3K on PC, 444/222 reported. D/342-d16-emurun175{a,b} and
D/342-d16-emurun176{c,d,e} are SDL runs. The initial Qt invocation
176b never booted the game and is excluded. All five SDL sequences
passed with identical rival setup and scene markers. Event 12 median
was 3.875 vs 3.730 s. For each emu.log, count the export__sceIoOpen
messages by path. Add each skipped duplicate count to the preceding
message from the same logger. Across a sequence, STREAML1RA.BUN fell
from 144 opens to 5. The three shared inputs Cars/TEXTURES.BIN,
Cars/BRAKES/GEOMETRY.BIN and Cars/PLATES/GEOMETRY.BIN each fell from
36 opens to 12. All runs per build agreed. Do not project emulator
timing onto SD storage.

Next isolate the remaining city scan, the 8.636 s session start
interval in 176b and the interval from prepared audio to first frame.
The session interval includes more than crowd data. Its duration alone
does not establish a crowd bottleneck. For a future Switch comparison,
measure the same source ranges, memory high water, car setup and
first frame on both builds. Leave the Vita-only policies off on Switch
until those tests.

## 2026-12-18 - Loading and memory

| Code | Change and tradeoff | How to detect a regression |
| --- | --- | --- |
| 2559178, 28c1617 | Avoid a second menu atlas and transfer the image into the upload destination. Keep image positions available for later screens. | Enter the showroom twice, check shadow, glyphs and room textures, then start a race. |
| eb8cc23, 7c812b1 | Overlap menu preparation, build the purchased car while the movie plays and reuse the matching compact room. | Skip the movie and try normal playback. Check the selected car and return path in both cases. |
| e97f4d2, 77766a7 | Load one starter first, then fill the other slots. Start reading race data before the transition ends. | Cold selection of all five cars in both directions. Count separate first-visible and last-ready times. |
| 02fb522, ffd8cf4 | Give the active selection priority. Reuse wheel scratch for vinyls and release the previous garage before a race. | Repeat the tuned Civic race, then trade for M3. Watch both CPU heap and GPU allocation. |
| 41bdb0a, e4582ad | Release the showroom on repeated starts. Transfer the cached archive on allocation failure. Drop mismatched car sources before the next job. | A retained Civic allocation used to break a later BMW load. Test the whole sequence in one process. |
| a17500e, 2593e73 | Read wheel meshes by selected LOD and vinyl records by required hashes, masks and body slots. Keep the full reader for unknown layouts. Skip absent shared rims. | Compare source bytes, mesh and texture identity, and an image. Test a stock wheel, a multi-layer vinyl, a missing record and a truncated index. |
| a17500e, 2593e73 | Keep the owned and selected Trade In entries. Page through body parts, retain palette options and block confirmation until the selected preview is ready. | Change pages quickly, reverse direction and confirm. Verify that exactly the displayed item was purchased. |
| 9586f99 | Read animation banks separately in authored order. Retain storage behind borrowed animation and vehicle channels through pose sampling. | Earlier scenes may own a shared clip. Check release pose, camera timing and characters. |
| 7c23029, 5d802b4 | Reject unrelated timing before charging the budget. Use the existing file index for scene IDs. Read aligned meshes and texture roots separately, reuse parsed meshes and free animation storage before decoding textures. | A four-byte seek per scene failed the retail camera check. Check bounded reads, duplicate handling and the drag to sprint transition. |

| 365ee33 | Decode each selected texture root in order. Preserve the last valid match within one city and the shared decode budget. Stream only the 12 instrument textures from DYNTEX.BIN, using the original decoder. | Include a bad earlier match and a valid later one. Compare decoded layers against the full file. |
| a74c841 | Allocate one final texture for HUD and song. Upload the HUD rows and write the EA Trax artwork directly to the tail. Upload pause art only on demand. | Validate the normal and taller drag HUD, music card boundary, map and pause overlay restoration. |

### What the runs established

At 2593e73 on Vita, 333 MHz CPU and 222 MHz GPU, D/342-d16-console148.log
and D/342-d16-console152.log measured the tuned Civic and M3. R/Vita-151-loading.csv
lists intervals that overlap. Never sum the rows. The selected archive and
preview changes shipped together in this comparison. Their individual
contributions have not been isolated. The session construction interval
barely changed even though the car and grid got faster.

Host evidence in D uses prefix 342-d16-. See stream152 and bad152 for
archive comparisons and malformed samples. See host152-trade, host153-free
and host153-quick for the catalog sweep. Those tests check loadability.
Only physical runs exercise the Vita allocator.

D/342-d16-emurun157 failed between Civic drag 11 and sprint 12.
Run 158 traced a 14929152 byte allocation in the combined start stream.
Run 159 reached drift 13 and returned. Run 160 stopped after audio setup.
Run 163 still needed a 7539056 byte contiguous allocation in the append
lambda. Splitting animation banks alone was insufficient. A clean process
exit without all three presentation markers is not a pass.

At 5d802b4 the emulator reached the HUD and failed on a 4677572 byte
DYNTEX.BIN read (D/342-d16-emurun164). At 365ee33, D/342-d16-dial165.cpp
compared the dimensions, formats and actual decompressed bytes of all
selected dial layers with the complete archive. The compact archive
occupied 20396 bytes. This is its memory size, not total storage traffic.

At 365ee33 the Vita ran the three starts including pause and return
(D/342-d16-console165.log). Two emulator runs succeeded. The third,
D/342-d16-emurun165c, failed growing the HUD by a song card. It asked
for 4194304 bytes while 18554296 were free across the heap. This prompted
the direct upload change. Do not infer the largest free block from total
free memory. Keep the heap size and firmware settings unchanged.

### Final device checks for this series

At a74c841 on Vita, D/342-d16-console168.log compared with the same
route in D/342-d16-console148.log. CPU 333 MHz, GPU 222 MHz. The clock
starts on the final briefing marker and ends on the first completed
race frame. Rows other than the total can overlap. Times in seconds.

| Case | Interval | Before | After | Saved |
| --- | --- | ---: | ---: | ---: |
| Civic 03 | Briefing to first recorded race frame | 29.916 | 25.232 | 4.683 |
| Civic 03 | Racer grid | 0.005 | 0.004 | 0.001 |
| Civic 03 | Owned ride reload after exit | 8.963 | 5.044 | 3.919 |
| Civic 03 repeat | Briefing to first recorded race frame | 29.447 | 24.906 | 4.541 |
| Civic 03 repeat | Racer grid | 0.005 | 0.004 | 0.001 |
| Civic 03 repeat | Owned ride reload after exit | 8.962 | 5.046 | 3.916 |
| M3 01 | Briefing to first recorded race frame | 63.632 | 52.636 | 10.996 |
| M3 01 | Racer grid | 18.749 | 12.253 | 6.496 |
| M3 01 | Owned ride reload after exit | 10.837 | 6.862 | 3.976 |
| BMW garage | Bank prepare and publish | 10.168 | 5.610 | 4.558 |

See R/Vita-167-loading.csv and R/Vita-167-mixed.csv for all intervals.
Both physical sequences passed on this code. In each sequence all ten
upload sizes and draw counts matched the earlier corresponding run.
This checks resource volume, not every rendered pixel. Four consecutive
Vita3K mixed launches also completed. Tests cover the first frames,
pause and return. They stop before race completion.

Remaining: at a74c841 on the same Vita, D/342-d16-console167.log,
sprint 12 took 75.846 s. The grid took 19.070 s. Session construction
to session start took 8.548 s. Both are inside the total. Investigate
grid preparation and track section reads next. Keeping the new overlay
avoids the temporary allocation. No speed improvement is claimed for
the overlay change in isolation.

## 2026-12-18 - Timed activity during intros and loading

At a74c841, a private equivalent of interactive playback recorded only
the startup header with normal logging. Probe 169 isolated the wait to
the intro. Probe 170 counted movie frames and supervisor wakes. With no
display tick, the last recorded polls were at 389 and 390. In 171 the
same build requested display activity every three seconds through t=30.
The last poll moved to 1318 in a different clip. This is consistent
with an inactivity timeout. It does not identify an OS power state.
The network companion remained available. The controller confirmation
sent from the PC did not appear in the application log. The automatic
test runner already used the power tick, which masked this difference.

At 9acc704, video requests display activity on presented frames at most
once per three seconds. Its initial loading counter counted guards,
including an outer guard that could outlive the actual loading screen
for an entire race (F76). Do not use 172 as a release.

At 3aa2e27, the loader counts actual loading pictures. Reuse of the
same picture does not increment the count. Closing, cancelling or failing
to display the picture clears its activity. The supervisor touches the
timer only for active pictures. No power profile changes. The static
recheck covered the nested path. Device idle on pause is a separate
test from natural introductory playback.

At 96d3484, record actual intro outcome, movie count and title time.
The plain title printf in 173 was converted into puts by the compiler.
The logger wraps printf only. Missing output was not proof of a stall.
At 96d3484 on Vita, D/342-d16-boot174-147.log records all three
opening movies completed without input (outcome 0, t=115009607 us).
The title presentation returned at t=121371371 us, 6.362 s later.
The first stamp includes the opening playback.
It is not a measurement of save loading. The subsequent single remote
Cross command did not yield a menu upload marker. Do not count this
as a manual profile test.

## Earlier Vita work by subsystem

The dated entries in 342-vita-d16.md retain the measurement context. The
companion change index also lists small steps, reverts and measurement
fixes in chronological order.

| Area | Starting commits | What changed | Check before reuse |
| --- | --- | --- | --- |
| Timing | 70c0155, ea44d87, ad09b8d, 3f9f623 | Count completed displays, move logging off game threads, separate waits and release a submitted scene earlier. | Compare equal numbers of completed frames. Track 33 ms intervals as well as the average. |
| Geometry | 68eebf9, 0f00527, 59c5cfb, 4657dd7, 73e47d3 | Merge compatible draws, cache static classification and reuse ordered groups while visible inputs match. | Compare draw order, clipping, animated materials and new camera cuts. |
| Render jobs | 1a194fd, b6acecb, 78ec0bb, 69b0863, 342561d | Stage independent work on the inactive page, overlap car poses with road assembly and publish at a fence. | Check for one-frame lag on abrupt steering and camera switches. Measure actual wait time. |
| Shaders and lights | bb17891, 2b3cd69, 5444ee0, c8d9c20 | Specialize inactive texture contributions and simplify light falloff. | Compare dark roads, tail lights, oncoming cars and tunnel entrances. Reduced detail needs a separate visual decision. |
| Reflections | a11ea49, 0724b5d, 3e96708, 9f25e3c, 7d7f653 | Limit probe work, refresh on cuts and reuse only under bounded view motion. | Check near barriers and fast rotation for stale or missing geometry. |
| Smoke and water | 783f623, f91e063, 18fb250, dfd4501, 1eea623, 8e824d1 | Lower soft particle resolution, separate smoke clusters and constrain spray depth. | Drive through the channel in both directions. Check near wheels, occlusion, density and starts. |
| Sound | c5d1f05, 992d476, 28393e8, fba5e10, f92a26b | Batch PCM spans, skip identity gain and avoid holding the audio lock during joined work. | Check sample continuity, ring underruns, shifts, opponents and music through transitions. |
| Physics | f623a64, 89999ba, 9b0895e, c737e2b, e987ca8 | Reuse invariant solver inputs and contact membership. Preserve the encounter order of moving props. | Replay recorded inputs and compare contacts, forces, position and finish order. Do not tune AI to cover a mismatch. |
| Video | 153e780, 1e6397b, b80425b, cc80d43 | Decode into display resources, retain predictive frames and synchronize final pictures with audio. | Test normal completion, skip, black frames, and the subsequent menu. |

## Later Switch experiments - backlog only

1. Start with a hardware baseline for cold load, retry, car change and
   return. Record clock, medium, screen mode, bytes, read calls, peak heap
   and time until the first visible frame. Repeat cold and warm separately.
2. Evaluate selected wheel and vinyl reads first. Compare identical
   resources with the existing reader. More small reads can cost time.
3. Separately compare start scene storage, menu previews, HUD uploads and
   race entry. For shared code, compare against its parent before claiming
   an improvement. Check split screen and two distinct tuned cars.
4. Only then consider frame work. Measure CPU, GPU and display cadence on
   each console. Never copy a platform clock, resolution cut, material
   threshold or scheduling policy solely because it helped on Vita.

## Vita 260, vehicle reflections

At 295a5773 on Vita versus 1e938d60 on Switch, the M3 bumper
comparison on two matched grids separated the environment-map brightness
from the paint response. See X:/Games/nfs/vita-d16/342-bmw260/342-frames.txt
and 342-validation.txt for inputs and the measured windows. Reuse the
matched-camera method before changing reflection cadence or format.
The shared M3 change is already applied. The tint fix matches the Switch
capture equations, so do not apply it twice. No frame time win claimed.
