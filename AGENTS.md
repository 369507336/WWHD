# Notes for agents

## Reaching the Switch: the debug server

The console runs a TCP debug server (port 6543) when **Debug server (network)** is ticked in the settings
menu (Minus, **Dev** tab: tick **Show developer options**, then **Debug server**); it starts at the next start of the game. Full reference:
[docs/debug-server.md](docs/debug-server.md).

- The console's address: `build/switch_host.txt` (first line), else `export WWHD_SWITCH_HOST=<ip>`, else
  `--host <ip>`. `build/` is not in git, so a fresh checkout needs the file written again.
- Check that it answers: `tools/switch/wwhd_debug.py ping` (or `info`: build, frame, stage, heap). If it does
  not answer, ask the user to start the game (and turn the server on if it is off); do not guess.

## Update the console

```sh
tools/switch/build.sh && tools/switch/wwhd_debug.py deploy
```

`deploy` uploads `build/switch-dk/wwhd.nro`, checks its CRC32, restarts the game and waits until it answers.
The restart (`reload`) needs the game started from the HOME-menu forwarder; from hbmenu, `deploy --no-reload`,
then ask the user to start it again.

## Debug

```sh
tools/switch/wwhd_debug.py log --save build/session.log &   # the log as it is written
tools/switch/wwhd_debug.py warps                            # the Warp tab's destinations
tools/switch/wwhd_debug.py warp 4 && sleep 10 && tools/switch/wwhd_debug.py shot build/shot.png
tools/switch/wwhd_debug.py press MINUS 600                  # buttons as if from the controller
tools/switch/wwhd_debug.py get settings.ini build/settings.ini   # SD files, relative to sdmc:/switch/wwhd
```

After a crash the server is gone with the game: ask the user to start it again, then
`tools/switch/wwhd_debug.py lastlog` and `tools/switch/wwhd_debug.py crashes --fetch build/crashes`.

Options and A/B switches for a test go into the in-game menu (Dev tab, behind its "Show developer options" checkbox), not into
`settings.ini`'s `[dev]` section; `[dev]` is for developer variables read at start (docs/switch-port.md,
"Rule for test builds").

The Switch-port agent's design and rules: [.github/agents/switch-port.agent.md](.github/agents/switch-port.agent.md).

## Performance: is a change faster or slower?

[docs/perf-test.md](docs/perf-test.md). With the console on the debug server (above):

```sh
tools/switch/perf_test.py compare-to main       # the checkout against origin/main
tools/switch/perf_test.py compare-to last-tag   # against the last release (the newest tag on origin/main)
```

It builds the baseline in its own worktree under `build/perf/` (the first time it also needs the user's
`cking.rpx`: `--rpx PATH`), builds the checkout, runs 4 interleaved boots of each (~35 minutes of console time)
and prints a verdict per scene; the console is left on the checkout's build. macOS and Linux only. Tell the user
before it starts (the game restarts several times; nobody should touch the console meanwhile), report the verdict
lines as they are, and never call a difference inside the printed interval a gain or a loss.

## Defaults are for the player

A fresh install (no `settings.ini`) must start with player defaults: debug server off, frame-rate counter
and every diagnostic, perf or capture option off, no clock set by the game (Switch 2: the system's own clocks; original Switch: stock CPU and the fixed 384 MHz GPU profile), mods off, no `[dev]` section. A new
diagnostic or test option ships off and goes in the Dev tab (its content is hidden until "Show developer options"; that checkbox is off by default). Check the fresh-install
defaults again whenever the settings code changes; a player's saved `settings.ini` keeps what they chose.

Confirmed exceptions to "mods off" (the owner's decisions; to be listed as port defaults in the planned Changes
tab):
- **Switch wording** (`port-wording`): on, because the game's own texts describe the Wii U GamePad and Miiverse,
  which do not exist here. (**Letterbox while targeting** also ships on, but on there is the game's own behaviour.)
- **Finishing blow pause** (`finishing-blow-pause`, 2026-12-05): on with the choice Off (no freeze when a blow
  defeats an enemy) at every frame rate. The game's own 200 ms hit-stop on a kill looks like a stutter at a high
  frame rate, and players took it for a bug (measured with `hittrace`: frames keep coming, the world holds 6 logic
  steps). Short (67 ms) and Original stay in the menu.
- **Dropped items stay** (`dropped-items-stay`, 2026-12-08): on. A dropped item lies 30 seconds instead of 8 before
  the game's own 2-second blink, and at most 30 wait in an area (the oldest blink first past that). Items placed in
  the level, keys, the water mode, lava and pits, and a scene change are the game's own as before.
- **Quick songs** (`quick-songs`, 2026-12-16, branch quick-songs): on. Raising the Wind Waker lists the learned songs;
  A plays one through the game's own conducting (mods/quick_songs.h). Nothing changes until the player presses A.

Was an exception, now off by default:
- **Soft chest light** (`soft-chest-light`, on 2026-12-09, off from v0.5.0): stays in the Mods tab, unticked. On the
  console (15 Dec) chests still showed bright sheets of light at the camera, so it does not yet do its job.

## Clocks

On the Switch 2 the game sets no clock and no GPU profile: it runs at the system's own clocks, the same for every
player (measured 1 Dec 2026 with a fresh `settings.ini`, the `[dk] clocks` line: handheld CPU 1100, GPU 561, memory
2133 MHz; docked CPU 998, GPU 1007, memory 3200 MHz). The apm GPU profiles in `settings_switch.cpp` (307 to 460 MHz)
are the original Switch's: Switch 2 builds skip them, so `WWHD_TEST_GPU_PROFILE` and `perf_test.py gpu-profile` do
nothing there. On the original Switch the game runs at the stock CPU 1020 MHz and, in handheld, always at Nintendo's
384 MHz GPU profile, one of its handheld profiles for games (the owner's choice, 2026-10-23, from `perf_test.py
gpu-profile`: at Outset's tall grass 307 -> 384 MHz is +4.7 fps, 384 -> 460 MHz +0.5 fps; docs/perf-test.md,
docs/switch-port.md "Settings"); a profile saved by an older version is reset to 384 at start. The menu offers no
clock or GPU profile choice. The port sets no overclock (sys-clk is the player's own): do not propose one as a fix;
speed comes from the code. Performance tests state the clocks they ran at, from the `[dk] clocks` lines. The target
is 720p (1280x720 internal) at 30 fps.

## The shader template (issue #88)

Releases attach `shader-template.sealed` from the private repository `centollOS/SwitchWakerHD-shader-manifest`,
pinned by `tools/switch/shader_template.ref`. After the test console has played, `tools/switch/update_shader_template.sh
GAME_DIR` says whether its recording adds shaders (and makes the new sealed template); `attach_shader_template.sh pin`
/ `TAG` pin and attach it. Never commit the sealed or an unsealed template, a console's `shader_manifest.bin` or any
`shadercache_*.bin` to this repository (`guard.py` refuses them). A change to the shader translation (the Latte
decompiler, translation keys) means distilling the recordings again. [docs/shader-manifest-release-plan.md](docs/shader-manifest-release-plan.md).

## Faster builds: PGO and the recompiler passes

Optional profile-guided optimisation (`-DWWHD_PGO=GEN` to train, `USE` to build; [docs/pgo.md](docs/pgo.md)), **off by
default**: a normal build and every release are not profiled (turning it on for players: issue #90). Results and dead ends in
[docs/pgo-progress.md](docs/pgo-progress.md). A profile fits the exact
code it was made from: remake it after a recompile with a changed recompiler or a change to a profiled runtime file. Never
judge speed on a training build (several times slower), and never deploy one to a console nobody can restart: a crashing
start-up needs the NRO put back by hand (FTP :5000 works when the game is not running). The write-back elision
(`tools/recomp/calleeregs.py`, `python3 tools/recomp/test_calleeregs.py`) assumes function hooks read only argument
registers; the recompiler checks that against the runtime's sources.

Before any timing, check the log's `[dk] clocks:` line: sys-clk or a saved GPU profile other than the build's default makes
numbers meaningless (docs/perf-test.md).

## The SD card without the debug server

- Best: hekate's USB mass storage (UMS). The SD mounts at `/Volumes/SWITCH SD` (FAT32): plain `cp`, then
  `sync`; the user ejects it before leaving UMS. The port's files are in `/Volumes/SWITCH SD/switch/wwhd/`.
- MTP is fragile: one operation at a time, `killall icdd` first (Image Capture grabs the device), never kill
  an MTP process mid-session, list one folder rather than the whole card. If a session fails twice, stop and
  ask the user to restart the MTP app on the console.

## Checks

Per change, run the checks that change touches (its build, the affected scenes, its own verification).
Full regressions only at checkpoints (every few integrated changes, or at the end of a milestone); bisect
if a checkpoint fails.
