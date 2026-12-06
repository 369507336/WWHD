# WWHD changelog

What changed in each version of this fork (WWHD). `CHANGELOG.md` next to this file is the upstream project's
changelog (ZeldaWWHDRecomp), kept as it comes with each upstream sync.

Frame rates below were measured in handheld on one Switch 2, at 1080p with the 120 fps setting, unless a line says
otherwise. Your numbers will differ by spot and by session.

## v0.4.0 (6 December 2026)

### Fixes

- **No crash after a long stay in the item menu.** Leaving the + menu after a few minutes in it could crash the game
  ("There was a problem"). Textures the game had not drawn for 75 seconds were thrown out (meant to be 5 minutes, but
  it counted frames as if the game ran at 30 fps, and the menus run at 120), and bringing them all back in one frame
  needed more memory blocks than the renderer could make. Unused textures are now kept for 5 minutes of real time,
  and a frame with a lot to load shares larger blocks.
- **Closing the settings menu with B no longer swings the sword.** The button that closed the menu also reached the
  game: B swung Link's sword, and in the item menu it closed that menu too. A button still held when the settings
  menu closes is now kept from the game until you let go of it.
- **Button mods ignore presses made in a menu.** With Jump anywhere on L, changing tabs with L in the item menu made
  Link jump as soon as the menu closed. The jump, the run/swim boost and the moon jump now react only to presses made
  in play.
- **Shadow flicker fix in more ship interiors.** The flickering shadow bands also showed up in a submarine, so the fix
  that was on in Beedle's shop ship only is now also on in the submarines, below deck on Tetra's pirate ship and in
  the Islet of Steel. Everywhere else it stays off, as before.
- **No letterbox while hanging or swinging on the grappling hook.** With "Letterbox while targeting" unticked, the bars
  came back while hanging or swinging after a grappling hook launch (seen in the Dragon Roost boss room). They now
  stay off. Not yet checked in that boss fight.
- **No letterbox when Link shows or uses an item.** With "Letterbox while targeting" unticked, the cinema bars
  appeared when Link held up an item that does nothing there (X with a Chu jelly), opened, drank from or caught
  something with a bottle, or set out or threw bait. These item scenes now stay without bars. Real cutscenes, the
  Wind Waker and ship warps keep theirs.
- **No more getting stuck on Quit Game in the settings menu.** Down at the end of a list jumped to Quit Game, Up from
  there went to the tabs, and Down from the tabs went back to Quit Game. Now Down stops at the last item, Right moves
  to Quit Game, and Up or Left from Quit Game goes back to the item you came from. Down from the tabs enters the page.

### Wording

- **Switch wording** (on by default, in the Mods tab). Messages written for the Wii U GamePad, the Pro Controller and
  Miiverse now say what works on this port: press + for the items and the map, touch in handheld mode, the port's
  own gyro aiming setting, and that Miiverse has closed (the Tingle Bottle is a keepsake). This includes Lesson Five
  (how to save), the Hero's Charm (how to equip it) and the treasure charts' "Select this map / to open it" (it said
  "Tap this map"). Over 50 messages, in the USA game's English, French and Spanish; German, Italian and Brazilian
  Portuguese keep the original wording for now. No game file is changed: untick "Switch wording" to see the
  original texts again.

### Controls on the Switch

- **A tap of Minus opens the map.** A quick tap of Minus opens the item menu straight on its MAP tab (the sea chart,
  or the dungeon map in a dungeon), with no flash of another tab on the way in or out. + still opens the items, and
  holding Minus still opens the settings menu. A tap with L, R, ZL or ZR held doesn't count.
- **ZL and ZR change tabs in the + menu.** ZL goes to the previous tab and ZR to the next (Items, MAP, Bottles),
  wrapping round. L still flips between the items and the map, as in the original.
- **Shortcuts: Restart and Quit** (press + in the settings menu). **A** restarts the game (back to the title screen,
  no trip through hbmenu), **+** quits to hbmenu, **Y** turns Night mode on or off, **B** closes. Restart and Quit
  are greyed out for the first 1.5 seconds, so a quick double press of + can't quit by accident; after that, one
  press does it (the "Sure?" step is gone).
- **Hold + and Minus together for 2 seconds to quit** to hbmenu, from anywhere: in play, in the item menu or in the
  settings menu (not during Prepare graphics). It runs the same shutdown as Quit Game. While both are held neither
  reaches the game or the menus (no item menu, no map, no settings menu), and letting go before 2 seconds does
  nothing. + or Minus pressed on its own works as before; it reaches the game about a tenth of a second later,
  while the port waits to see whether the other one follows. Listed in the Changes tab.
- **The game pauses when the controller goes** (on by default). If no full controller is connected for a second
  (Joy-Cons taken off, the Pro Controller switched off; a single Joy-Con doesn't count as a full controller), the
  game pauses, the sound goes quiet and the system's own controller screen opens. Connect a controller and close the
  screen, and the game carries on. Link doesn't react to the A (or L + R) you close the screen with: the game only
  gets that button once you let go of it. It waits 2 seconds after docking, undocking or coming back from the HOME
  menu or sleep, and stays out of the way during Prepare graphics. `WWHD_CONTROLLER_PAUSE=0` under `[dev]` turns it
  off.
- **Peek behind the settings menu.** With the settings menu open, hold L, R, ZL and ZR together to hide it and
  see the game as it is; let go and the menu is back where you were. The game gets none of those buttons. L and R
  now change the menu's tabs when you let go of them, so a press that turns into the four-button hold changes
  nothing.
- **No more switching to the "GamePad" notice by accident.** ZL + ZR + Minus switches between the two pictures, and
  in normal play the other one is only the game's "playing on the Wii U GamePad" notice, easy to reach with ZL and
  ZR held while aiming. It now works only with developer options shown or another controller choice.
- **No Quit button on the file select screen.** The Quit button and its X prompt never did anything on the Switch;
  they are gone. B still goes back to the title screen.

### Frame rate

- **Docked 120 fps now steps down to 90 instead of 60**, the same as in handheld. In busy views that's about a third
  more frames (panning the camera on the sea: about 99 fps, against 61 to 75 before, at the same load and
  resolution). On TVs without VRR those moments show slightly unevenly: the TV stays at 120 Hz, so each frame stays on
  screen for one or two refreshes in turn. Docked, the console doesn't send VRR to WWHD (docked VRR from system update
  23.0.0 is only for games on Nintendo's list). `WWHD_DOCKED_VRR=0` under `[dev]` restores the old behaviour.
- **No 240 fps choice any more.** The console's screen and the docked output both top out at 120 Hz. A saved 240 fps
  is read as 120.
- **The frame rate has its own section** in the Video tab, right after Resolution (it was at the bottom, under
  "Experimental features"). The orange warning there is gone: the frame rate is saved, and the Switch 2 holds 60 at
  its own clocks without an overclock. The help texts now say the same.

### Mods

- **The boost ring and the climb wheel now show on the Switch.** The run/swim boost's ring ("Sprint after a roll" and
  the boost buttons) and the stamina wheel of Climb any wall were never drawn on the Switch. They now are, with the
  same look and fades as on PC.
- **Stamina wheels: smaller, no notch, and a position setting.** Both wheels are 20% smaller, the dark notch at
  3 o'clock is gone, and the new "Stamina wheel position" option (with Climb any wall's and Run/swim speed's options)
  puts them beside the magic meter (the default), beside Link, or above Link's head. Beside the meter they follow it,
  for the small and the double meter and one or two rows of hearts.
- **New: Camera distance** (off by default, with the Camera mods). Moves the normal camera further from Link, from
  1.0x to 2.0x, up to a maximum distance (800 to 3000, default 1500) so the big rooms keep their own camera. It still
  comes in front of walls; targeting, talking, aiming and cutscenes keep their own distances. After
  targeting, the camera doesn't quite go back out to the distance you set. Sailing has its own **Sailing
  distance** (1.0x to 2.5x, 1.0x by default: the boat's camera as before) and **Sailing maximum** (800 to 4000,
  default 2500; the boat's camera is 800 to 1000, so the on-foot 1500 would have capped it). It covers the boat's
  camera and looking around in the boat.
- **New: Seamless landing** (with Jump anywhere's options, off by default). Land with a direction held and Link runs
  on at the speed he had in the air, without the landing stop. Big drops still roll or hurt.
- **New: Finishing blow pause** (Mods tab, Gameplay; **on by default with Off**). The
  game freezes for 200 ms when a blow defeats an enemy, its own hit-stop. At a high frame rate this looked like a
  stutter, so by default there is now no freeze on a kill. Short keeps at most 67 ms; Original is the game's
  200 ms. Ordinary hits (33 ms), bosses, the Darknut's armour and the Ice Arrow keep their own pause. The same at
  every frame rate. The Mods list and the mod's page show its value (Off, Short or Original) instead of On / Off.

### Changes tab

- **New: the Changes tab** in the settings menu, right after Mods. A read-only list of everything this port does
  differently from the original game, in four groups: Gameplay, Camera, Picture, Controls and screens. Each line
  has a short description, its state and whether it is a port default or your own setting. The port's defaults
  (such as Finishing blow pause, Switch wording, docked 90 fps, the resolution and upscaler, one screen, the
  controller-lost pause and the menu shortcuts) are always listed; your own settings only when they differ from the
  game. Bug fixes are not listed. In all six menu languages.

### For testers and developers

- **Five main-thread speed-ups, on by default:** in-between frames reuse the game step's light settings, cheaper
  messages between the game's threads, cheaper frame-blending bookkeeping, and faster translated maths (paired
  singles and matrices). Each passed its picture and game-state checks again before the switch (0 differences in
  their check modes; lockstep pictures within the runs' noise, game state identical). Together they take 4 to 5% off
  the game's main thread (about 0.5 to 0.6 ms a frame at Windfall, Dragon Roost and Outset village). The frame rate
  in those places doesn't change yet; the time saved is headroom. Each can still be turned off under `[dev]`:
  `WWHD_INTERP_ENVLIGHT=0`, `WWHD_FAST_SEND=0`, `WWHD_FAST_INTERP=0`, `WWHD_FAST_PSQ=0`, `WWHD_FAST_MTX=0`. The debug
  server switches each live, with a check mode: `envlight`, `fastsend`, `fastinterp`, `fastpsq`, `fastmtx`.
- `WWHD_CONTROLLER_PAUSE=0` turns off the controller pause; `WWHD_PORT_WORDING=0` the Switch wording
  (`WWHD_PORT_WORDING_TRACE=1` logs each replaced text); `WWHD_DK_TEX_IDLE_SECONDS` sets how long an unused texture
  is kept (300 seconds by default, 0 for never). `WWHD_DOCKED_VRR=0` keeps docked 120 fps on the old steady
  tiers (`=2` also hands each frame to the screen as soon as it is ready; no gain on a fixed 120 Hz signal).
- Debug server: `repeatdraw 0|1` switches the repeat-draw fast path live; `ctrlscreen` opens the controller pause on
  demand; `dockedvrr 0|1|2` switches docked 90 fps live (not saved). `perf_test.py toggle` takes a third arm
  (`--cmd-c`), and an arm can be several commands separated by `;`.
- Debug server: `hittrace rec N` records N frames one by one around a fight (frame and thread times, logic steps and how many
  the game's hit-stop held, texture uploads, shaders, file reads, sound voices, buttons); `tools/switch/hittrace.py`
  records and analyses it. It showed that the freeze on a finishing blow is the game's own hit-stop (6 logic
  steps, 200 ms), not a loading stall.
- **Screenshots and captures after a restart no longer crash (likely).** The developer options' screenshot and full
  capture write their pictures on a thread of their own, which was left behind when the game quit or restarted. A
  later session started by the debug server's restart could then crash at its first capture. Both threads now end
  with the game (`[quit] screenshot writer` and `[quit] capture writer` in the log).
- New log lines: `[controller]` (the pause and the controller screen), `[camera-distance]` (the camera's distances
  as it changes style), `[hud]` (when the boost ring and the climb wheel show, and where), `[letterbox] item scene
  bars removed` (an item scene's bars, with the camera mode and Link's status).

## v0.3.0 (1 December 2026)

### Frame rate and smoothness

- **Dynamic resolution by frame-rate tier** (Video tab, "Dynamic resolution"). It used to act only when the game fell
  below 30 fps, so it never did anything in normal play. Now it lowers the 3D resolution one level (1080p to 900p, 900p
  to 720p) when the GPU alone keeps the game from the next frame rate (60, 90 or 120 fps), and raises it again when
  there is room. It never lowers it when the CPU is the limit, and a small shortfall is not enough: 10% or more of the
  game's steps must miss the higher rate for several seconds. Forbidden Woods at 1080p: about 93 fps with it off; with
  it on, it settles at 900p and holds 120 (118.6 fps over a whole test run). The open sea, which is only about 2 fps
  short of 120 at 1080p, stays at 1080p. Outset village, where the CPU is the limit, stays at 1080p. No hitch at the
  changes. It works at 900p and 1080p (720p is the lowest level). Tested in handheld only; docked is untested.
- **New defaults: 1080p with dynamic resolution, in handheld and docked.** A fresh install now starts at 1080p in
  handheld too (it was 720p), with dynamic resolution on in both modes and the SGSR upscaler. Settings you saved
  keep what you chose.
- **No more 5 ms stalls from the shadow sync.** At the start of each frame the game could wait up to 5 ms for shadow
  work that never came (about once a minute, each a likely late frame). It now waits only while that work is actually
  running: 0 waits in every test since.

### Picture

- **New: Upscaler: Stretch, FSR 1 or SGSR** (Video tab). At 720p and 900p, and whenever dynamic resolution lowers the
  resolution, the 3D scene is enlarged to the screen's 1920x1080 before the HUD is drawn. SGSR (Snapdragon Game Super
  Resolution, the default) keeps edges sharper than a plain stretch for about 0.9 ms of GPU time a frame; FSR 1 costs
  about 2.5 ms, Stretch about 0.35 ms. At 1080p the upscaler does nothing. This replaces the FSR checkbox in the Dev
  tab.

### For testers and developers

- **Repeat-draw fast path** (`WWHD_DK_REPEAT_DRAW=1` under `[dev]`, off by default): the render thread skips repeating
  the setup of a draw that is the same object as the one before. It saves about 1.1 ms of render-thread time a frame
  at Outset village and passes its picture checks; it stays off until its slightly higher 95th-percentile frame time
  there is understood.
- **Clock texts corrected.** The log line `[switch] gpu profile 384 (fixed)` and the docs said the game runs the GPU
  at 384 MHz: that is the original Switch's profile. On the Switch 2 the game sets no clock; it runs at the system's
  own clocks (measured: handheld CPU 1100, GPU 561, memory 2133 MHz; docked CPU 998, GPU 1007, memory 3200). Only the
  texts changed; the game behaves as before.
- Debug server: `upscaler 0-2` (Stretch, FSR 1, SGSR, not saved); the `fsr` command is gone. The dynamic resolution
  line in the log (every 5 s while it is on) shows the frames a step the threads, the GPU and the planner carry.

## v0.2.0 (1 December 2026)

### Frame rate and smoothness

- **No more poor sessions.** Some starts of the game ran noticeably worse for the whole session (Forbidden Woods at
  75 to 79 fps instead of 91), with nothing changed. The cause was two of the game's threads handing work to each
  other: the one waiting for its turn kept losing the race. The waiting thread is now handed its turn directly. Over
  6 starts each: before, 3 of 6 were poor (84.4 fps on average); now 0 of 6 (90.6 fps on average), and far fewer
  steps drop to fewer in-between frames.
- **Shadow flicker fix only where it's needed.** The fix for flickering shadows at high frame rates made the game wait
  for the drawing every frame, which did cost frame rate. A play check at Windfall at night, the Forsaken Fortress
  searchlights, Dragon Roost Cavern and the Forbidden Woods found the flicker only in Beedle's shop ship, so the fix
  is now on there and off everywhere else. Outset village: 54.2 -> 59.3 fps, with more even frames. Forbidden Woods:
  90.9 -> 91.9 fps.
- **Faster drawing: the copy helper is off.** A helper thread that copied vertex data for the renderer ran too seldom
  to help, and waking it cost the render thread more than it saved. It is now off by default on the Switch 2: the
  render thread takes about 0.8 ms less per frame at Outset village (14.33 instead of 15.12 ms, 5% faster).

### Picture

- **Resolution by name: 720p, 900p or 1080p** (Video tab). The 3D scene's resolution is chosen by name. The picture
  on screen is always the Switch 2's native 1920x1080, and the HUD is always drawn at 1920x1080, also at 720p and
  900p and in Off-TV play (the GamePad picture). Nothing is drawn larger than the screen any more (1080p used to draw a
  2880x1620 picture and shrink it). A saved setting the menu no longer offers moves to the nearest level.
- **New: Sharpening: Off, Low, Medium or High** (Video tab). Crisper detail in the 3D world at any resolution,
  1080p included; the HUD is left as it is. It costs about 0.5 ms of GPU time a frame at every level; in play at
  Dragon Roost Cavern no frame-rate difference was seen. Off by default; the right level is a matter of taste.
- **FSR 1 moved to the Dev tab.** Its sharpening is replaced by the new Sharpening option. Its upscaling only works
  on a picture smaller than the screen, and both the TV and the GamePad picture now reach the screen at 1920x1080,
  so in normal play it does nothing (it was seen once, on a single smaller frame around a loading moment). A proper
  upscaler choice is planned.
- **Edge smoothing (FXAA) and Sharpening do less work on the CPU**, so the render thread spends less time on them
  (Forbidden Woods: about 0.1 ms a frame less with either on).
- **Screenshots at 1080p work.** They failed at the highest resolution, because the picture was larger than the
  screenshot copy could hold. The picture is now 1920x1080, and the copy's memory is set up once at start.

### Mods

- **No letterbox for the grappling hook.** With "Letterbox while targeting" unticked, the bars no longer appear while
  aiming, launching or swinging on the grappling hook. The bow, hookshot and boomerang use the same aiming bars and
  should be covered too, but are not tested yet. If bars still appear somewhere, the log now says which camera
  mode and state caused them (`[letterbox] bars kept`), so the case can be added.

### For testers and developers

- `[dev]` switches: `WWHD_SHADOW_RSYNC` now means `=0` the shadow flicker fix off everywhere, `=1` on everywhere
  (the old behaviour); without it, on in Beedle's shop only. `WWHD_UBO_HANDOFF=0` turns off the poor-session fix.
  `WWHD_DK_ASYNC_COPY=1` turns the copy helper back on.
- Debug server: `reload` restarts the game through the homebrew loader (no R held under kaiHEN), so `deploy` and the
  performance tests run hands-free; `sharpen 0-3` and `res [scale] [dyn 0|1]` change sharpening and the internal
  resolution live (not saved); `wwhd_debug.py pull` copies the session logs and kaiHEN's report into `build\logs`.
- New diagnostics, all off by default: the GPU passes report lists non-draw work and the swapchain wait on their own
  lines; `WWHD_RENDER_LAG=1` (how far the render thread runs behind the game); `WWHD_LATE_READ_DIAG=1|2|3` (data the
  GPU reads after the game changed it); the profiler samples the game's worker threads too.

## v0.1.1 (29 November 2026) and v0.1.0

The first versions: the fixes, frame rate work and settings described in [README.md](README.md).
