# WWHD

> **The obvious elephant in the room:** I'm not a programmer or in any way a dev. These changes were made with, and
> relied heavily on, Claude. I directed the work, tested every change, and ultimately decided what
> stayed. Everything here has been played and tested by hand, but I could easily have butchered things I don't
> understand without realising, so please treat it as such.
>
> Most of the summaries and explanations were written by Claude, because I don't fully understand what they mean
> myself. I complained about the problems, and Claude set me to work on literal hours upon hours of testing to make
> sure the changes didn't make things worse.
>
> Whilst I acknowledge the inherent hypocrisy, I do work to high standards at work and have used this like any other
> tool to achieve those ends. If this rustles your jimmies, I understand and support your choice to close this tab.
> *- Nazh*

My ongoing improvements to **[OunceWakerHD](https://github.com/PalindromicBreadLoaf/OunceWakerHD)**, the Switch 2
port of *The Legend of Zelda: The Wind Waker HD*.

These are the fixes, frame rate work and personal QoL changes I've been adding while playing it on my own console, shared
here for anyone who'd like to try them and help test.

> **All the real work belongs to the original projects.** OunceWakerHD is itself a fork of
> [SwitchWakerHD](https://github.com/centollOS/SwitchWakerHD), which is a fork of
> [ZeldaWWHDRecomp](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp). The recompiler, the runtime, the renderer
> and the Switch 2 port are theirs; everything below is built on top of their work.

## What's new in v0.5.1

- **Quick songs** (Mods tab, on by default): raise the Wind Waker and a list of the songs you have learned appears.
  Choose one with up and down, press **A**, and Link conducts it for you in its time signature and at the game's
  tempo; the game then does everything it does for a song played by hand (the wind's direction, the warp map, "nothing
  happened" where a song has no effect). **B** puts the Wind Waker away, as before.
- **Conducting by hand still works:** choose "Conduct by hand" at the bottom of the list, or just move the right
  stick, and the list closes. Untick Quick songs in the Mods tab for the original conducting.
- **README fixes:** ZL and ZR switch between Items and MAP, and the setup steps say to hold Minus for the settings
  menu (a tap opens the map).

v0.5.0 brought the shadow and light flicker fix everywhere, HD 2D art and HD world textures (with your own pack),
Vibrance, Dropped items stay, + always on Items and a Minus tap on the map, the end of the Bottles tab, upstream's
smoother 60 and 120 fps fixes and the Soft chest light (off by default).
v0.4.0 brought the Changes tab, quitting with + and Minus held, the Finishing blow pause off by default, the Minus
map tap and ZL / ZR tabs, the controller-lost pause, Switch wording and docked 120 fps stepping down to 90.
v0.3.0 brought dynamic resolution by frame-rate tier, the Upscaler option (SGSR by default), 1080p as the default
in handheld too, and the end of the shadow-sync stalls. v0.2.0 brought the end of poor sessions, the shadow flicker
fix limited to Beedle's shop, resolution by name, Sharpening and no letterbox for the grappling hook.

The full list, with the numbers: [CHANGELOG-WWHD.md](CHANGELOG-WWHD.md).

## What's different in this fork

### Fixes

- **Quit returns cleanly to hbmenu.** Every launch used to leave a file-system session and three clock sessions open
  inside the homebrew loader, and around the 8th launch the console crashed (error 2162-0002). Quitting now ends
  every game thread where it stands, stops the audio, ends the shader cache writer, the log writer and the GPU copy
  thread, closes the GPU and clock sessions and frees the game's memory before handing back to hbmenu, so nothing is
  left running or open. Tested over 12 launches in a row without a problem. The full investigation is in
  [docs/quit-to-hbmenu-troubleshooting.md](docs/quit-to-hbmenu-troubleshooting.md).
- **Quitting through Ocarina of Time with graphics still being prepared.** Started through a host title with a
  system resource (Ocarina of Time), quitting could end in "There was a problem, and the software needed to close"
  while the background shader list was unfinished: its thread kept working while the game's memory was handed back.
  Quit now stops it first, and it carries on from where it was at the next start.
- **Closing the game no longer shows an error.** When the game isn't returning to a loader, it now asks the system to
  close it the normal way, instead of the program ending itself. That used to show as "There was a problem, and the
  software needed to close"; now it lands quietly on the HOME menu. On the way out, the shader caches and screenshots
  are written, any auto save in progress is finished, and the log is written and closed.
- **Works with more host titles, including Hyrule Warriors.** The game used to need a host title with a "system
  resource", a memory allowance only some games have. Ocarina of Time has one; Hyrule Warriors doesn't. When the host
  title has none, the game's memory is now set up a different way (at the top of the title's own heap, which on a
  Switch 2 title is large enough), so it starts there too.
- **Start-up crash fixed.** Some boots crashed straight away: the game was refused memory with gigabytes still free.
  Every crashing boot had the shader compiler starting up at the same moment as the game's first threads, and every
  good one had it done first. Start-up now waits for the compiler (about 0.2 seconds, at most 5).
- **Controls settings are kept.** Choices made in the Controls tab (button style and the rest) were lost at every
  start, because the Switch version never read them back. They now are.
- **Auto saves finish before the game closes.** Quitting while an auto save was being written could cut it off. The
  game now waits for it to finish (up to 3 seconds). The old save was always safe; this keeps the new one too.
- **No shadow flicker at high frame rates.** At 120 fps, shadows flickered for a frame at a time in Beedle's rocking
  boat shop. The game works out the next frame's shadows while the current frame is still being drawn; making the
  shadow work wait until the drawing has passed that point removes the flicker (the exact cause was never found).
  That wait does cost frame rate (Outset village ran 54 fps with it, 59 without), and a play check found the flicker
  only in Beedle's shop (not at Windfall at night, the Forsaken Fortress, Dragon Roost Cavern or the Forbidden Woods),
  so since v0.2.0 the fix is on there only. From v0.4.0 it is also on in the submarines, below deck on Tetra's
  pirate ship and in the Islet of Steel, after the flicker showed up in a submarine.
- **No crash after a long stay in the item menu** (v0.4.0). Leaving the + menu after a few minutes in it could crash
  the game: the world's textures were thrown out after 75 seconds unseen, and bringing them all back in one frame
  needed more memory blocks than the renderer could make. Unused textures are now kept for 5 minutes of real time,
  and a frame with a lot to load shares larger blocks.
- **Closing the settings menu doesn't press buttons in the game** (v0.4.0). B that closed the menu used to swing
  Link's sword too. A button still held when the menu closes is now kept from the game until it is let go.
- **Jump anywhere on L no longer jumps after the item menu** (v0.4.0). Changing tabs with L in the item menu made
  Link jump as soon as the menu closed. The jump, the run/swim boost and the moon jump now react only to presses made
  in play.
- **No more poor sessions** (v0.2.0). Some starts ran worse for the whole session (Forbidden Woods at 75 to 79 fps
  instead of 91): two of the game's threads hand work to each other, and the waiting one kept losing the race for its
  turn. It is now handed its turn directly. Before: 3 of 6 starts poor; now 0 of 6.
- **Smooth trees.** Swaying trees, and chopped trees falling, juddered at high frame rates because their movement was
  only updated 30 times a second. Their positions are now blended for every frame drawn, like everything else.
- **No smeared blur when chopping trees.** The game blurs the whole screen for a moment when a tree is chopped. At
  high frame rates that blur was applied once per frame drawn instead of once per game step, so it smeared across far
  too many frames. It now looks the same as at 30 fps.
- **No letterbox while targeting, now working.** With "Letterbox while targeting" unticked in the Mods tab, the bars
  stay off for any targeting (enemies, people, signs, or holding L at nothing), including when the camera is moved
  with the right stick or you lock on mid-move, and (since v0.2.0) while aiming, launching or swinging on the
  grappling hook (from v0.4.0 also while hanging on it after a launch). The camera's letterbox "shift" sound is
  muted with them. Cutscenes, events, scripted cameras and
  minigames keep their bars. The bow, hookshot and boomerang share the hook's aiming bars but are not tested yet.

### In-game visuals and frame rate

- **Even frame pacing, on by default.** At 60 fps, frames used to arrive in uneven pairs (about 8 ms and 25 ms apart),
  so 60 looked worse than it should. Each frame is now held until its proper time before it is shown. On by default
  on the Switch 2.
- **VRR on the Switch 2 screen, working.** The game now reads the screen's actual refresh rate once a second and
  whether it is a VRR (variable refresh rate) screen, and passes both to the frame interpolation, since the old
  Switch 1 method of finding them doesn't work on the Switch 2. On a VRR screen any number of frames per game step
  shows evenly, which is what makes a smooth 90 possible.
- **120 Hz for 120 fps.** The game now asks the screen for 120 Hz at 120 fps (it stayed at 60 Hz before). 40 fps also
  runs at 120 Hz, where each frame shows for exactly 3 refreshes, so it is perfectly even.
- **A 120, 90, 60 ladder instead of 120 or 60.** At the 120 fps setting, a heavy scene now steps down to 90 rather
  than falling straight to 60, so busy areas keep most of their smoothness. Typical results: 120 indoors, 60 to 90
  outdoors.
- **Tighter gating between 60, 90 and 120.** A scene sitting on the line between two rates used to flick back and
  forth every few frames, which felt worse than either rate held steady. The game now drops at once when a frame
  won't make it, but only steps back up after about a second of proven headroom. The result is fewer, cleaner
  changes and an overall smoother feel.
- **Switch 2's native resolution in handheld.** Handheld mode gets a full 1920x1080 window, matching the Switch 2
  screen, instead of the Switch 1's 1280x720 stretched to fit.
- **Resolution by name** (Video tab, v0.2.0): 720p, 900p or 1080p for the 3D scene. The picture on screen is
  always the native 1920x1080 and the HUD is always drawn at 1920x1080, also at 720p and 900p. Nothing is drawn
  larger than the screen any more, which also made screenshots at 1080p work.
- **Dynamic resolution by frame-rate tier** (Video tab, v0.3.0). Lowers the 3D resolution one level (1080p to 900p,
  900p to 720p) only when the GPU alone keeps the game from the next frame rate (60, 90 or 120 fps), and raises it
  again when there is room; never when the CPU is the limit. Forbidden Woods goes from about 93 to 120 fps at 900p;
  the open sea (about 2 fps short of 120) and Outset village (CPU-limited) stay at 1080p. On by default (with
  1080p as the default level) in handheld and docked; tested in handheld only, docked is untested.
- **Faster render thread** (v0.2.0). A helper thread for vertex copies ran too seldom to help and cost the render
  thread more than it saved; it is off on the Switch 2, about 0.8 ms (5%) less render-thread time a frame.
- **Uses the Switch 2's extra CPU cores.** The Switch 2 gives the game two more cores (4 and 5) that nothing used. The
  shader compiler's background jobs now run there, but only once start-up is over (running there during start-up was
  part of what caused the start-up crash).
- **Frame rate choice, saved.** 30, 40, 60, 120 or true 60, chosen on the settings menu's Video tab and used from
  the next start (240 is dropped from v0.4.0: both screens top out at 120 Hz; a saved 240 is read as 120).
- **Docked 120 fps steps down to 90** (v0.4.0), not 60, the same as in handheld: about a third more frames in busy
  views (about 99 fps against 61 to 75 when panning on the sea). On TVs without VRR those moments show slightly
  unevenly, because the TV stays at 120 Hz. Docked VRR from system update 23.0.0 is only for games on Nintendo's
  list, and WWHD isn't on it.

### Controls on the Switch

- **A tap of Minus opens the map** (v0.4.0): the item menu opens straight on its MAP tab (the sea chart, or the
  dungeon map in a dungeon). + still opens the items, and holding Minus still opens the settings menu.
- **ZL and ZR change tabs** in the + menu (v0.4.0): they switch between Items and MAP, wrapping round.
- **The game pauses when the controller goes** (v0.4.0, on by default). With no full controller connected for a
  second (a single Joy-Con doesn't count), the game pauses, the sound goes quiet and the system's own controller
  screen opens; connect a controller and close it to carry on. Link doesn't react to the A (or L + R) you close it
  with.
- **No accidental switch to the "GamePad" notice** (v0.4.0): ZL + ZR + Minus switches the picture only with developer
  options shown or another controller choice.
- **No Quit button on the file select screen** (v0.4.0): it never did anything on the Switch. B still goes back to
  the title screen.

### Look

- **Sharpening** (Video tab, v0.2.0): Off, Low, Medium or High. Crisper detail in the 3D world at any resolution,
  1080p included, and the HUD is left as it is. About 0.5 ms of GPU time a frame at every level; off by default.
- **Upscaler** (Video tab, v0.3.0): Stretch, FSR 1 or SGSR (the default). Enlarges the 3D scene to 1920x1080 at 720p
  and 900p and whenever dynamic resolution lowers it, before the HUD is drawn. SGSR keeps edges sharper than Stretch
  for about 0.9 ms of GPU time a frame (FSR 1 about 2.5 ms). Nothing to do at 1080p.
- **Dark button style** (Controls tab > Button style > Dark): every button prompt in the dark grey of the HUD's A
  button. That covers the prompts in dialogue (A B X Y, L R ZL ZR, the sticks, the D-pad, + and -), which are
  recoloured from the game's own icons, the HUD's L/R/ZL/ZR plates and stick icons, and the X on the file select
  screen.

### New in the settings menu

- **Video tab.** The settings menu's "picture" tab now shows as "Video".
- **Night mode** (Video tab): a warm tint with less blue light for playing late. Its strength is on a slider in 10%
  steps; at 100% green is cut to 67% and blue to 28%. Saved, and never applied to screenshots or debug captures.
- **Shortcuts** (press + in the menu): a small popup where each shortcut is a button. **Y** toggles Night mode (its
  tile glows gold while it is on), **A** restarts the game (back to the title screen), **+** quits to hbmenu, and
  **B** closes it. Restart and Quit are greyed out for the first 1.5 seconds, so a quick double press of + can't
  quit by accident (v0.4.0; Quit used to need two presses of A). Each tile shows the game's own HUD picture of its
  button, so it matches the rest of the game. The game stays visible behind it, with no dimming.
- **Switch wording** (Mods tab, on by default, v0.4.0): messages written for the Wii U GamePad, the Pro Controller
  and Miiverse say what works on this port (press + for the items and the map, touch in handheld, the gyro aiming
  setting, Miiverse has closed). English, French and Spanish; untick it to see the original texts.
- **Quick songs** (Mods tab, on by default, v0.5.1): raising the Wind Waker lists the songs you have learned; up and
  down choose, **A** plays one, conducted for you through the game's own conducting, and **B** puts the Wind Waker
  away. "Conduct by hand" at the bottom of the list, or moving the right stick, closes the list so you conduct
  yourself. Works at every frame rate setting.
- **Camera distance** (Mods tab, off by default, v0.4.0): the normal camera up to twice as far from Link (1.0x to
  2.0x), with a maximum distance so big rooms keep their own camera. Sailing has its own slider, **Sailing
  distance** (1.0x to 2.5x, 1.0x by default), with its own maximum. It still comes in front of walls; targeting,
  talking, aiming and cutscenes keep their own distances.
- **Seamless landing** (Jump anywhere's options, off by default, v0.4.0): land with a direction held and Link runs on
  without the landing stop. Big drops still roll or hurt.
- **Stamina wheel position** (Climb any wall's and Run/swim speed's options, v0.4.0): the climb wheel and the boost
  ring, now drawn on the Switch, go beside the magic meter (the default), beside Link, or above Link's head.
- **Delete** for each save state slot (Saves tab): press twice to confirm (the first press shows "Sure?" for 3
  seconds). Handy for clearing a state that no longer loads, for example one saved with old settings.
- **Quick doors and Fast scene changes: 2x or 4x** (Mods tab). 4x was the only speed before and could feel rushed;
  2x is gentler.
- **Black fades** (new mod): scene changes fade to black instead of the light grey flash the game uses when you
  leave a building, which was harsh at night.
- **No screen blur or shake** (new mod): turns off the game's full-screen blur effects (chopping trees, for example)
  and the camera shake that goes with them.
- **Dev saves** (Dev tab, with "Show developer options" ticked): ten save states of your own, separate from the five
  normal slots. Each row shows when and where it was saved, has Save, Load and Delete (press twice), and a note
  typed on the Switch keyboard. Stored in `sdmc:/switch/wwhd/states/dev/` (devNN.wwstate, with the note in
  devNN.txt).

### Every change can be switched off

For comparing with and without, each change has a switch. These go at the end of `sdmc:/switch/wwhd/settings.ini`,
under a `[dev]` line:

| Line | What it does |
|---|---|
| `WWHD_INTERP_EVEN_PACING=0` | Even frame pacing. |
| `WWHD_INTERP_STICKY_STEPS=0` | The tighter gating (switches back up straight away, as before). |
| `WWHD_DK_HANDHELD_1080=0` | The full 1920x1080 handheld window (back to 1280x720). |
| `WWHD_CORE45=0` | The shader compiler's use of cores 4 and 5. |
| `WWHD_DK_WORKER_SYNC=0` | The start-up wait for the shader compiler (the start-up crash can come back). |
| `WWHD_QUIT_LOADER=0` | The return to hbmenu (Quit closes the game instead). |
| `WWHD_SHADOW_RSYNC=0` | The shadow and light flicker fix's wait off everywhere (the flicker comes back). Without the line it is on everywhere (since v0.5.0). |
| `WWHD_SHADOW_RSYNC=2` | That wait only in Beedle's shop, the submarines, below deck on Tetra's ship and the Islet of Steel, as in v0.2.0 to v0.4.0 (faster in heavy rooms docked at 120 fps; flicker elsewhere). |
| `WWHD_SHADOW_SYNC=0` | The other half of the shadow flicker fix off. |
| `WWHD_UBO_HANDOFF=0` | The poor-session fix off (poor sessions can come back). |
| `WWHD_DK_ASYNC_COPY=1` | The vertex copy helper thread back on. |
| `WWHD_DK_REPEAT_DRAW=1` | The repeat-draw fast path on (off by default, still being tested). |
| `WWHD_CONTROLLER_PAUSE=0` | The pause when no controller is connected. |
| `WWHD_DOCKED_VRR=0` | Docked 120 fps keeps the old steady steps (60 when 120 doesn't fit, never 90). |
| `WWHD_PORT_WORDING=0` | The Switch wording (the original Wii U texts; the Mods tab's checkbox does the same). |

More testing and developer options, and the details behind each change, are in
[docs/local-changes.md](docs/local-changes.md).

## Status

**Testing.** It plays well on my console, but it needs more people and more hours on it. Expect bugs. Latest
version: v0.4.0 ([CHANGELOG-WWHD.md](CHANGELOG-WWHD.md)).

Known issues:

- Outdoors at 120 fps holds about 60 to 90 in handheld, depending on the spot. The limit is the CPU: the game's own
  main thread, and in busy places like Outset village the render thread.
- The full debug capture at 1080p hasn't been retested since the v0.4.0 crash fix.
- Spinning the camera and then targeting can pull the camera in slightly (also happens without this fork's changes).
- With Link pressed hard against a wall, the camera can skip a little (likely the game's own camera collision).
- With Camera distance on, the camera doesn't quite go back out to the set distance after targeting.

## What you need

- A **Switch 2** that can run **kaiHEN**.
- **Your own copy** of the game (USA or Europe), dumped from a disc you own.
- A **Windows 10/11 PC**.

No game files, keys or built game files are in this repository, and none will ever be shared here. You build your
own from your own copy of the game.

## Setting it up

1. Download this repository (green **Code** button, then **Download ZIP**) and extract it somewhere with about
   10 GB free.
2. Have your game ready. Any of these works:
   - the extracted game folder (with `code`, `content` and `meta` in it): name it `game` and put it next to
     `setup.bat`, and the setup finds it by itself;
   - a disc image (`.wux` or `.wud`), with its `GAME.key` and the Wii U `common.key` next to it;
   - a Cemu archive (`.wua`).
3. Double-click **`setup.bat`**. It installs what the build needs (devkitPro's packages, the Switch 2 SDK, and
   Python if it's missing), checks your game, and builds it. The first run takes 15 to 30 minutes; later runs only
   rebuild what changed. If devkitPro isn't installed yet, it sends you to devkitPro's installer first: tick
   **Switch Development**, then run `setup.bat` again.
4. Copy the contents of `build\sd` to the root of your SD card (card reader or FTP). The game folder only needs
   copying once; after a rebuild, `switch/wwhd/wwhd.nro` is enough.
5. On the Switch 2: hold **R** while starting your kaiHEN host title, then pick Wind Waker HD in hbmenu.
6. On the first start, hold **-** for half a second to open the settings menu (a tap of **-** opens the map), and
   on the **Video** tab press **Prepare graphics** at the top. The game visits every place once by itself (about 20
   to 40 minutes, best docked) so that later play doesn't stutter or show black shadows while the console builds its
   graphics.

If anything goes wrong during setup, everything it did is in `build\setup.log`: attach it to an Issue.

## Reporting problems

Open an **Issue** on this page (the **Issues** tab) and include:

- what happened and what you were doing;
- the newest log file from `sdmc:/switch/wwhd/logs/` on your SD card;
- your frame rate setting, whether you were handheld or docked, and which game you started it through;
- for a setup problem, `build\setup.log` instead.

## Credits

- **OunceWakerHD**, **SwitchWakerHD** and **ZeldaWWHDRecomp**, and everyone in their acknowledgements: the whole port.
  See their READMEs and [THIRD_PARTY.md](THIRD_PARTY.md).
- This fork's changes were made by **[Nazh](https://github.com/Nazh-AU)** with help from Claude.

## Licence

Same as the original: the Mozilla Public License 2.0 ([LICENSE](LICENSE)). Third-party code keeps its own licence
([THIRD_PARTY.md](THIRD_PARTY.md)).

## Disclaimer

An independent fan project, not affiliated with or endorsed by Nintendo. No copyrighted game data is included.
