# PlayStation Vita | Status for v1.02

[Install and play](README.md) | [Download UG Builder 58](https://github.com/Horraizer/nfsu_vita/releases/download/ports-58/UG-Builder-58.zip) | [Builder reference](builder/README.md)

## Builder 58

This kit includes the merged traffic changes for all three platforms.
It updates drag traffic preparation and the simulation before GO, including
events 29 and 78. Timing can still differ from the original games.
The Windows launcher checks for a newer complete release before opening.
Use `Build.cmd --offline` to stay on this edition.

## Traffic changes in v1.02

The traffic simulation now accounts for the starting order when setting
up drag races. It advances during the live lead-in and treats an immediate
restart separately. Crossing traffic also uses the next road cell and
the gap along the road when deciding whether to enter a junction.

Desktop tests compare the starting grid with the PC placement decisions
and GameCube observations. The cars can travel different distances by GO,
especially when the original game repositions a vehicle before the race.

The comparison covers race starts. It does not establish identical
traffic throughout a full race or confirm performance on hardware.

## What you can try

The Vita port runs career progression, Quick Race and garage customization
through the shared engine. The handheld supplies its own graphics, controls,
memory management and audio output. Use the left stick to steer, even in
Drag. Horizontal D-pad presses change the song.

## Evidence and open checks

| Area | What has been checked | What remains open |
| --- | --- | --- |
| Application | Gameplay VPK contents and application ID | Install and launch on a physical Vita |
| Startup | In the 55 checks, Vita3K reached the title with PS2 Underground and the PS2 BMW donor | Driving and save reload through a full device session |
| Racing | Desktop tests of the shared race, traffic and results code | On-device response, frame pacing, sound and suspend/resume |
| Add-on | The builder converted both Most Wanted donors and checked garage inputs | In-race appearance and audio on the handheld |

[Earlier Vita checks](PROGRESS_50.md) include traffic comparisons,
package validation and a separate emulator startup. The Switch docs in
this repository record work on the shared engine. Their multiplayer and
performance results apply to the platforms identified in those documents.

## Windows setup

For the supplied Vita program and an installed PC copy of Underground,
the Python standard library is sufficient. For console inputs or the
optional car, run this from the extracted kit root after installing Python.

```bat
py -3.12 -m pip install -r Builder/builder/requirements.txt
```

PS2 Underground video conversion needs FFmpeg on PATH. Keep the kit's
`Programs/` folder intact so the helper can find the matching gameplay
VPK.

For PC archives, ZIP works directly. ISO and 7z need
7-Zip. Select the complete installed tree, including its data folders.
An installer alone is insufficient.

| Entry point | Purpose |
| --- | --- |
| Kit root `Build.cmd` | Start the local browser interface for the bundled programs |
| Kit `Builder/Build.cmd` | Open the classic desktop window for input checks and SDK settings |
| Source checkout `Web.cmd` | Start the same local helper with the kit layout available |
| Source checkout `Build.cmd` | Open the desktop window for a local source build |

Keep the terminal open. The dashboard talks to a Python helper on
`127.0.0.1`. Opening `index.html` directly skips that helper. Dragging in
an image makes a temporary local copy. The picker reads the original file.
Use the footer button to shut the helper down after the job.

## Where the data comes from

- The builder reads the selected Underground game. It preserves
  edition-specific car geometry, sound and movies. Three clips absent
  from the GameCube source stay absent. Reusing a populated destination
  can accidentally bring back files from another edition.
- Real Xbox checks used an extracted folder. Raw XISO coverage comes
  from synthetic reader fixtures. Other revisions, regions and modded
  data sets remain unverified.
- The optional M3 GTR uses either the verified Most Wanted (2005) HD
  PC installation or a plain PS2 USA Black Edition ISO. Each supplies its
  own mesh, textures and engine sounds. The garage adapter uses the chosen
  Underground edition. If both games come from consoles, you need
  no PC game files.
  The BMW leaves the original career rewards and Supra in place.
- The [builder guide](builder/README.md) lists the supported PC file
  identities. The kit includes port software and conversion tools.
  Your retail data, player profiles and generated game files stay private.

## If the app opens without your game

1. Check that VitaShell shows `ux0:data/nfsu/Global/` alongside
   `ux0:data/nfsu/Cars/`. Avoid creating `ux0:ux0/` or
   `ux0:data/nfsu/nfsu/` during transfer.
2. Confirm that the application is **NFSUT0001**. The optional shader
   preparation utility has its own ID and serves a different purpose.
3. Back up `ux0:data/nfsu-saves/` before trying a fresh data transfer.
   Keep your installed VPK and converted files from the same kit.

For a useful report, give the Vita model or Vita3K version, Underground
edition, optional BMW source and the last screen reached. Include
whether the issue occurs after suspend or only on a fresh launch.

## Source map

| Area | Where to look |
| --- | --- |
| Vita controls and runtime | [Application](vita/app.cpp), [input adapter](switch/race_input.h), [runtime tests](vita/tests) |
| Renderer and sound | [Vita rendering](vita/game_render.cpp), [audio output](vita/audio_output.cpp), [shader sources](vita) |
| Gameplay | [Shared race loop](switch/race_main.cpp), [simulation and menus](src), [headers](include) |
| Packaging | [Build a VPK and prepare the shader cache](vita/package/README.md) |
| Research and workflow | [Documentation](docs), [agent protocol](AGENTS.md), [work recovery](docs/WORK_RECOVERY.md) |

A source build needs VitaSDK, CMake, Ninja, libvita2d and a prepared
GXP shader cache. The shader utility uses a compiler installed on your
own Vita. The supplied gameplay VPK already includes its shaders.

## Credits and licensing

This is an unofficial fan project with no affiliation with EA, Nintendo
or Sony. Need for Speed, its trademarks and the retail content belong to
their respective owners. The project distributes no retail game files.

The movie decoder includes adaptations from FFmpeg n7.1 under
[LGPL 2.1](third_party/ffmpeg-LGPL-2.1.txt). See the
[movie decoder attribution](docs/INTRO_MOVIES.md). The other project
source has no repository-wide license grant.
