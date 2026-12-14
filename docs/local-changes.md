# Local changes in this build (test-1)

This is a personal test build of OunceWakerHD (The Wind Waker HD for Switch 2, run through kaiHEN). It adds the
changes below on top of OunceWakerHD. Everything else, and nearly all of the port, is the work of the projects
credited in README.md: OunceWakerHD, SwitchWakerHD and ZeldaWWHDRecomp.

## Fixes

- **Quit returns cleanly to hbmenu.** Before, every launch left a file-system session and three clock sessions
  open in the homebrew loader, and around the 8th launch the console crashed (error 2162-0002). Quitting now ends
  every game thread, stops the audio, closes the GPU and clock sessions and frees the game's memory before going
  back to hbmenu, so nothing is left behind. Started any other way, the game closes normally instead of showing
  "There was a problem, and the software needed to close". Details: docs/quit-to-hbmenu-troubleshooting.md.
- **Quitting through Ocarina of Time with graphics still being prepared.** Quitting could end in "There was a
  problem, and the software needed to close" when the game was started through a title that gives it a system
  resource (Ocarina of Time) while the background shader list was still unfinished. That list kept working while the
  game's memory was handed back. Quit now stops it first (up to 2 seconds; the log says "background shader list:
  stopped"), and it carries on from where it was at the next start.
- **Start-up crash fixed.** Some boots crashed right at the start (the game ran out of memory while plenty was
  free). The shader compiler was starting up at the same moment as the game's first threads; start-up now waits
  for the compiler first (about 0.2 seconds).
- **Starts from Hyrule Warriors.** kaiHEN can launch the game through titles that don't give it the usual way to
  set up memory (Hyrule Warriors is one). The game's memory is now set up another way in that case, so it starts
  there too.
- **Controls settings are kept.** Choices made in the Controls tab (button style and the rest) were lost at every
  start, because they were never read back. They now are.
- **Auto saves finish before the game closes.** Quitting while an auto save was being written could cut it off.
  The game now waits for it (at most 3 seconds).
- **No shadow flicker at high frame rates.** Shadows used to flicker at 120 fps in Beedle's rocking boat shop. The
  fix makes the shadow work wait for the drawing, which costs frame rate (Outset village 54 fps with it, 59 without),
  so since v0.2.0 it is on in Beedle's shop only, the only place the flicker showed.
- **Smooth trees.** Trees swaying, and chopped trees falling, used to judder at high frame rates. They now move as
  smoothly as everything else.
- **No smeared blur when chopping trees.** The game blurs the whole screen for a moment when a tree is chopped; at
  high frame rates that blur used to smear across too many frames. It now lasts as long as at 30 fps.
- **No letterbox while targeting, now working.** With "Letterbox while targeting" unticked in the Mods tab, the
  bars stay off for any targeting (enemies, people, signs, or nothing), including when the camera is moved with the
  right stick or you lock on mid-move, and the camera's letterbox "shift" sound is muted with them. Cutscenes,
  events, scripted cameras and minigames keep their bars.

## In-game visuals and frame rate

- **Even frame pacing on the Switch 2.** At 60 fps, frames used to arrive in uneven pairs (about 8 ms and 25 ms
  apart), so 60 looked worse than it should. Now each frame is shown at its proper time. On by default.
- **Steadier frame rate in busy areas.** When a scene sits on the line between two frame rates (for example 90 and
  60), the game now drops at once but only steps back up after about a second of headroom, instead of switching
  back and forth every few frames.
- **90 fps step on VRR screens.** At the 120 fps setting on the handheld screen (VRR), a heavy scene now drops to 90
  instead of straight to 60. Typical results: 120 indoors, 60 to 90 outdoors.
- **120 Hz for 120 fps, and a 40 fps option.** The game now asks the screen for 120 Hz at 120 fps (it stayed at 60
  Hz before). 40 fps also runs at 120 Hz, where each frame shows for exactly 3 refreshes, so it is even.
- **Switch 2's native resolution in handheld.** The Switch 2's handheld screen is 1920x1080, but the game drew into a 1280x720
  window there (the Switch 1 size) and stretched it. Handheld now gets a full 1920x1080 window.
- **Uses the Switch 2's extra CPU cores.** The Switch 2 gives the game two more CPU cores (4 and 5) that nothing
  used. The shader compiler's background work now runs there once start-up is over, taking less time from the game.
- **Frame rate choice** (30, 60, true 60, 40, 120, 240) on the settings menu's Video tab, saved and used from the
  next start.

## Look

- **Dark button style.** Controls tab > Button style > **Dark**: every button prompt in the dark grey of the HUD's A
  button. That covers the prompts in dialogue (A B X Y, L R ZL ZR, the sticks, the D-pad, + and -), the HUD's
  L/R/ZL/ZR plates and stick icons, and the X on the file select screen.

## New in the settings menu

- **Video tab:** the Switch tab is now called Video.
- **Night mode** (Video tab): a warm tint for playing late, with its strength on a slider in 10% steps. Saved.
- **Shortcuts** (press + in the menu): a small popup where each shortcut is a button. **Y** toggles Night mode
  (its tile glows gold while it is on), **A** quits (press twice: the first press shows "Sure?" for 3 seconds), and
  **B** closes it. Each tile shows the game's own HUD picture of its button, in the button style in use. The game
  stays visible behind it.
- **Delete** for each save state slot (Saves tab): press twice to confirm. Handy for clearing a state that no
  longer loads, for example one saved with old settings.
- **Quick doors and Fast scene changes: 2x or 4x** (Mods tab). 4x was the only speed before and could feel
  rushed; 2x is gentler.
- **Black fades** (new mod): scene changes fade to black instead of white. Leaving a building used to flash
  bright white, which was harsh at night.
- **No screen blur or shake** (new mod): turns off the game's full-screen blur effects (chopping trees, for
  example) and the camera shake that goes with them.
- **Dev saves** (Dev tab, with "Show developer options" ticked): ten save states of your own, separate from the
  five normal slots, each with a short note typed on the Switch keyboard. Save, Load and Delete (press twice) per
  row. Stored in `sdmc:/switch/wwhd/states/dev/` (devNN.wwstate, with the note in devNN.txt).

## Building and setup

- **setup.bat** (Windows): installs what the build needs (devkitPro's packages, the Switch 2 SDK from ouncebrew,
  drako3d and uam2 from the WWHD build tools release, Python if missing), checks the game, translates its code and
  builds `wwhd.nro` into `build\sd`. The whole run is logged to `build\setup.log`.
- **Windows build with cmake 4.5:** glslang's precompiled header is turned off (`tools/switch/build.sh`), because
  MSYS2's cmake 4.5 gives the Windows compiler a path it cannot open.
- **Nazh in the homebrew menu:** the author line now reads "centollOS, PalindromicBreadLoaf & Nazh".
- **Known-good Switch 2 SDK** (28 November 2026): libounce 20261127, libkaihen 20261127.1, ouncevk 20261123.1;
  drako3d 536c3ee and uam2 e223d98 (Mesa 26.3.0). Moving to this SDK from the 17 November one, a test save went from
  60 to 90 fps and loading felt faster. If a later SDK update makes things worse, these are the versions to go back to.

## Optional settings for testers

These go at the end of `sdmc:/switch/wwhd/settings.ini`, under a `[dev]` line. All are off unless set.

| Line | What it does |
|---|---|
| `WWHD_INTERP_UNEVEN_90=1` | On a screen without VRR (for example a 120 Hz monitor when docked), allow 90 fps too. Frames are then shown for uneven times (1, 1, 2 refreshes), which can look slightly juddery, instead of falling to 60. |
| `WWHD_DK_GPU_DRAWS=1` | Diagnostic: times each draw on the GPU and logs the costliest ones. Only useful for performance work. |
| `WWHD_INTERP_PASS_STATS=1` | Diagnostic: logs the main thread's CPU time per frame. |

### Turning this build's changes off (for comparing)

| Line | What it does |
|---|---|
| `WWHD_INTERP_EVEN_PACING=0` | Even frame pacing off. |
| `WWHD_INTERP_STICKY_STEPS=0` | The steadier frame rate off (switches back up straight away, as before). |
| `WWHD_DK_HANDHELD_1080=0` | Handheld back to the 1280x720 window. |
| `WWHD_CORE45=0` | The shader compiler stays off cores 4 and 5. |
| `WWHD_DK_WORKER_SYNC=0` | Start-up no longer waits for the shader compiler (the start-up crash can come back). |
| `WWHD_QUIT_LOADER=0` | Quit closes the game instead of returning to hbmenu. |
| `WWHD_SHADOW_RSYNC=0` | The shadow flicker fix's wait off everywhere (the flicker comes back). Without the line: on everywhere (since v0.5.0). `=2`: Beedle's shop, the submarines, Tetra's ship below deck and the Islet of Steel only, as in v0.2.0 to v0.4.0. |
| `WWHD_SHADOW_SYNC=0` | The other half of the shadow flicker fix off. |
| `WWHD_UBO_HANDOFF=0` | The poor-session fix (update_ubo hand-over) off. |
| `WWHD_DK_ASYNC_COPY=1` | The vertex copy helper thread back on (off by default on the Switch 2 since v0.2.0). |

### For developers

| Line | What it does |
|---|---|
| `WWHD_MOD_BLACK_FADES=1` / `WWHD_MOD_NO_FRAME_BLUR=1` | Turn those mods on from the start. |
| `WWHD_MOD_DOOR_EXTRA=n` / `WWHD_MOD_SCENE_EXTRA=n` | Extra game steps per frame for quick doors / fast scene changes, overriding the 2x or 4x choice (1 is 2x, 3 is 4x). |
| `WWHD_SHADOW_TRACE=1` / `WWHD_SHADOW_TIMELINE=1` | Diagnostic: shadow timing lines in the log. |
| `WWHD_DARK_TRACE=1` | Diagnostic: logs each button picture the Dark style recolours, to find any it misses. |

## Known limits

- **Outdoors at 120 fps holds about 60 to 90**, depending on the spot. The limit is the CPU, specifically the
  render thread on 1100 MHz in handheld. Lower resolution does not help. Docked is slower still: the CPU runs at
  998 MHz there.
- **Docked on a screen without VRR**, 120 fps falls to 60 outdoors (unless `WWHD_INTERP_UNEVEN_90=1`).
- No clock changes: the build runs at the console's normal clocks.
- **Camera creep:** spinning the camera with the right stick and then targeting can pull the camera in a little each
  time. It happens with the letterbox mod on or off and at 30 fps too, so it is not caused by this build's changes.
  Not fixed yet.
- **Camera against walls:** with Link pressed hard against a wall, the camera can skip a little. This looks like the
  game's own camera bumping into the wall rather than a fault, but it is being watched.

## What to report

If something goes wrong (a crash, a freeze, glitches, a failed quit), send the log from
`sdmc:/switch/wwhd/logs/` (the newest file), along with what you were doing, roughly when, and which game you
started it through. For a problem with setup.bat, send `build\setup.log`.
