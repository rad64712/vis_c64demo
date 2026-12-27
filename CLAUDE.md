# Winamp 2.x visualization plugin: C64 demo effects

## Goal
A Winamp 2.x vis plugin (`vis_c64demo.dll`) that plays C64-style demo effects in
random but choreographed combinations, driven by the music.

## Working with me
- I like direct criticism. Tell me when an idea is wrong and show a better path.
- Work one milestone at a time. Build, run the test host and report the results
  before moving on.

## Hard constraints
- Windows, C, Win32 API, **32-bit x86 only**. An x64 DLL will not load in Winamp 2.
- CMake + MSVC, static runtime (`/MT`, `/MTd` for debug). No redistributable DLLs.
- Use `sdk/vis.h`. It comes from the Geiss plugin repo (3-clause BSD, keep its
  license notice), because the Winamp SDK doesn't include it. Never recreate it from
  memory. If it is missing, stop and ask me.
- Winamp messages are in our own `src/winamp_ipc.h`. Add only the ones we use.
- The version is only in `CMakeLists.txt`. The DLL, the About page and the zip take it from
  there.
- This repo is public. Never commit the SDK's `wa_ipc.h`, music files or build output.
- The target is Winamp 2.95. Test only with the copy in `C:\dev\winamp-test`, and never
  touch the install in Program Files. Deploy with `tools/deploy.ps1` while Winamp is
  closed, because a loaded DLL is locked.
- Export `winampVisGetHeader` undecorated. Verify with `dumpbin /exports`.
- The plugin runs inside Winamp's process, so a crash kills the player. Check every
  allocation and handle, and free everything in `Quit`.

## Commands
Configure: `cmake -S . -B build -A Win32`
Build:     `cmake --build build --config Debug`
Package:   `tools/package.ps1` (builds and tests Release, then zips it)

Never configure without `-A Win32`. Verify the result with `dumpbin /headers`
(machine must be x86).

## Audio data
- 576 waveform samples and 576 spectrum bins per channel, 8 bits each.
- `waveformData` is declared `unsigned char` but holds signed samples. Cast to
  `signed char`.
- Successive frames may overlap or have gaps. Never treat them as a continuous stream.
- Measured in Winamp 2.95 with an MP3: the spectrum is the decoder's own MDCT data,
  amplified and cut off at 255. It jumps with the phase of the sound, so never detect
  beats from it. The waveform is exact, and the same for every file type.
- While paused or stopped, Winamp does not call Render but leaves the window open. A
  timer in the window then draws the demo without sound.
- `sRate` and `nCh` come unchecked from the input plugin. `in_mp4` 2.1 (M4A files) swaps them:
  2 Hz, 48000 channels. Never use them without a check; `host --says` tests odd values.
- `in_mp4` also gets the timing wrong: every frame shows the next 1024 samples, up to 0.1 s
  ahead of the sound, and about every 3 s it jumps back 9 blocks and repeats them. `audio.c`
  recognizes the repeated blocks and corrects the time. A WAV made from the M4A does not show
  this, so record with F8 in Winamp.
- Bass resolution is poor. Use energy and beat detection, not precise pitch analysis. Two
  filters over one block can still tell a 50 Hz kick from a bass line above 100 Hz.

## Architecture
- `src/plugin.c`    Winamp glue: header, module, Init/Render/Quit/Config, window
- `src/fb.c`        384x272 8-bit indexed framebuffer (320x200 screen plus border),
                    fixed 16-color C64 palette, integer-scaled through a 32-bit DIB
- `src/demo.c`      boot screen, layers of effects, transitions, quiet screen; the title
                    seeds everything
- `src/sprite.c`    24x21 sprites, at most 8 per raster line; `src/font.c` 8x8 characters
- `src/title.c`     track title from Winamp, with a timeout: never use plain SendMessage
- `src/audio.c`     smoothed bass, mid, treble, energy, beat flag, treble hits (hi-hats and
                    snares), 20 frequency bands from the waveform; no Windows calls
- `src/beatclock.c` learns the tempo and gives steady beats; follows the kick alone if that
                    is steady but hidden under a louder bass line. If one detector (bass,
                    kick, treble) finds nothing, another takes over. If none does for
                    2.5 s while sound plays, it makes up beats. No Windows calls
- `src/settings.c`  the user's choices in `vis_c64demo.ini` next to the DLL
- `src/dialog.c`    settings dialog and About page, on Winamp's main thread; tells the
                    demo's thread with a message, never touches its data. `src/plugin.rc`
- `src/overlay.c`   debug view of the audio analysis, F9 toggles it
- `src/recorder.c`  Debug builds: F8 records Winamp's raw data to `%TEMP%`
- `src/director.c`  decides when to change which layer; draws nothing
- `src/transition.c` mosaic, raster wipe, portal and melt; `src/shifter.c` bends and tears lines
- `src/flashguard.c` keeps back finished pictures that would flash too often
- `src/effects/screens.c`  boot screen, quiet screen and About page (F1)
- `src/effects/field.c`  smooth patterns with two dithered colors per 8x8 cell
- `src/effects/chars.c`  character plasma: 40x25 cells with growing shapes
- `src/effects/city.c`   night city: one tower per frequency band, with its reflection
- `src/effects/sky.c`    evening sky in raster lines, for the landscape, floor and city
- `src/effects/dots.c`   dot tunnel: rings around a winding path, so its outside shows too
- `src/effects/moire.c`  interference circles: only the middles move fast, or it would flicker
- `src/effects/wormhole.c` neon grid on a funnel, solved per pixel so its throat can have any width
- `src/effects/disco.c`  disco ball; its light spots are sprites that lie on the floor, the
                    wormhole or a wall. More spots would break the 8-per-line rule
- `src/effects/dancer.c` dancer: poses that are reached on the beat, which it foresees; limbs are
                    round, elbows and knees follow from hands and feet. Has the checkerboard as
                    a dance floor that stands still, with the disco ball above
- `src/effects/fireworks.c` fireworks: rockets start early to burst on the beat; every star's place
                    follows from its age, so trails need no memory. `demo.c` sets off the biggest
                    burst behind the dancer, when `dancer_struck` says so
- `src/effects/maze.c`   maze ground: random diagonals always form two mazes that never touch, so each
                    has a color; rings turn the lines by a quarter
- `src/effects/space.c`  3D rotation, clipped dots and lines with one color per 8x8 cell,
                    `multicolor_draw` for solid objects with three
- `src/effects/`    one file per effect: `init(seed)`, `update(dt, audio)`, `draw(fb)`
- `docs/`           pictures for the README, from `effect_test` (`pair_*.png`, scaled to 2x)
- `host/host.c`     32-bit test host EXE
- `host/source.c`   test signals and WAV files, delivered the way Winamp does
- `host/audio_test.c`  beat detection and beat clock; also compares tracks with their beat
                    grid, clicks for WAV files, F8 replays
- `host/demo_test.c`  the whole demo with signals or a track: timing, order, flashes
- `host/effect_test.c`  effects: C64 rules, same motion at any frame rate, titles, pictures
- `host/config_test.c`  clicks through the settings dialog, with and without a demo
- `host/sandbox.c`  gives each run its own copy of the DLL and its settings
- `host/fb_test.c`  framebuffer test: palette, clipping, border, raster line colors

## Test host
Loads the DLL as Winamp would and feeds it synthetic audio (sine, noise, silence,
120 BPM kick). Must be able to run without interaction for N frames, save chosen
frames as BMP (and PNG if easy, for viewing), and exit non-zero on failure.
Inspect saved frames before claiming that an effect works.

## Look
- Fake the VIC-II with strict rules. Do not emulate it.
- 16 fixed colors, per-raster-line color changes, 24x21 sprites, 8x8 character text.
- Target about 50 fps. All motion uses elapsed time, never frame count.
- At most three large flashes per second, for all effects together: faster flashing can
  trigger seizures. The user can turn this limit off in the settings until Winamp closes; it is
  never saved, and the effects must keep to it by themselves.
- Write original graphics, fonts and effects. Do not copy assets from existing demos.

## Director
- Slots: background, main, text, border. One effect per slot.
- Every frame: levels drive amplitude, speed and color cycling.
- On a beat: small hits only (palette step, sprite bounce, border flash).
- On a treble hit: even smaller accents (a letter hops, a ball lights up).
- Every 16 or 32 beats, or on a big energy jump: swap one layer.
- `director_fits` says which effects go together. Check pictures of new pairs.
- No clear beat: change on a timer.
- Seed the RNG from the track title, so each song gets a repeatable demo.

## Milestones
1. Oscilloscope, working in the test host and in real Winamp
2. Indexed framebuffer, palette, border
3. Audio analysis with a debug overlay; report missed and false beats at 120 BPM
4. Raster bars, sine scroller (track title), sprite chain
5. Beat clock, director and transitions. The beat clock learns the tempo from detected
   beats, fills in skipped ones, ignores phantoms between beats, and reports when there
   is no clear beat. Also: line shifter (bends or tears the finished picture), fake boot
   screen that types the track title, quiet mode with a blinking cursor, and two
   transitions (mosaic, raster wipe).
6. 3D points and lines: vector morph, dot sphere, landscape. Also twister and DYCP.
7. Lookup tables: rotozoomer, tunnel, kaleidoscope, checkerboard floor. Also fire.
8. Configuration dialog and first public release

All eight are done. Released on GitHub: 1.0.0 on 2026-12-24; 1.1.0 (Kefrens bars, M4A crash
fix), 1.2.0 (border sprites, rubber blinds) and 1.3.0 (ball knot, treble hits, M4A timing,
solid shapes instead of the rubber blinds) on 2026-12-25; 1.4.0 (big scroller, glow trails,
character plasma, night city, dot tunnel, interference circles, glass ball, portal, melt, the
flash checkbox) on 2026-12-26. There is no 1.0.1 release. There is no current milestone: agree
on a plan before starting new work.

1.5.0 is in work: it has the wormhole with its pulsar, the disco ball, the dancer, the
fireworks and the maze ground.
