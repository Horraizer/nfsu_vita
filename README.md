# ![Need for Speed Underground for PlayStation Vita](art/vita.svg)

**[Download UG Builder 58 for Windows (ZIP)](https://github.com/Horraizer/nfsu_vita/releases/download/ports-58/UG-Builder-58.zip)** | [v1.02 release notes](https://github.com/Horraizer/nfsu_vita/releases/tag/ports-58) | [Status and limits](STATUS.md)

Take a career profile from the garage to the starting grid on PS Vita.
This experimental native port of **Need for Speed Underground (2003)**
shares its race rules and vehicle simulation with Switch. Vita handles
the graphics, audio, controls and loading on the handheld.

[Switch](https://github.com/Horraizer/nfsu_switch) | **PS Vita** | [New 3DS](https://github.com/Horraizer/nfsu_3ds) | [Builder guide](builder/README.md)

## Bring your own game

**The kit contains no retail game files.** Choose one Underground edition.
The builder converts your files locally on Windows. Keep the output private.

| Underground (2003) | Choose this input |
| --- | --- |
| PC 1.4 USA, English | Installed folder containing `Cars`, `Global` and `Tracks` |
| PlayStation 2 USA | `SLUS_208.11` ISO |
| GameCube USA | `GNDE69` ISO or GCM |
| Original Xbox | `45410047` extracted folder containing `default.xbe` |

**Optional BMW M3 GTR.** For Quick Race and New Game+, select your
[matching Most Wanted PC installation](builder/README.md) or the
PS2 USA Black Edition ISO (`SLUS_213.51`). Either works independently
of the Underground source. Leave this row empty for the standard roster.

## Build on Windows

The kit includes the gameplay VPK and shaders. You can use it without VitaSDK.

1. Install **64-bit Python 3.12** with the Python launcher and Tcl/Tk.
   Extract the full kit to a short ASCII path such as `D:/UG58`.
2. For a console source or the optional BMW, install the
   [converter packages](STATUS.md#windows-setup).
3. Run **Build.cmd** at the kit root. Keep the console window open.
   If the browser stays closed, open the printed `127.0.0.1` address.
4. Choose Underground, optionally add Most Wanted, then select
   **PS Vita**. Use the file picker for large images.
5. Pick an SD folder or ZIP and an output parent outside the kit and games.
   Start the build. Wait for completion, then open `UG-vita-58` or
   extract the finished ZIP.

## Install on Vita

The **VPK** installs the application. The **data folder** supplies the game.
Transfer both from the same build.

| Windows output | On the Vita |
| --- | --- |
| `ux0/data/nfsu/` | Copy to `ux0:data/nfsu/` |
| `NFSU-Vita.vpk` | Transfer separately and install with VitaShell |

Back up `ux0:data/nfsu-saves/` before updating. Start with a fresh
`ux0:data/nfsu/` when changing editions or removing the BMW. Check for
`ux0:data/nfsu/Cars/` to catch an extra directory level.

Launch the installed application (`NFSUT0001`). Try a stock car in
**Quick Race** before continuing a saved career.

## Driving on Vita

| Action | Input |
| --- | --- |
| Steer or change lanes in Drag | Left stick |
| Accelerate / brake or reverse | R / L |
| Handbrake / nitrous when fitted | Circle / hold Cross |
| Shift up / down in Drag or manual | Right stick up / down |
| Camera / horn | Triangle / hold Square |
| Previous / next song | D-pad left / right |
| Pause / reset when available | START / SELECT |
| Confirm / back in menus | Cross / Circle |

Use the **left stick** for the car. During a race the horizontal D-pad
buttons control the playlist, including in Drag.

## Project notes

[Vita packaging and shaders](vita/package/README.md) | [Vita runtime](vita) | [Source map](STATUS.md#source-map)

Vita3K reached the title screen in earlier tests. A full run on a physical Vita remains unverified.
[Report a problem](https://github.com/Horraizer/nfsu_vita/issues) with your edition, build and steps.
Keep game files, saves and personal details out of reports.

Unofficial fan project, unaffiliated with EA or Sony. The game and trademarks
belong to their respective owners. See [credits and licensing](STATUS.md#credits-and-licensing).
