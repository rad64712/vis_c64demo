# C64 Demo for Winamp 2

A visualization plugin for Winamp 2.x in the style of Commodore 64 demos, driven by the
music: raster bars, two kinds of plasma, glow trails, interference circles, a tunnel of
tiles and a winding one of dots, a neon wormhole with a pulsar, kaleidoscope, fire, a
checkerboard floor, a night city that is an equalizer, fireworks that burst on the beat,
an endless maze, a landscape made of the bass, a wall made of the track title,
wireframe, solid and glass 3D shapes, a knotted rope of balls, a disco ball, a dancer
with moves of the seventies, Kefrens bars, sprites that cross the border, small and
giant scrollers and more.
Each track loads like a program on a C64, then the demo follows the beat and changes one
part at a time. Each title gets its own order of effects and colors, and always the same
as long as you keep your settings.

<!-- pictures -->
| | |
|---|---|
| ![Dot sphere over a checkerboard floor](docs/floor.png) | ![Tunnel with stars](docs/tunnel.png) |
| ![Wireframe cube over fire](docs/fire.png) | ![Twister in front of raster bars](docs/raster.png) |

<!-- /pictures -->
## Install

1. Download the zip from the
   [releases page](https://github.com/rad64712/vis_c64demo/releases) and unpack it.
2. Close Winamp.
3. Copy `vis_c64demo.dll` to the `Plugins` folder of your Winamp installation.
4. Start Winamp and open Preferences (Ctrl+P). Under Plug-ins > Visualization, choose
   "C64 Demo Visualization" and press Start.

## Keys

| Key | What it does |
|---|---|
| F1 | About page with the keys |
| F9 | Shows what the plugin hears: levels, beats and tempo |
| Alt+Enter or double-click | Full screen |
| Esc | Leaves full screen, then closes the window |

Other keys go to Winamp, so the player shortcuts still work.

## Settings

In the Winamp preferences, select the plugin and press Configure. You can choose which
effects may appear, turn off the boot screen, keep the window on top, and decide whether
it remembers its place. Changes apply at once, even while the demo runs. Some effects
need a partner: vector shapes and the dot sphere, for example, appear only over raster
bars, the checkerboard floor, fire or the night city.

The settings are in `vis_c64demo.ini` next to the DLL. Delete that file to get the
defaults back.

## Flashing light

The plugin limits large flashes to three a second, but it is still full of moving
colors. Please don't use it if you are sensitive to flashing light.

You can turn the limit off in the settings. That lasts until you close Winamp, then the
limit is on again.

The plugin is tested with Winamp 2.95 on Windows 10. Other versions may work, but nobody
has tried them yet. It needs no extra runtime files.

## Build

You need CMake 3.20 or later and Visual Studio 2022 with the C++ workload. Winamp 2 is
a 32-bit program, so the plugin must be 32-bit too:

    cmake -S . -B build -A Win32
    cmake --build build --config Release

The DLL is then in `build/bin/Release`. To build, test and zip a release in one step,
run `tools/package.ps1` in PowerShell. It also writes the SHA-256 of the zip.

## Test without Winamp

`host.exe` loads the plugin as Winamp would, feeds it a test signal or a WAV file
(16-bit PCM), saves frames as PNG and BMP, and checks them:

    build\bin\Release\host.exe --signal sine --frames 120 --save 30,119 --out frames
    build\bin\Release\host.exe --wav song.wav

An exit code of 0 means that every check passed. Run `host.exe --help` for all options.

`config_test.exe` clicks through the settings dialog and checks what it stores.

## License

Made by Radek and Claude.

The code is under the MIT license, see `LICENSE`. `sdk/vis.h` is by Ryan Geiss and under
the 3-clause BSD license, see `THIRD-PARTY-NOTICES.txt`.

This project is not affiliated with Winamp or Commodore.
