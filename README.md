# C64 Demo for Winamp 2

A visualization plugin for Winamp 2.x in the style of Commodore 64 demos, driven by
the music: raster bars, plasma, tunnel, kaleidoscope, fire, a checkerboard floor, a
landscape made of the bass, a wall made of the track title, sprites, 3D shapes,
scrollers and more. Each track loads like a program on a C64, then the demo follows the
beat and changes one part at a time. Each title gets its own order of effects and
colors, and always the same.

## Install

1. Close Winamp.
2. Copy `vis_c64demo.dll` to the `Plugins` folder of your Winamp installation.
3. Start Winamp and open Preferences (Ctrl+P). Under Plug-ins > Visualization, choose
   "C64 Demo Visualization" and press Start.

Esc closes the window, and F9 shows what the plugin hears: levels, beats and tempo.
Other keys go to Winamp, so the player shortcuts still work.

The plugin limits large flashes to three a second, but it is still full of moving
colors. Please don't use it if you are sensitive to flashing light.

The plugin is tested with Winamp 2.95 on Windows 10. It needs no extra runtime files.

## Build

You need CMake 3.20 or later and Visual Studio 2022 with the C++ workload. Winamp 2 is
a 32-bit program, so the plugin must be 32-bit too:

    cmake -S . -B build -A Win32
    cmake --build build --config Release

The DLL is then in `build/bin/Release`. To build, test and zip a release in one step,
run `tools/package.ps1` in PowerShell.

## Test without Winamp

`host.exe` loads the plugin as Winamp would, feeds it a test signal or a WAV file
(16-bit PCM), saves frames as PNG and BMP, and checks them:

    build\bin\Release\host.exe --signal sine --frames 120 --save 30,119 --out frames
    build\bin\Release\host.exe --wav song.wav

An exit code of 0 means that every check passed. Run `host.exe --help` for all options.

## License

The code is under the MIT license, see `LICENSE`. `sdk/vis.h` is by Ryan Geiss and under
the 3-clause BSD license, see `THIRD-PARTY-NOTICES.txt`.

This project is not affiliated with Winamp or Commodore.
