# Build a Vita VPK on Windows

Use Python 3.12, CMake 3.22 or newer, Ninja and a native Windows VitaSDK
with its libvita2d package. Put CMake and Ninja on PATH. Set VITASDK to the
SDK root or put its bin directory on PATH. The Python scripts use only the
standard library. Run these commands from the project root.

## Gameplay

With a local shader cache, run the following command in PowerShell.

    py -3.12 -B vita/package/build.py --output out/vita --work out/vita-work

Install the resulting out/vita/NFSU-Vita.vpk with your usual Vita package
installer. The title ID is NFSUT0001 and the application version is 01.50.
The build uses Release gameplay settings, including MSAA. Capture, automated
input, benchmarks and probes are disabled. A fresh build directory is used
each time. The command checks the package entries before replacing the output.
Set CMAKE_BUILD_PARALLEL_LEVEL to change the default of six build jobs.

## Make the shader cache once

The project supplies the Cg sources under vita/. Build the shader tool
separately when starting without a cache or after editing a shader.

    py -3.12 -B vita/package/build.py --output out/baker --work out/vita-work --shader-tool

1. Install out/baker/Vita-Shaders.vpk (VITAGXP01) on your Vita. The tool
   requires your existing local libshacccg.suprx in ur0:data,
   ur0:data/external or ux0:data. The builder never downloads or packages
   that module. Only the baker needs it.
2. Run Vita GXP Bake. Check ux0:data/nfsu/vita-gxp.log for successful
   writes with equal byte counts and a final complete line.
3. Copy the generated vita-*.gxp files from ux0:data/nfsu to
   out/vita-work/gxp on the PC. Run the gameplay command above.

To reuse a different cache, set DRIVE_GXP to its directory. Without this
override the builder looks in the work directory under gxp, then in
out/vita-gxp if that directory is absent. The build selects shader names
by source hash. A missing current variant requires a fresh bake.

## Dependencies and artwork

The SDK supplies libvita2d.a. The project also builds one libvita2d display
unit to share depth between render passes. The first gameplay build fetches
its source, two headers and the license from
[xerpi/libvita2d](https://github.com/xerpi/libvita2d/tree/a8f15ab09d5233f0a4e4ad0e8f6ade0da888cbed).
The work directory caches these four files. Every build checks their SHA-256
digests. For offline use, retain that cache or set DRIVE_VITA2D_SOURCE to
a checkout of the linked commit or its inner libvita2d directory.

The default LiveArea pictures are generated locally. To use your own
artwork set DRIVE_ART to a directory with indexed 8-bit PNG files named
icon0.png (128x128), bg0.png (840x500) and startup.png (280x158).

## Data on the Vita

Keep the game data separate from the VPK. Copy the following directories
from your PC installation into ux0:data/nfsu, preserving their names.

    Cars  FrontEnd  Global  Languages  Movies  SNDSTREAMS
    Sound  SpeechStreams  Tracks  fx

The optional M3 GTR files belong in ux0:data/nfsu/Addons. The full set
has M3GTR.bin, M3GTR.audio.bin, M3GTR.garage.bin and M3GTR.body.bin.
The last file supplies optional body fragments. ArtworkHD is also optional.
The game uses the original frontend images when those upgrades are absent.
Logs, capture files and test data are unnecessary. The game embeds its
compiled shaders, so it does not read the PC shader cache at runtime.
