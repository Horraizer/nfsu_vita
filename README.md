# Underground for PlayStation Vita

A native PS Vita port of Need for Speed Underground (2003). The renderer,
audio output, controls and loading pipeline target Vita. The career,
garage, vehicle simulation and race rules share source with the Switch port.

**[Build your copy](builder/README.md)** | **[Progress and checks](PROGRESS_50.md)** |
[Switch](https://github.com/Horraizer/nfsu_switch) |
[Vita](https://github.com/Horraizer/nfsu_vita) |
[New 3DS](https://github.com/Horraizer/nfsu_3ds)

## Build 50 on Windows

1. Get the [source ZIP](https://github.com/Horraizer/nfsu_vita/archive/refs/tags/ports-50.zip)
   and extract it to a short path such as D:/Ports/UG.
2. Install Python 3.12 including Tk. Run **Build.cmd** and select **Python packages**.
3. Select your console, the PC Underground 1.4 USA folder and the matching
   Most Wanted (2005) PC installation for the M3 GTR. The donor can be
   a folder, ZIP, 7z or ISO containing those installed files. A console
   image or a disc containing only an installer will not work.
4. Click **Check inputs**. Set up the [SDK and tools](builder/README.md#console-tools-and-installation)
   for your target, or supply a trusted local gameplay build. New 3DS
   still needs the data conversion tools. Select an output parent and
   click **Build**. Copy only the finished output. Keep your saves.

These repositories contain source and development notes. Game data and
console SDKs stay on your computer. The builder can fetch another target's
source with Git. Select the current platform to use the local checkout.

## Install on Vita

Copy the contents of the output's **ux0** directory to **ux0:**. The game
directory must be **ux0:data/nfsu/**. Transfer **NFSU-Vita.vpk** separately
and install it with VitaShell. The application ID is NFSUT0001. When
building from source, see [Vita packaging and shaders](vita/package/README.md)
for the one-time shader preparation step.

## Source map

- [vita](vita) contains platform code, Cg shaders, runtime tests and packaging.
- [switch/race_main.cpp](switch/race_main.cpp) also hosts the Vita game loop.
  The Vita CMake target selects the handheld backend.
- [src](src) and [include](include) contain the shared game systems.
- [docs](docs) includes the development archive. Historical Switch test
  results and multiplayer features there describe their original targets.

## Project notices

Unofficial fan project. The game and trademarks belong to their respective
owners. There is no affiliation with EA, Nintendo or Sony. Publication
of the source does not grant rights to game content. The movie decoder
includes adaptations from FFmpeg n7.1 under LGPL 2.1. See the
[license](third_party/ffmpeg-LGPL-2.1.txt). Other code has no
repository-wide license grant.
