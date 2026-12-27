# EasyJ2me — agent notes

## Product rules that must stay true

- **Button-first, controller only.** Mouse motion, buttons, wheel and touch never drive the UI.
  A/B follow the current Gizlet OS baseline (south = A, east = B); `GIZLET_SWAP_AB=1` swaps them once
  in `app_handle_pad()` for cards with the pre-update layout.
- **Fixed emulator controls.** D-pad moves focus; A confirms/runs; B backs out; X refreshes (library)
  / sends key 0 (game); Y opens the game menu / sends left softkey; SELECT opens the program menu
  anywhere; START asks "返回主页？" (A exits to the library, B keeps playing).
- **A/B after the Gizlet OS update:** SDL's south button is the physical A and the east button is B;
  `controller_button_to_pad()` maps them identity.  `GIZLET_SWAP_AB=1` still swaps both for cards
  that report the pre-update layout.
- **Default key map** (`settings_reset_mappings`): Y=left softkey, A=right softkey, B=OK, X=0,
  D-pad=arrows, left stick=2/4/6/8, L3=5, L1=1, R1=3, L2=7, R2=9, right stick left/right=* and # (up/down unmapped).
  Keys sent to the host are **J2ME key codes** (Canvas.KEY_NUM*), NOT AWT codes (v1.5.5 fix):
  OK=53 (KEY_NUM5), up=50, down=56, left=52, right=54, digits '0'..'9' (48..57), '*'=42, '#'=35,
  softkeys NOKIA_SOFT1=-6 / NOKIA_SOFT2=-7.  FreeJ2ME passes them straight to
  Displayable.keyPressed()/Canvas.getGameAction(), whose tables only know these values - the old
  AWT codes (0x26/0x0D/'q') made getGameAction() return 0 so games ignored D-pad/OK/softkeys.
  `settings_target_keycode()` and logic.c's `target_key()` both return these; negative codes are
  valid (`key != 0` checks, not `key >= 0`).
- **No synthesized buttons.** Gameplay forwards exactly the targets of held physical inputs.  The
  host applies newest-press priority for opposite directions and re-presses an older held key when
  the newer one is released (`logic.c::recompute_program_targets`).
- **No bundled commercial content.** Only the original demo `runtime/demo/BeanSaga.jar` ships in
  `runtime/demo/`; user `.jar` files are read from the J2ME directory (default `/media/tf1/EasyJ2me`) and are
  never auto-deleted.  Deleting a game only removes the file the player confirmed.
- **Display settings** has seven rows: position, mode, screen size, orientation, frame rate, game
  speed (1x-4x virtual clock, live while running), HD render (1x-4x supersampling, default 2x,
  restart to apply) and picture filter (细腻 Smooth / 关 Off, live).  Position/mode/orientation/frame
  rate follow EasyMrp: AUTO = fit, integer 2x–6x clamp to the largest fitting scale, output never
  overflows the screen.  The logical UI is 640x480 scaled by `min(w/640, h/480)`.

## 8-way D-pad / stick synthesis (2024 update)

J2ME exposes only four direction key codes, so an eighth direction is "the two
matching keys held at once".  `src/main.c` merges the physical D-pad and the
left stick into one logical 4-way set (`app_set_dir_request`) and sends keys
through `app_apply_dir_state` / `logic_direction_keys`:

- Opposite directions keep the newest press (`logic_direction_keys`).
- A press that arrives while the other axis is already held for more than
  `DIR_GATE_MS` waits one gate before committing, so a slightly late second
  button still produces a clean diagonal instead of firing the first direction
  alone.
- If both axes stay held for `DIR_NO_DIAG_MS`, the pad switches to
  "one direction at a time" (`dir_blocked`, `logic_direction_keys` keeps the
  newest axis).  This rescues MIDlets that drop both keys when they see a
  diagonal; a 4-way move is never lost.
- The right stick stays available for the key mapping (no directions): its axis sectors are sent
  through app_send_source as PAD_RSTICK_LEFT/RIGHT (and UP/DOWN if mapped).  `settings_load()`
  migrates the old default map (L2=1, R2=3, right stick 7/9) to the new one only when the saved
  values are still the old defaults (`mapping_version` < 2 / < 3).
- While an overlay (program menu, confirm dialog) is open, directions go to the
  menu again; `app_release_all_sources` clears both the logical set and the keys.

Scripted captures support the pad: `u`/`d`/`l`/`r` press, `x-` releases, so
`--keys F,ur,u-,r-` holds Up+Right and sends `K + 38`, `K + 39` together.

## Protocol between the native front end and the Java host

`src/host.c` starts `java -Xmx512m -Djava.awt.headless=true -cp <host.jar>:<api.jar>
org.recompile.freej2me.EasyJ2meHost` with the working directory set to `<save_dir>/session`.
**v0.3.0: no bundled JRE.**  `gizlet.toml`'s `[[packages]]` declares
`runtimes = ["github.com/gizlet/runtime-java"]`; Gizlet OS installs/mounts that shared OpenJDK 21
LTS runtime read-only and describes it in `GIZLET_RUNTIMES_JSON`
(`[{"id":"io.gizlet.runtime-java","mount_names":[...],"path":"..."}]`).  `runtime_java_mount_path()` in
main.c parses the JSON and `app_resolve_java()` uses `<path>/bin/java` (also sets JAVA_HOME for the
Java child).  Resolution order is `EASYJ2ME_JAVA` (workstation override), `GIZLET_RUNTIMES_JSON`,
`JAVA_HOME`, `GIZLET_TOOLSET_*`, `PATH`; the old `<app_dir>/runtime/jre` fallback and bundle
extraction are gone.  The app no longer ships `runtime/jre.tar.gz`.
On the device the host jars ship inside the `.gzl` (`runtime/bin`), while the game library
default lives at `/media/tf1/EasyJ2me` (TF card, created when missing and used if writable);
an existing `/media/tf1/EasyJ2me` is accepted even if only readable (a TF folder made by root/PC);
only a missing/inaccessible one falls back to `/home/EasyJ2me`, then `<save_dir>/j2me`.  A stale
`settings.data_dir=/home/EasyJ2me` (old default pinned explicitly) is cleared so the new default applies.  On the
first launch that picks the TF default, JARs found in the old `/home/EasyJ2me` are copied there
once (`migrate_legacy_jars_once`, marker `<save_dir>/.migrated-tf1`; the old folder is kept).  `apps/j2me/BeanSaga.jar` ships in the package as the default library seed.

- `start.txt` (written by `host_write_start_file`):
  `WIDTH\t<n>`, `HEIGHT\t<n>`, `WORK\t<game dir>`, `PATH\t<absolute jar path>` — one field per line
  so spaces/tabs in paths can never shift columns.
- `input.bin` is opened lazily by `host_open_input()` (also from `host_append_input()`): the
  JVM may create it long after the fork on a slow handheld, and host_start only waits 400 ms now.
  Before this, in-game keys were silently dropped when input_fd was still -1.
- `input.bin` — appended by `host_send_key()` as `K + <keycode>\n` / `K - <keycode>\n` (space separated)
  and flushed with `_commit`/`fsync`.  The Java host keeps a byte offset and consumes only complete
  lines; it never truncates the file (that raced and swallowed commands).  Game speed changes
  while a game runs are appended as `S <factor>\n` (`host_send_speed`).
- `frame.raw` — 240*320 little-endian RGB565 canvas written with `"rws"`; `frame.seq` — one byte
  incremented after each frame; `frame.size` — `"W H"` of the MIDlet's real LCD (written every
  200 ms and at start).
- `audio.pcm` — signed 16-bit LE stereo PCM at 22 050 Hz; SDL's audio callback reads it and applies
  the user volume.
- **Non-blocking start (v1.4.0):** `app_start_program()` only forks the host and arms
  `host_wait_start` + 40 s deadline; it never waits on the UI thread.  `app_poll_start_wait()` runs
  from `app_tick_maintenance()` and finalises the start when `host_session_files_ready()` or shows
  the failure toast.  The logic is switched to APP_SCREEN_RUNNING immediately, `starting_program`
  keeps the loading panel visible (drawn UNDER overlays in ui_draw_scene), and `app_handle_pad()`
  swallows game buttons while starting except SELECT, which opens the program menu over the
  loading screen (`--scenario loadingmenu` capture proves it).  Capture code waits for the async
  start itself.
- **Readiness:** the native side treats `frame.raw` + `input.bin` existing as "host started" and
  draws immediately.  While running, it polls host.log every 400 ms for `{"ok":false,"error":...}`
  (a MIDlet crash leaves the Java process alive) and turns it into a `"<game> 运行出错：..."` toast.
  frame.raw is w*h RGB565 (not fixed 240x320).  Never poll the stdout pipe in a blocking way inside the frame loop: on
  Windows an empty pipe blocks `read`/`PeekNamedPipe`, which used to hang the preview.  The pipe is
  only used to drain startup diagnostics; `host_poll_status` must stay non-blocking.

## Diagnosing Java launch failures

The Java host's stdout/stderr are redirected to `<save_dir>/session/host.log` (not
a pipe nobody drains: a full pipe would block the JVM).  When the host dies before
its session files appear, `app_wait_host_status()` asks `host_log_tail()` for the
reason and puts it in the toast.  `host_log_tail()` skips the launch header lines
and, if the log holds `EASYJ2ME {"ok":false,...,"error":"..."}`, decodes that JSON
error field (including \uXXXX escapes) and any stack-trace lines after it; without
a status line it falls back to the last non-header lines.  The full log is copied
to `<save_dir>/host.log`.  The toast wraps onto multiple lines when the text does
not fit one line (`render_toast` + `ui_wrapped_lines`).  The child also records
`execv(<java>) failed: <errno text>` when the binary cannot be executed at all.
On POSIX the JAR is handed to Java through an ASCII-only symlink `<save_dir>/session/game.jar`
(`host_launch`) because `sun.jnu.encoding` may be US-ASCII under the launcher's locale and
`java.io.File` would then report a Chinese-named JAR as missing; the kernel resolves the symlink
target's raw bytes.  The original path is kept in the log header (` jar: ...`, skipped by the
toast filter).  Java also gets `-Dfile.encoding=UTF-8 -Dsun.jnu.encoding=UTF-8` on POSIX.  `EASYJ2ME_DEBUG_PATHS=1` makes
the native side print the resolved java/app/save paths to stderr (desktop preview
only).

## Packaging

- `gizlet.toml`: `id = "dev.easyj2me"`, `hosted = "gizlet.io/beilifeiyue/ej2me"`,
  `entry = "bin/easy-j2me"`, `category = "game"`, `subcategories = ["emulator"]`; no `runner` or
  `payload`; v0.3.0 declares `runtimes = ["github.com/gizlet/runtime-java"]` on its only package.
- `scripts/dev.py package` builds the aarch64 binary (`zig cc -target aarch64-linux-gnu.2.36`, only
  SDL2 linked), stages `bin/easy-j2me`, fonts, licences and the host jars
  (`runtime/easyj2me-host.jar`, `runtime/j2me-cli.jar`), copies `runtimes` into manifest.json and
  writes `dist/dev.easyj2me-<version>-aarch64-unknown-linux-gnu-lite.gzl` (no JRE since v0.3.0;
  the .gzl is only a few MB).  The old bundled-OpenJDK8 helpers/find_base_runtime/build_jre_archive
  were removed from dev.py.
- Icon: the hand-made `assets/icon-user.png` / `store/icon.png` (orange gradient tile, dark navy coffee-cup
  glyph directly on the tile, navy "EasyJ2me" underneath; full-bleed 512x512 RGB PNG).  `scripts/make_art.py`
  reads `store/icon.png` for the cover/preview sizes and `draw_logo()` in `ui.c` draws the same mark.
  `scripts/normalize_icon.py` flattened an earlier rounded-corner source; `scripts/icon_design.py` is only
  the old fallback when no `store/icon.png` exists.
- Emulated screen size: `Settings.screen_size` (a `ScreenSizePreset`, default 240x320) is a row in
  Display settings; the JAR "AUTO" detection was REMOVED in v1.5.0 (almost never found a hint).
  `settings_step_screen_size()` just wraps the presets.  `host_launch()` passes width/height in
  start.txt (from `app_cur_settings()`), the Java host builds `MobilePlatform(w,h)` and `writeFrame()`
  uses the raster's real `w x h` (stride w) and writes `frame.size` BEFORE `frame.seq`; native
  `host_take_frame()` reads `w*h*2` bytes and `app_update_lcd_texture()` recreates the RGB565 texture
  when the size differs (buffer 800x800).  Preview/capture: `--lcd 320x240` selects a preset.
- Per-game profiles (v1.5.0, "游戏专属配置"): `GameProfile profiles[GAME_PROFILE_MAX]` + `profile_count`
  + `Settings game_settings` (edit buffer / effective settings) + `editing_profile` / `active_profile`
  on App; persisted in `<save_dir>/profiles.ini` (tab-separated `p_<i>=rel_path enabled screen_size
  position mode orientation frame_rate mapping[22]`).  Y game menu rows: 0 add favourite, 1 remove
  favourite, 2 game config, 3 sort, 4 delete, 5 back.  The config overlay (`OVERLAY_GAME_CONFIG`,
  logic fields `game_config_focus` / `game_config_enabled`) has [0] enable switch, [1] display
  settings, [2] key mapping; opening those sets `logic.overlay_back = OVERLAY_GAME_CONFIG` so B
  returns there (handle_display/handle_mapping use `overlay_back ?: OVERLAY_ROOT_MENU`).
  main.c `app_profile_sync()` (after input in app_handle_pad) starts/ends editing: entering loads the
  focused game's profile into `game_settings` and points `logic.settings` at it; leaving copies back
  and saves.  `app_cur_settings(app)` returns `logic.settings` (the profile buffer when editing or
  when an enabled profile is running) — mapping lookups, render_scene, host_launch use it.
  `app_apply_profile_for_start()` switches to the enabled profile for the launched game;
  `app_end_active_profile()` restores `&app->settings` + global frame cap.  SAVE_SETTINGS handler
  saves profiles while editing/active, otherwise settings.ini.  Switch OFF = system settings.
  Capture scenarios: `gamecfg` (static overlay), `gamecfgflow` (scripted pad path -> writes
  profiles.ini), `profilegame` (enabled profile with 320x240 -> start.txt WIDTH 320).
- UI type: `logic.h` defines `FONT_CAPTION=24`, `FONT_BODY=26`, `FONT_TITLE=34`,
  `FONT_HEADER=40`; `ui_text`/`ui_text_width` enforce the 24 px floor at 640x480 and the layouts
  are sized for it (library rows 60 px, two-line hint footer, full-height 608 px overlays).
  After adding UI strings run `scripts/subset_font.py` so the bundled font has the glyphs.
- v0.3.0: the bundled OpenJDK 8 runtime was removed.  The app depends on the official shared
  `github.com/gizlet/runtime-java` (OpenJDK 21 LTS JRE, Gizlet OS 0.11.9+), installed once by
  Gizlet OS and exposed via `GIZLET_RUNTIMES_JSON`.  The old `EASYJ2ME_TRIM_JRE`/`EASYJ2ME_JRE8`
  packaging paths, BUNDLE_MARKER and extracted `<save_dir>/jre` are obsolete; `scripts/trim_jre.py`
  is left only as legacy unused source.  Runtime error/about texts and `licenses/runtime-java8/`
  are updated/removed accordingly.  Windows preview tests with a JDK 21 JRE (Temurin 21.0.13.1)
  passed for the IME TextBox, 剑齿虎之怒 and CS狙击精英, including a run resolving the JRE path from
  GIZLET_RUNTIMES_JSON alone.
- The `.gzl` zip must not contain symlinks; all files are regular files inside the zip.
  `check-project.py` must report 0 errors before publishing; `scripts/dev.sh` is the documented entry.

## Hosting and publishing

Published from this computer to a hosted Gizlet with `gizlet-publish.py` (skill revision
`f41f812c2a595bb29c8a15e58f8b48de0805a611`).  Only the development channel is requested for the
first release; do not promote to stable without the player's approval.  Never commit tokens or
`dist/*.gzl`.

- v1.5.1: the game-config switch drew its value over the right arrow (fixed: reserve the arrow width;
  description now follows the state: 开/关).

- v1.5.6: Connector.open(String)/(String,int)/(String,int,boolean) implemented (http/https via java.net.HttpURLConnection in
  api/org/recompile/mobile/MobileHttpConnection.java, socket:// via MobileSocketConnection); openInputStream/OutputStream/
  DataStream delegates. FreeJ2ME had these commented out -> NoSuchMethodError at startApp for many large/online games.
  RecordStore: MobilePlatform.dataPath is set to the absolute WORK dir in EasyJ2meHost.main (was "" while user.dir
  pointed at j2me -> relative rms paths landed in the wrong cwd) and RecordStore creates the parent dirs of rmsFile
  (record-store names containing a slash). Temporary v1.5.2-5.5 key diagnostics removed again. Capture --keys also
  accepts y/a (PAD_Y/PAD_A softkeys through the pad path).

- v1.5.7: perf - frame.raw/frame.seq are opened "rw" (was "rws": two O_SYNC flushes per frame made games crawl
  on device); writeFrame reuses int[]/byte[] buffers and does one getRGB for the whole image. MIDletLoader
  describeFailure() unwraps InvocationTargetException etc and appends the cause + top stack frames to the
  on-screen error.

- v1.5.8: Gizlet OS has no system fonts -> AWT SunFontManager threw "Probable fatal error: No fonts found." in any
  MIDlet that creates a Font (visible after v1.5.7 unwrapped InvocationTargetException). assets/fonts/
  GizletSans-Regular.ttf is a ~9.8MB sub set (ASCII/Latin/punct/kana/CJK 4E00-9FFF/fullwidth) of GizletSans.
  host_launch() writes <session>/easyj2me-fonts.conf (dir=<app_dir>/assets/fonts, cachedir=<save_dir>/fontcache)
  into HostPaths.fontconfig; host.c sets FONTCONFIG_FILE in the POSIX child before execv (Windows path unchanged).

- v1.5.9: v1.5.8's FONTCONFIG_FILE did not help on the device (still "No fonts found"). Now host.c also passes
  -Dsun.java2d.fontpath=<app_dir>/assets/fonts to the Java child (HostPaths.fontdir). SunFontManager (JDK8)
  reads that property and scans the dir directly with registerFontsInDir / registerFontsOnPath, bypassing
  fontconfig. See SunFontManager.java lines ~478-519 (dbgFontPath) and loadFonts() ~3316.

- v1.5.10 perf investigation: the remaining slow-down after v1.5.7.  Native main loop used to sleep 16 ms in
  SDL_WaitEventTimeout after every present while a game was running; with PRESENTVSYNC that doubled the frame
  interval (16 ms vsync + 16 ms sleep).  Now wait=1 ms while RUNNING && overlay==NONE (frame_cap still wins).
  Java hostLoop pace 16.7 -> 8 ms.  writeFrame reads the TYPE_INT_ARGB raster's DataBufferInt directly
  (no getRGB copy; falls back if the raster is not plain).  MIDletLoader.instrument() skips ASM entirely when
  the class bytes do not contain "getResourceAsStream" (huge class-load win on slow CPUs).
  Env-gated diagnostics: EASYJ2ME_PROFILE=1 -> Java EASYPROF (hostLoop iters/frames/drain/pump/writeFrame ms per
  2 s) + EASYHOT (20 ms stack sampler) lines in host.log, and native EASYPROFN (iters/renders fps per 2 s) on
  stderr.  EASYJ2ME_AUTOSTART=1 (preview only) starts program 0 in windowed mode for perf runs.
  Simulation harness: build/_perftest.py - pins preview+java.exe to CPU 0 (psutil) and runs N python hogs on
  the same core.  RK3326 (4x Cortex-A35 1.3GHz) ~ 8-10x slower than this Ryzen 8845H core -> hogs=9.
  Measured 帝王三国 menu: desktop ~27 fps; 9 hogs ~12.5 fps; sampler: game thread sleeps ~90% (its own frame
  pacing), the rest is Java2D software paint (sun.java2d.loops.MaskBlit.MaskBlit = alpha blits) -> the
  unavoidable part on a slow CPU; our own IO now costs < 1 ms/frame.

- v1.5.12: right stick was never sent (app_handle_axis returned early for !left) - its sectors now go through
  app_send_source(PAD_RSTICK_UP/DOWN/LEFT/RIGHT) like the triggers.  Probe toast also shown from app_send_source
  (L2/R2/right stick).  app_copy_host_log now also writes <data_root>/easyj2me-last.log (TF card) so the player
  can send us the log.  Java logs "EASYKEY +/- <key> -> <current Displayable class>" to host.log.
  capture --keys accepts < > (right stick left/right through app_handle_axis).

- v1.5.13: device log showed RecordStore still failing with ENOENT: /home/EasyJ2me/./rms/<app>/<name> =>
  RecordStoreException in the MIDlet startApp.  /home/EasyJ2me (WORK) exists but the app cannot create files in
  it.  EasyJ2meHost now probes by creating <work>/rms/.easyj2me-write-test; if that fails it sets
  MobilePlatform.dataPath to <session>/j2me-data/ (dataDir.getAbsoluteFile().getParentFile()).  Log prints
  "EASYJ2ME rms probe: ... ok=false" and "EASYJ2ME RMS dir fallback: ...".  Keys were confirmed delivered in
  that log: EASYKEY +/- 56/54/-6 -> CGame.

- v1.5.14: app_finish_game_exit() now always calls app_copy_host_log(), so the log is refreshed on a normal
  user-initiated exit too (before it was only copied on error / MIDlet self-exit paths).

- v1.5.15: device log for 萌之少女-魔法方块 showed keys delivered to its Canvas class f, RMS probe ok=true, but no
  reaction.  Disassembly: its keyPressed compares keyCode directly with Nokia codes (-1 up, -2 down, -3 left,
  -4 right, -5 fire, -6/-7 soft) and never calls getGameAction / KEY_NUM constants.  Added Settings.key_compat
  (settings.ini key_compat=0/1): 0 = standard J2ME KEY_NUM (50/56/52/54/53), 1 = Nokia -1/-2/-3/-4/-5 for
  directions/OK (softkeys -6/-7, digits, * # unchanged).  settings_target_keycode(const Settings*, target) now
  takes settings; logic.c target_key() gets the same pointer.  UI: 4th row "按键兼容" in 机型与声音 (phone
  overlay, row_h 68/gap4 for 4 rows) toggles it (handle_phone now wraps over 4 fields).

- v1.5.16: key_compat now has 3 values: 0 standard KEY_NUM, 1 Nokia -1..-5, 2 "both" = send standard code then
  the matching Nokia code (50->-1, 56->-2, 52->-3, 54->-4, 53->-5) on press and both releases.
  settings_alt_keycode(settings, primary) returns the secondary code only when key_compat==2.
  main.c sends the alt right after host_send_key in app_send_source, app_send_dir_key and the
  LOGIC_EFFECT_J2ME_EVENT handler.  Caveat: getGameAction() accepts both sets, so games using it get two
  events per press (double step) in "both" mode; games that compare keyCode directly (e.g. 萌之少女) only
  match one.  handle_phone cycles key_compat over 3; phone overlay value shows 标准 KEY_NUM / Nokia -1..-5 /
  两者都发.  Scan: 新西游记/CS斩首行动/飞镖/1943 use getGameAction; 剑齿虎/涂鸦/萌之少女 do not.

- v1.5.17: looked at J2ME Loader (nikita36078) source: its default android map sends KEY_UP=-1 KEY_DOWN=-2 KEY_LEFT=-3
  KEY_RIGHT=-4 KEY_FIRE=-5 (defined in its Canvas), softkeys -6/-7; its getGameAction() table knows both those
  and KEY_NUM2/4/6/8/5.  Layout options: default/Siemens (-59..-62)/Motorola/Nokia E62/custom.
  So changed our default key_compat to 1 (Nokia -1..-5) and mapping_version<4 migrates to it.
  Verified in preview with default: 剑齿虎 up (键码 -1) still switches 开始游戏→退出游戏, darts OK (键码 -5)
  still leaves SOUND→main menu.  key_compat 0 (KEY_NUM) / 2 (both) remain available in 机型与声音.
  tests: the running-logic block pins s.key_compat=0 because it asserts the KEY_NUM codes.

- v1.5.18: removed Settings.key_compat / settings_alt_keycode / the '按键兼容' 4th phone row and all
  dual-send code.  Key codes now follow the existing 手机机型 (Settings.phone) setting:
  新 PHONE_GENERAL=4 '通用' (default) -> Nokia -1..-5; PHONE_NOKIA -> same -1..-5; PHONE_STANDARD -> KEY_NUM
  50/56/52/54/53; PHONE_SIEMENS -> dirs -59/-60/-61/-62, soft -1/-4, fire -5; PHONE_MOTOROLA -> up -1,
  down -6, left -2, right -5, fire -20, soft -21/-22 (J2ME Loader layouts).  mapping_version<5 migrates
  phone=PHONE_GENERAL; save writes mapping_version=5.  phone overlay back to 3 rows (86px).  Tests assert
  each phone model's codes.  Preview: phone capture shows 手机机型=通用; 剑齿虎 up -> 键码 -1 works.

- v1.5.19 perf pass 1 (audit follow-up):
  * ui: the background (32 gradient bands + 3 ui_circle rows + dot grid ~1500-2100 SDL_RenderFillRect per frame)
    is now rendered once into a target SDL_Texture (J2meUi.bg_cache/bg_cache_width/bg_cache_height) by
    render_background(); render_background_draw() keeps the old code (also the fallback when SDL_SetRenderTarget
    fails).  Destroyed in ui_shutdown; rebuilt on window size change.
  * removed the temporary v1.5.11 probe toast (app_key_probe_toast) and the Java EASYKEY print (v1.5.12).
  * host.c: host_send_key() no longer fsync()s after every write, host_flush_input() is a no-op (write() is visible
    through the page cache; the double fsync per key only added latency).
  * main.c app_tick_maintenance: removed the per-1ms-tick host_pump_audio() 'P' write (Java hostLoop already pumps
    audio each iteration).  capture_game_pump/script still call it (harmless).
  * PlatformGraphics: scratchImage/scratchInts reuse for drawRGB, drawPixels(int[]/short[]/byte[]) and
    manipulateImage result (was new BufferedImage/new int[] per call).  flushGraphics: fast path when untranslated,
    unclipped, both TYPE_INT_ARGB and the source rect is fully opaque -> row System.arraycopy (else old
    getSubimage+drawImage path keeps alpha blending correct).
  * EasyJ2meHost.writeFrame: rgb565 = ((p>>8)&0xF800)|((p>>5)&0x07E0)|((p>>>3)&0x001F).
  Measurements (preview, 帝王三国, 14 s steady, pinned core, preview+java CPU time): base v1.5.18 3.58-3.81 s,
  new 2.89-3.06 s (~20% less CPU); fps unchanged ~27 (game-paced). hogs=9 runs are very noisy.
  'EASYBG cache built' temp print confirmed SDL render target works in the preview (software) renderer.

- v1.5.20 perf pass 2: adaptive idle poll in the main loop: last_activity_ms is set whenever app.dirty was true after
  app_tick_maintenance (new frame) or SDL_WaitEventTimeout returned an event; when RUNNING && overlay NONE the
  tick is 1 ms while idle<80ms, 4 ms up to 300ms, 16 ms after that (was unconditionally 1 ms).  host_status_error()
  now remembers host.log's size in g_host.status_checked_size and skips the 64KB tail read+malloc when the size
  did not change (host.log only grows).  Experiment: -XX:+UseSerialGC on the java command line made no clear CPU
  difference (3.22/3.00 vs ~3.0 s), so it was reverted - default GC stays.

- v1.5.21: 机型与声音 overlay now has only 2 rows (手机机型, 音量) - the duplicate 帧率 row was removed; the frame cap is
  edited in 显示设置 only (still Settings.frame_rate, unchanged).  handle_phone wraps phone_focus over 2 and only
  edits phone/volume; panel height 380.  Tests check that phone settings no longer touches frame_rate.
  Perf: Java hostLoop pace changed 8 ms -> 4 ms (nextFrameNs += 4000000L) - measured steady fps on 帝王三国
  27-29 -> ~29-32 (avg ~30).  2 ms pace gave no further gain (29.1) so 4 ms was kept.

- v1.5.22: (a) Fonts now follow J2ME Loader's resolution table (Font.java, both freej2me-master/src/javax and api
  copy): SCREEN_SIZES {128,176,220,320} x small/medium/large {9,13,15 / 13,15,20 / 15,18,22 / 18,22,26} px, chosen
  by max(Mobile.getPlatform().lcdWidth,lcdHeight) (>320 -> last row).  Font.getFont now caches by face/style/size
  and clears the cache when the LCD size changes; defaultFont is recreated per screen.  PlatformFont derives the
  AWT size like J2ME Loader: probe size=target -> px = target*target/metricsHeight -> deriveFont(px); exposes
  getHeight()/getAscent() used by Font.getHeight()/getBaselinePosition().  Verified with build/FontTest.java:
  240x320 -> 18/22/26, 176x220 -> 15/18/22, 320x240 -> 18/22/26.
  (b) bundled-game mentions removed: gizlet.toml description/descriptions, store/about.en/zh, ui.c About lines,
  README; scripts/dev.py package no longer stages apps/j2me/BeanSaga.jar nor requires sample_jar.
  (c) default data dir order now /media/tf2/EasyJ2me -> /media/tf1/EasyJ2me -> /home/EasyJ2me -> save_dir/j2me
  (main.c roots[3]); migrate_legacy_jars_once runs for any /media/* default.  Gizlet OS reality: /media/tf1 is a
  globally read-only bind mount (gizlet-mount-data), /media/tf2 FAT/exFAT is root 0755 (read-only to apps); only
  the fs.external host-broker permission can mkdir on TF2 (not declared).  So mkdir usually fails -> existing
  readable folder accepted as before, else next candidate; writable data (RMS) already falls back to session
  via the v1.5.13 probe.

- v1.6.0: rewrote the public description texts (gizlet.toml description/descriptions, store/about.en.md,
  store/about.zh-CN.md, UI About overlay lines, README intro): no EasyMrp mentions, no bundled/no-games/
  changelog style sentences - just what the app is and does.  Version 1.6.0, promoted to the stable channel
  (first formal release) after a dev upload.

- v1.6.1: removed the remaining test/diagnostic hooks: EASYJ2ME_PROFILE (native EASYPROFN block, Java EASYPROF
  timing + EASYHOT stack sampler + PROF flag), EASYJ2ME_AUTOSTART, EASYJ2ME_DEBUG_PATHS/bundle_debug prints,
  g_render_count, and the unconditional Java 'EASYJ2ME rms probe...' / 'RMS dir fallback' printlns (the RMS
  probe/fallback logic stays, only the prints are gone).  hostLoop simplified (no prof accumulators).
  Kept: the EASYJ2ME {...} status line and host.log header (host_status_error depends on them), silent developer
  env overrides EASYJ2ME_JAVA/DATA_DIR/JAVA_OPTS/FONT/WINDOW, and the --capture-* preview options.

- v0.1.1 (new address): the old hosted gizlet gizlet.io/beilifeiyue/easyj2me (id dev.easyj2me) was deleted via the Gizlet publish console (the API DELETE returns browser_required), then a new hosted gizlet was created at gizlet.io/beilifeiyue/ej2me with the same id dev.easyj2me and version 0.1.1.  EASYJ2ME_VERSION = 0.1.1.  First build v0.1.1-dev.1 = stable (build #1).  Old URL now 404; new API /api/v1/gizlets/gizlet.io/beilifeiyue/ej2me.

- v0.1.2: (1) J2ME directory menu replaced by 3 fixed 程序安装位置 options: /home/EasyJ2me, /media/tf1/EasyJ2me,
  /media/tf2/EasyJ2me (directory browser / apply / parent / default entries gone; DIRECTORY_ENTRY_PRESET).  A
  confirms: if the folder does not exist ensure_dir is tried; if still missing or unreadable -> toast
  '无法使用该目录' and stay in the menu.  On success data_root + settings.data_dir = path, programs refreshed.
  Root menu label now '程序安装位置' / 'Install location'.  (2) per-jar writable data: host_launch computes
  <save_dir>/j2me-data/<jar stem> (app_game_data_dir) and passes DATA\t<path> in start.txt (HostPaths.data_dir,
  host_write_start_file).  EasyJ2meHost sets MobilePlatform.dataPath to that folder (rms subdir created); the old
  v1.5.13 workDir/rms probe is gone.  Old <workDir>/rms/<suite> is copied once into the new folder when present.
  app_delete_program removes the per-jar data folder together with the JAR (remove_tree).

- v0.1.3: (a) CS狙击手 (photo: MIDlet construction failed NPE @ b.c) crashes because its constructor calls
  RecordStore.openRecordStore('save') then getRecord(1) inside try/catch; if open throws (game swallows it in null())
  p stays null -> closeRecordStore NPE escapes -> constructor fails.  Preview shows the normal path prints a
  caught InvalidRecordIDException and keeps running.  Defensive fix: EasyJ2meHost.ensureWritableDir() probes the
  per-game DATA dir; if that is not writable it falls back to <save_dir's parent>/j2me-data then session dir and
  prints 'easyj2me: data dir fallback: ...' to host.log.  RecordStore now printStackTrace()s path/open failures
  (only on errors) and MIDletLoader.describeFailure no longer appends the @ stack frames to the toast text.
  (b) the old '游戏已退出：at sun.reflect...' stack toast (photo from v1.5.12): if host_log_tail() starts with 'at '
  the tail is not put into the toast (message stays 游戏已退出), log is still copied.
- v0.1.4: v0.1.3 still failed CS狙击手 on device (InvocationTargetException -> NullPointerException) and no log arrived (data_root on TF2 is read-only so easyj2me-last.log copy failed). RecordStore now keeps a static lastError string (path/open/read exceptions) that MIDletLoader.describeFailure appends to the toast in square brackets; app_copy_host_log now also writes the log to /home/EasyJ2me/easyj2me-last.log (or /home) on device (GIZLET_APP_DIR set), regardless of data_root.
- v0.1.5: device log for CS狙击手: 'Problem Opening Record Store ... /run/gizlet/profile/apps/dev.easyj2me/j2me-data/CS狙击手/./rms/CS Sniper/save' java.io.IOException: No such file or directory at File.createNewFile, after Files.createDirectories(rmsPath) had returned without throwing. (Same symptom as v1.5.13.) Fix: RecordStore now creates the RMS dir tree with java.io.File.mkdirs() and checks isDirectory(), only falling back to Files.createDirectories if still missing (both javax copies patched). EasyJ2meHost pre-creates dataBase/rms/<loader.suitename> with File.mkdirs() and logs 'easyj2me: rms suite dir missing: ...' if it still is not a directory. RecordStore logs 'easyj2me: RMS mkdirs failed: ...' when that happens.
- v0.1.6: after v0.1.5 the CS狙击手 log showed 'Problem Reading Record Store ... java.nio.file.NoSuchFileException: .../CS狙击手/./rms/CS Sniper/save' from Files.readAllBytes right after createNewFile+save() succeeded (File.mkdirs/createNewFile now worked). Root cause appears to be the './' segment in the FreeJ2ME RMS path on the handheld JDK. RecordStore now builds rmsPath = dataPath + 'rms' + sep + suite (no './') via rmsBase()/rmsPathFor() (also used by deleteRecordStore and listRecordStores), and reads the record file with java.io.FileInputStream instead of Files.readAllBytes. Verified in preview: CS狙击手 still reaches its 'Do you want to open music?' screen.

- v0.1.7: (1) path/library rework: every start merges /home/EasyJ2me, /media/tf1/EasyJ2me, /media/tf2/EasyJ2me
  and <save_dir>/j2me-data (programs_scan_append, add_program dedupes by file name). The 程序安装位置 menu row
  and its picker are gone (LOGIC_ROOT_ITEMS=5, ROOT_ABOUT=3, ROOT_EXIT=4; settings.data_dir/data_root no longer
  used). rel_path is now the absolute path (favourites/profiles/last_jar key); app_migrate_legacy_keys() maps
  old relative keys by path suffix. Starting a game installs <save_dir>/j2me-data/<stem>/<stem>.jar from the
  source jar (app_copy_file) and launches the installed copy; if the installed name exists it is launched
  directly. WORK for the Java host is the jar's directory. Deleting removes the source jar and the whole
  j2me-data/<stem> folder. EASYJ2ME_MAX_PROGRAMS 8192 and main()'s App is static (BSS) to fit the stack.
  history.txt (absolute keys, most recent first) backs the 历史 tab; added in app_start_program after success.
  (2) library UI: tabs 全部/收藏/历史 switched with L2/R2 (LOGIC_EFFECT_LIBRARY_TAB, logic.library_tab); header
  subtitle removed; row sequence numbers (001..) and a right scrollbar; new row height 58 / visible 5
  (EASYJ2ME_LIBRARY_VISIBLE==LOGIC_LIBRARY_PAGE_ROWS==5); L1/R1 page; sticky scroll app.library_first +
  app_sync_library_scroll (scene.library_first); held D-pad auto-repeat in app_library_repeat_tick (first
  repeat 420 ms, interval 150 -> 30 ms over 3 s, then stays fastest); one-line footer hints auto-shrunk
  (fonts may go below 24 px now: the FONT_CAPTION floors in ui_text/ui_text_width/draw_hints/draw_keycap are 14).
  (3) public texts rewritten: gizlet.toml description(s), store/about.*.md, README intro, UI About lines -
  basic feature list and the three game folders only. Capture scenarios tabfav/tabhis/librarynav added;
  'about' scenario now goes 3 rows down. v0.1.7 = 152 unit checks.

- v0.1.8: fixes after v0.1.7 feedback. (a) L2/R2 were dead in the library: on the handheld the triggers arrive as
  SDL_CONTROLLERAXISMOTION trigger axes and the handler sent them straight to app_send_source(), which returns
  while no host is running. SDL_CONTROLLERAXIS trigger events now go through app_handle_pad(app, PAD_L2/R2,
  value>12000) when logic.screen==APP_SCREEN_LIBRARY (tab switching etc) and stay app_send_source in a game.
  (b) held D-pad did not repeat: the idle library loop sat in SDL_WaitEventTimeout(-1), so
  app_library_repeat_tick() never ran. When screen==LIBRARY && overlay==NONE && pad_down[UP/DOWN], wait_ms is
  now clamped to <=20 ms. Verified with capture scenarios 'trigger' (a synthetic SDL_CONTROLLERAXISMOTION on
  TRIGGERLEFT switches to 历史) and 'repeat' (hold DOWN 1.6 s: focus goes 1..11 and wraps; intervals 150->30 ms
  over 3 s). (c) startup toast removed (the 5 s dark box over the wallpaper/footer); only the missing-runtime
  toast remains. Version 0.1.8. Uploaded to DEV channel only - the player decides when to promote to stable.

- v0.1.9: (1) normal game-exit toast is just '游戏已退出' - the host_log_tail text no longer gets appended (it
  showed MIDlet/stack lines); log is still copied. (2) the 'put .jar games ...' hint toast only appears when the
  merged library is EMPTY (startup + empty state). (3) every toast now lasts exactly 2 s: app_set_toast()
  ignores the duration argument and sets toast_until = now + 2000. (4) audio: (a) consumption feedback: host.c
  host_read_audio() counts the bytes the SDL callback consumed and writes <session>/audio.pos; SoundMixer
  reads it every ~20 ms and renders only up to TARGET_LEAD_FRAMES=2048 (~93 ms) ahead of the consumed
  position - fixes clock drift/out-of-sync and underrun stutter (wall-clock pacing kept only as fallback when
  feedback is absent, e.g. preview capture). (b) audio_callback fills the whole SDL buffer in a loop (len may
  exceed 4096) and clamps/validates volume. (c) mix has 0.78 headroom and a soft limiter instead of hard
  clipping; MIDI per-voice gain 0.16 -> 0.13, tonePlayer gain 0.25 -> 0.20. (d) Manager.playTone was a plain
  println stub -> PlatformPlayer.playTone(note,duration,volume) builds a one-shot tone sequence. (e) Nokia
  com.nokia.mid.sound.Sound was a complete stub -> now routes WAV data through PlatformPlayer, tone data via
  audio/x-tone-seq, Sound(freq,duration) via PlatformPlayer.playFrequencyTone; gain/stop/resume/release work.
  (f) EasyJ2meHost sets PlatformPlayer.setAudioProgressFile(<dataDir>/audio.pos). Standalone harness
  build/AudioHarness.java: 5 s tone with simulated consumption -> written 442368 B = 5.01 s, max lead 10227 B
  (~116 ms); Manager.playTone 200 ms -> 18432 B; Nokia Sound(440,300) -> 26624 B. Version 0.1.9 uploaded to
  DEV only; stable still v0.1.7-dev.7 - the player decides when to promote.

- v0.1.10: the player clarified the 'startup black mask': after a JAR starts (once the loading panel ends) there was a
  vertical black rectangle on the canvas. That was draw_game_screen() in ui.c: fill_px(cx-half_w, cy-half_h,
  half_w*2, half_h*2, color_rgba(2,5,10,255)) painting a black backdrop 6 px bigger than the 240x320 LCD
  (spans the full height). Removed it - the full app wallpaper now shows around the game screen. Version
  0.1.10, screenshot-5-game.png recaptured. Uploaded to DEV only; stable still v0.1.7-dev.7.

- v0.1.11: (1) the remaining black area only appeared for a moment when starting a 320x240 game while the
  default Settings screen_size is 240x320: app->lcd_width/lcd_height (and the zeroed 240x320 lcd_texture)
  stayed from the preset until the first frame arrived, so a vertical black box was drawn. Added
  App.lcd_frame_valid / UiScene.lcd_frame_valid: host_launch clears it, app_take_frame sets it after a real
  host_take_frame(), app_finish_game_exit clears it; ui_draw_scene only calls draw_game_screen() when
  scene->lcd_frame_valid (only render_background during loading -> wallpaper, no box).
  (2) blurry J2ME text when the LCD is scaled (e.g. 320x240 -> 640x480): PlatformGraphics (api copy) constructor
  now sets RenderingHints KEY_TEXT_ANTIALIASING=VALUE_TEXT_ANTIALIAS_OFF,
  KEY_FRACTIONALMETRICS=VALUE_FRACTIONALMETRICS_OFF, KEY_INTERPOLATION=VALUE_INTERPOLATION_NEAREST_NEIGHBOR
  on the canvas Graphics2D, so glyphs are hard pixels and integer upscaling is the crisp 1px->4px look
  (SDL texture filtering was already SDL_HINT_RENDER_SCALE_QUALITY=0/nearest). Version 0.1.11 uploaded to DEV
  only; stable still v0.1.7-dev.7.

- v0.1.12 (SMS payment): Connector.open("sms://...") used to throw ConnectionNotFoundException, so the
  ~1344/3000 JARs that use javax.wireless.messaging for SMS payment showed 'send failed'. The player chose
  'simulate payment success and unlock'. New freej2me-master/src/javax/wireless/messaging/LocalSmsConnection.java:
  Connector.open sms:// returns it; newMessage(text|binary) -> LocalSmsMessage (one class implements both
  TextMessage and BinaryMessage); send() logs 'easyj2me: simulated SMS send (offline) <addr> [payload]' and
  after 300 ms queues a payment-success reply TextMessage for the same address with payload
  '支付成功，已成功购买，感谢使用。支付成功' and calls the MessageListener (or a later receive() returns it;
  receive() waits up to 5 s). numberOfSegments/close implemented. Note this WMA interface declares send/receive
  WITHOUT throws, so the implementation must not declare IOException - closed/timeout throw RuntimeException.
  Standalone harness build/SmsHarness.java verified: open -> newMessage -> setPayloadText -> send -> listener
  notified -> receive gives the reply. Version 0.1.12 uploaded to DEV only; stable still v0.1.7-dev.7.

- v0.2.0 (release): removed the development diagnostics/hooks added during the 0.1.x rounds: the SMS
  'easyj2me: simulated SMS ...' prints, EasyJ2meHost data-dir-fallback / rms-suite-dir prints, the RecordStore
  lastError field + its path/open/read printStackTrace diagnostics (both javax copies), the MIDletLoader
  describeFailure lastError toast hook, and the capture-only scenarios trigger/repeat/librarynav/tabfav/
  tabhis. All behaviour stays (SMS simulation, rms mkdirs/fallback, error text without stack frames).
  EASYJ2ME_VERSION + gizlet.toml = 0.2.0. Promoted to STABLE as the 0.2.0 official release.

- v0.2.1 (size): .gzl shrank from 49,015,758 to 25,248,728 bytes (-48.5%); runtime/jre.tar.gz from 42,207,256
  to 18,362,986. scripts/dev.py build_jre_archive(): every JRE jar under lib/** is converted with JDK8 pack200
  (--effort=9 --segment-limit=-1) to <name>.jar.pack.gz (15 jars). JRE_PRUNE_FILES/prefixes drop 39 unused
  pieces: nashorn, jfr, jdwp/dt_socket/hprof/java_crw_demo/instrument/management natives, splashscreen,
  X11 libawt_xawt/jawt/npt, libjsound*, j2pkcs11/jaccess/j2pcsc/j2gss/jaas_unix/zipfs/sctp, bin tools
  except unpack200, lib/management, blacklisted.certs. libjvm.so is stripped with `zig objcopy --strip-all`
  (16.80 -> 13.94 MB). Kept: pack200's unpack200 + libunpack.so, libawt_headless, lcms, freetype,
  mlib_image, charsets (GBK), cacerts, jsse/sunec/sunjce_provider etc.
  src/main.c BUNDLE_MARKER is now .easyj2me-jre8-v4. New POSIX helper unpack_packed_runtime() runs right after
  the tar extraction in extract_bundled_runtime(): chmod 755 ./bin/unpack200, then for f in lib/*.pack.gz
  lib/ext/*.pack.gz -> ./bin/unpack200 "$f" "${f%.pack.gz}" (rm the pack file on success, exit 1 on
  failure -> bundle_error_kind=2; marker v4 is only written after it worked so the next launch re-extracts).
  Verified by extracting the new tar on Windows and running unpack200 on all 15 pack files (rt.jar 20010
  entries restored, key natives present). Packaging now takes ~140 s because of pack200. Version 0.2.1,
  uploaded to DEV only; stable remains 0.2.0-dev.13. Not yet smoke-tested on the real handheld - if first
  launch after the update fails with the bundle error, check that aarch64 unpack200 runs on the device and
  that /bin/sh supports the ${f%.pack.gz} parameter expansion.

- v0.2.2 (audio: buzz/harsh noise in some games). Root causes found in src/java/org/recompile/mobile/PlatformPlayer.java:
  (1) MidiFile.load() tested `status == 0x80 || status == 0x90 || status == 0xB0`, comparing the FULL status
  byte (incl. channel nibble); only channel 0 (1-based channel 1) notes were parsed. Notes/CC on channels
  0x91..0x9F were handled by the `else p += 1` fallback (2 data bytes expected), which desynchronised the whole
  rest of the track - multi-channel game music became a buzzy noise / hum. Fixed to test `type` (status & 0xF0).
  (2) MIDI channel 9 (percussion) was rendered as sin(phase*1.7) tonal 'drums'. Now drives one-shot drum voices:
  new MidiFile arrays vEnv (age sec), vDecay (per-sample amplitude decay), vNoise (xorshift state), drumSample()
  maps GM notes (35/36 kick, 38/40 snare, 42/44 hat, 46 open hat, 41/43/45/47/48/50 toms, 49/52/55/57/59
  cymbals, 37/39/51/53, default), noteOn sets amplitude vel^2*chvol*typeAmp, decay ~exp(-1/(tau*SR)), a sine
  phase for tone-based drums; percussion note-offs do not end a drum hit (it decays). Same-note channel-9
  retriggers reuse the voice. Melodic noteOn now resets vGain=0 (clean attack) and still vTarget=vel^2*vol*0.13.
  (3) wavPlayer treated WAVE format 7 (mu-law) as 8-bit PCM -> G.711 WAVs were full-scale noise (raw rms 0.709).
  Now formats 6/7 are decoded with decodeALaw()/decodeMuLaw() to 16-bit (8-bit, interleaved channels); format 1
  is still PCM, other formats remain silent. Downsampling (rate > 22050) now uses a box average over the source
  interval instead of the old linear extrapolation (which aliased 44.1k WAVs into harsh highs).
  (4) tonePlayer: binary data (non-printable ASCII or no ':') is rejected -> text="" -> silent. Games pass
  binary ringtone/AMR bytes to Nokia Sound(FORMAT_TONE) and our text tone-seq parser would turn them into
  random notes; removed the '{0,100}' placeholder note so an empty sequence returns -1 (no endless zero-fill).
  Verified with build/auditex AudioAudit (reflection renders PlatformPlayer.player): before the parser fix all
  game MIDIs peaked ~0.05 and had only 1 event in a synthetic drum MIDI; after: 12 sampled MIDIs peak
  0.137-0.454, rms 0.03-0.08, 0 saturated words; mu-law WAV rms 0.052 (was 0.709 raw PCM); 44.1k WAV decodes
  fine. AudioHarness still: feedback 442368B/maxLead ~10231B, playTone 18432B, Nokia Sound 26624B.
  Version 0.2.2 uploaded to DEV only; stable remains 0.2.0-dev.13. Still not supported (silent): MP3/AMR/AAC
  and WAV formats other than PCM/ALAW/MULAW (e.g. 0x55 MP3-in-WAV, 17 ADPCM).

- v0.2.3 (Text Input + Chinese IME): FreeJ2ME's TextBox was data-only (no platformImage/render/keyPressed, so
  Display.setCurrent(TextBox) threw NPE and text screens hung), TextField had no editing and Form never drew
  its value. New freej2me-master/src/javax/microedition/lcdui/TextInput.java is an on-screen keyboard drawn
  directly into the emulated LCD with the game's own small font. Controller map (via game actions, so it is
  independent of the J2ME key codes): D-pad moves, FIRE (default physical B/B=OK) presses, GAME_A (default L1 =
  KEY_NUM1) opens the candidate list, GAME_B (R1 = KEY_NUM3) backspace, GAME_C (L2 = KEY_NUM7) toggles
  中文拼音/英文, GAME_D (R2 = KEY_NUM9) 完成 = host.imeDone(); in TextBox that runs doDefaultCommand(), in a Form
  field it closes the editor, calls ItemStateListener.itemStateChanged if the text changed and re-renders.
  Alphanumeric keyboard (a-z + 中/英 退格 选字 完成 符号 空格), symbol page (digits/punctuation), numeric layouts
  for NUMERIC / DECIMAL / PHONENUMBER constraints; max length enforced, PASSWORD shown as '*'.
  Pinyin: typing a-z builds a syllable, PinyinTable.lookup (generated PinyinTable.java, 419 toneless syllables /
  27305 char readings, 88 KB source) shows frequency-ordered candidates (3500 common chars list from
  github elephantnose/characters, readings from pypinyin 0.56); candidate list is paged 6 columns x N rows by
  D-pad, FIRE commits.  Space with a compose string picks candidate 0 (or inserts the raw letters when no
  reading); no phrase input, single characters only. No candidates => '无匹配，空格确认字母'.
  TextBox.java: implements TextInput.Host, notifySetCurrent creates platformImage and renders, keyPressed
  routes raw -6/-7 Nokia soft keys to doLeftCommand/doRightCommand and game action keys to the IME, setTitle/
  setString/insert/delete/setChars re-render, getCaretPosition returns text.length().
  TextField.java: implements TextInput.Host + package Form owner. Form.java: activeField/activeInput state,
  FIRE on a TextField opens the editor, font-metric Form renderItems() draws label+value (password masked) and
  currentItem selection, finishFieldEdit() notifies the listener. Form commands work via softkeys both while
  editing and not. The raw soft-key detection assumes the default 通用/NOKIA/STANDARD phone key codes (-6/-7);
  SIEMENS/MOTOROLA key mappings are not covered by the editor because the Java side cannot see the phone setting.
  Test MIDlets (build/ime_test/*.jar): TextBox ANY: type pinyin ni (d,d,r,b,u,r,b) => candidates, GAME_A =
  KEY_NUM1, FIRE chooses 你, GAME_D runs 确定 -> text '你!' (command appended !); English toggle GAME_C ->
  'a!' ; FormTest: FIRE on 昵称 opens IME, after 你 + GAME_D Form shows '昵称: 你' and title '已改:你' from
  itemStateChanged; NumTest NUMERIC shows '11' after two FIREs. Captures in build/packtest_shots/ime*.png,
  form*.png, num0.png. 152 unit tests pass, check-project 0 errors; gzl 25,408,448 bytes. Version 0.2.3
  uploaded to DEV only; stable remains 0.2.0-dev.13. (0.2.1 size / 0.2.2 audio were also dev only.)

- v0.2.3 release: the player asked to publish the official version. Promoted v0.2.3-dev.16 to STABLE
  (previous stable v0.2.2-dev.15, rollback tag available). API afterwards: version/tag 0.2.3-dev.16,
  channels.stable.version 0.2.3-dev.16. This stable build includes the v0.2.1 size cut, v0.2.2 audio
  fixes and v0.2.3 text input / Chinese pinyin IME.

- v0.2.4 (library X key per tab): logic.h adds LOGIC_EFFECT_UNFAVORITE_FOCUSED and LOGIC_EFFECT_CLEAR_HISTORY;
  logic.c's PAD_X branch in the library is now contextual: All -> LOGIC_EFFECT_REFRESH_PROGRAMS, Favorites ->
  UNFAVORITE_FOCUSED, History -> CLEAR_HISTORY. main.c: UNFAVORITE_FOCUSED calls app_toggle_favorite(app,false)
  (toast 已取消收藏), then discover_programs + app_filter_programs + logic_update_program_count, keeps the
  old focus index clamped to the new count (so the next favourite becomes selected) and app_sync_library_scroll;
  CLEAR_HISTORY sets app->history[0]=0, app_write_history, discover+filter, focus=0/library_first=0, toast
  '历史记录已清除'/'Play history cleared'. ui.c library footer X hint is dynamic: 刷新, 取消收藏, 清除历史
  (Unfavorite / Clear history). README, gizlet.toml controls[4] action/actions and store/about.zh-CN/en.md updated
  (the English controls action must stay <= 60 chars -> 'Library: refresh / unfavorite / clear history; game: key 0').
  tests/test_core.c adds three assertions for the contextual effects (155 checks, 0 failures). Verified end-to-end
  with a temp xprobe capture scenario (removed again) on build/xprobe_save: initial count=4; Favorites count=2;
  down to index1, X -> count2->1 focus0 favlen117->59, removed path no longer in favorites.txt; History count=3,
  X -> count0 histlen179->0 history.txt empty; All focus2 (ImeTest), X -> count4->4 focus2 still ImeTest.
  So the old all-tab X refresh itself worked and is unchanged; the issue was that on Favorites/History it did a
  pointless rescan (old behaviour) instead of the requested actions. gzl 25,409,628 bytes; version 0.2.4 uploaded
  to DEV only - stable remains the promoted v0.2.3-dev.16.

- v0.3.0 (shared runtime-java, no bundled JRE): user supplied https://gizlet.io/blog/skill-for-agents and asked
  to stop bundling OpenJDK 8 and use the new system-installable runtime.  Read current gizlet-dev runtimes docs
  (skill main 410690da2a494f1ee5da2aa7788f4df0f076fb70): official support-only runtime is
  `github.com/gizlet/runtime-java` (package `io.gizlet.runtime-java`, OpenJDK 21 LTS JRE, Gizlet OS 0.11.9+ / Runtime 1).
  `gizlet.toml`: version 0.3.0, package `runtimes = ["github.com/gizlet/runtime-java"]` (support only, no runner).
  `scripts/dev.py`: manifest builder copies package.runtimes; find_base_runtime/JRE_PRUNE*/build_jre_archive and
  all JRE staging removed; package carries only bin, host jars, fonts, licenses and is ~7.08 MB.  main.c:
  removed BUNDLE_MARKER/extract_bundled_runtime/prefer_bundled_java and App.bundled_java/bundle_error_kind;
  added json_object_string/runtime_java_mount_path to read `GIZLET_RUNTIMES_JSON` (array entries id/mount_names/path,
  match id `io.gizlet.runtime-java` or source key), `app_resolve_java` order is EASYJ2ME_JAVA -> GIZLET_RUNTIMES_JSON
  -> JAVA_HOME -> GIZLET_TOOLSET_* -> PATH; `java_home_from_bin` sets HostPaths.java_home; host.c adds
  `-Djava.awt.headless=true` and exports JAVA_HOME to the child.  UI/about texts say shared OpenJDK 21;
  README/NOTICE/THIRD_PARTY_NOTICES updated, `licenses/runtime-java8/` deleted; `licenses/pypinyin-MIT.txt` stays.
  `scripts/subset_font.py` was rerun because the new "共享" glyphs were missing from EasyJ2meSans.ttf (458 source
  chars, 93232 bytes); store screenshots/art recaptured with v0.3.0 on OpenJDK 21.  Tests: 155 C checks, 0 failures;
  latest pinned check-project.py (410690d) reports 0 errors, 1 pre-existing web-package warning.
  Windows test details: Temurin 21.0.13.1 JRE; ImeTest TextBox rendered correctly; 剑齿虎之怒 reached its music
  prompt; CS反恐特警-狙击精英 started Canvas.  Also ran with EASYJ2ME_JAVA pointing nowhere and
  GIZLET_RUNTIMES_JSON pointing at the JRE root: log shows java from the JSON path, host reaches EASYJ2ME ok=true.
  Final gzl: dist/dev.easyj2me-0.3.0-aarch64-unknown-linux-gnu-lite.gzl, 7,079,740 bytes,
  sha256 45A0CF783B5278F73093D2F054709AF8955FF4593367F03620F93F652863F740 (no JRE inside; manifest.runtimes set).
  Real handheld runtime-java mount was not tested locally (needs Gizlet OS >=0.11.9); uploaded to DEV only.
  Store verification after upload: tag v0.3.0-dev.18 status ready, dev channel points to it; the dev install
  response lists its runtime dependency as github.com/gizlet/runtime-java id io.gizlet.runtime-java version
  21.0.13.2 (mount_names are the legacy zulu17/jre17 names), Store package 7,080,699 bytes.  At that time the
  stable channel was v0.2.4-dev.17 (promoted by the player separately), so stable did not get v0.3.0.

- v0.3.0 local Chinese-path fix (version unchanged, NOT uploaded): on-device screenshot for 东方江湖 under
  runtime-java 21 showed `MIDlet construction failed: ExceptionInInitializerError -> InvalidPathException:
  Malformed input or input contains unmappable characters: /run/gizlet/profile/apps/dev.easyj2me/j2me-data/东方江湖`.
  Root cause: JDK 21 ignores `-Dsun.jnu.encoding=UTF-8` (verified on Windows Temurin 21: property stays GBK),
  taking filename encoding from the process locale instead; Gizlet OS runs the app in C/POSIX, so non-ASCII
  paths and RecordStore `Paths.get()` fail.  Fix: host.c POSIX child now sets `LC_ALL=C.UTF-8` and
  `LANG=C.UTF-8` before execv (glibc has C.UTF-8 built in); main.c host_launch additionally creates ASCII
  symlinks `<session>/game-work` and `<session>/game-data` pointing at the real (possibly Chinese) installed
  jar folder / j2me-data folder (like the existing game.jar symlink) and passes those aliases in WORK/DATA.
  Java then builds RecordStore/user.dir paths from ASCII roots; `-Dsun.jnu.encoding` stays best-effort for
  older JREs.  Windows preview cannot reproduce the exact Chinese filename end-to-end (native Windows
  findfirst path is ANSI, screenshot showed mojibake and "无法复制到 j2me-data"); the locale premise was
  verified from JDK 21's properties.  155 C tests pass; local rebuilt gzl
  dist/dev.easyj2me-0.3.0-aarch64-unknown-linux-gnu-lite.gzl = 7,080,229 bytes,
  sha256 F1A06F8AE40DDCF0359E36FFA7A11CA618A2BEDDA8EBD9E67AA7337ED6D4EDC3, manifest version 0.3.0 and
  runtimes runtime-java.  Store dev remains v0.3.0-dev.18 (not updated this round).

- v0.3.0 local FN/UI/installed-icon changes (version unchanged, NOT uploaded): (1) FN no longer opens EasyJ2me's
  program menu: `controller_button_to_pad()` no longer maps `SDL_CONTROLLER_BUTTON_GUIDE` to `PAD_SELECT`
  (BACK/SELECT is unchanged).  (2) UI is now rectangular: `ui_round_rect`/`ui_round_outline` draw square corners
  (radius ignored), `ui_circle` and all decorative circles/bullet dots were replaced by rectangles; the header
  and About mark use the real packaged `icon.png` (stb_image in ui.c, `ui_load_app_icon`; tries app_dir/icon.png,
  store/icon.png, assets/icon-user.png), with EasyJ2me vertically centred on the icon using `ui_text_height`;
  `scripts/dev.py preview` copies store/icon.png next to the preview exe.  Vendored `src/stb_image.h`
  (nothings/stb master blob 9e65b834cfd7e34d9f8f8bd81d1c5e6eae128fc7), PNG-only compile define; a sample of
  150 real JARs found 150 PNG icons.  (3) installed games: EasyJ2meHost.writeInstalledMetadata writes
  `<j2me-data>/<stem>/easyj2me-name.txt` (UTF-8 `loader.name` = MIDlet-1 name, e.g. 东方江湖 -> 江湖OL) and
  `easyj2me-icon` (raw bytes from loader.icon via loader.getResourceAsStream) right after dataBase is writable.
  Program adds `display_name`; `app_apply_installed_metadata()` reads it before sort (sort uses display_name),
  list rows show it (fallback file stem), and `program_icon_texture()` decodes/caches `<installed_root>/<name>/
  easyj2me-icon` (IconTexture list freed in ui_shutdown; failed loads not cached so it appears after install).
  `app_finish_game_exit()` calls app_refresh_programs(app,true) to pick up metadata after the first run;
  starting_name also uses the display label.  Tested under Windows Temurin 21.0.13.1 with 东方江湖: metadata
  name=江湖OL, icon PNG RGBA 48x48 (7029 bytes), library capture showed the jar artwork + 江湖OL with full
  GizletSans (the bundled UI subset lacks 江湖; device uses GIZLET_FONT_DIR full font).  Also generated sample
  metadata for ElementalMages (name plural vs file ElementalMage) and Tumbleweed; recaptured all store art.
  Tests: 155 C checks; latest pinned check-project 0 errors/1 web warning.  Local gzl
  dist/dev.easyj2me-0.3.0-aarch64-unknown-linux-gnu-lite.gzl = 7,148,074 bytes,
  sha256 00E305FA27EF126E45561A19DF6D1238F8FCBB4CABA04C6242C21A6BDAE36643; Store dev not updated.

- v0.3.0 formal release: another EasyMrp session had edited EasyJ2me concurrently and then reverted its
  accidental rectangular UI edits (230a4ed -> 4b1e0ff).  The player paused that session and asked to restore
  our 230a4ed changes: `git revert 4b1e0ff` created f2d2b73 whose tree is identical to 230a4ed (diff 0).  Rebuilt
  host jars/preview/package: local gzl 7,148,267 bytes, sha256
  2F780B28BCB539DEA22ABE01FFD98B8DAC8B22AAA7B5715123B186040B047D3B, version 0.3.0, 155 tests pass, check-project
  0 errors.  Uploaded that package as v0.3.0-dev.19 (build #19), then promoted it to STABLE; previous stable is
  v0.2.4-dev.17 (rollback tag available).  Verified via API: stable=0.3.0-dev.19, release status ready,
  published 2026-12-22T13:44:03Z; stable install resolves tag v0.3.0-dev.19 and runtime-java 21.0.13.2;
  Store package 7,149,225 bytes.  GitHub main was f2d2b73 when published; this release note is the next docs
  commit (also tagged v0.3.0 on GitHub).

- 2026-12-26/27 (feature branch, 4 changes on top of f2d2b73, pending upstream PR; not pushed to Store):
  1. Game speed 1x-4x: `VirtualClock.java`/`VirtualTimer.java` in `src/java/org/recompile/mobile/`
     provide a scaled clock; `MIDletLoader` rewrites `System.currentTimeMillis/nanoTime`,
     `Thread.sleep`, `Object.wait` and `java.util.Timer` to them.  Display settings row "游戏速度 /
     Game speed" (1x-4x) is sent in start.txt as `SPEED <n>`, and live changes while a game runs are
     appended to input.bin as `S <factor>\n` (`host_send_speed`).
  2. HD rendering 1x-4x: `PlatformImage.renderScale` makes every image a physical multiple;
     `PlatformGraphics`/`PlatformFont` draw supersampled text and blits (`fastBlit` row arraycopy /
     hand-written SrcOver, drawRegion transforms, cached font metrics, ported from the old
     EasyJ2me-HD).  Display sent as `HD <n>`; frame is `lcd_width * hd_scale` wide and the SDL
     texture uses Linear scaling when hd > 1.  Display settings row "高清渲染 / HD render"
     (default 2x); applies on next game start.
  3. Picture filter: `app_update_shader_texture` in `src/main.c` (edge-aware upscaler with min/max
     clamp, up to 4 pthread workers on non-Windows) used when `lcd_filter == LCD_FILTER_SMOOTH`;
     Display settings row "画面滤镜 / Picture filter" (细腻 Smooth / 关 Off), live in `render_scene`
     because it reads `app_cur_settings(app)`.  `settings.ini` and per-game `profiles.ini`
     gained speed / hd / lcd_filter columns (defaults 1x / 2x / Smooth).
     New UI strings: `scripts/subset_font.py assets/fonts/GizletSans-Regular.ttf
     assets/fonts/EasyJ2meSans.ttf` regenerated `EasyJ2meSans.ttf`.
  4. Gizlet skill conventions (skill revision 662b750, /tmp/gizlet-skill): `gizlet.toml` description
     and zh-CN `descriptions` lead with the experience and mention the three new features, seven
     screenshots (store/screenshot-6-phone.png, -7-about.png added, -8-title.png removed), controls
     actions ≤60 chars with corrected L/R/dpad bindings; `store/about.en.md`/`about.zh-CN.md`
     features/controls/tips/credits; README and ASSETS updated; `scripts/dev.py` builds the host
     jars and `build/preview/easy-j2me` on Linux too (OpenJDK 21 `javac`/`jar` via `jdk_tool()`,
     `shutil.which("javac")` fallback, `SDL2_INCLUDE` fallback `/usr/include`, `-std=gnu11
     -D_GNU_SOURCE`).  Linux preview host: `ZIG=... SDL2_INCLUDE=... GIZLET_SDL2_LIB=...
     EASYJ2ME_JAVA=/usr/bin/java build/preview/easy-j2me` run from `build/preview` with
     `SDL_VIDEODRIVER=dummy` for captures; scenario `display_adv` = SELECT, A, 6xDown opens the
     scrolled display rows (游戏速度/高清渲染/画面滤镜); `game --keys "F,,"` gives deterministic live
     gameplay for the store game screenshot.  `python3 /tmp/gizlet-skill/skills/gizlet-dev/scripts/
     check-project.py .` reports 0 errors, 1 warning (no wasm32 web package: FreeJ2ME needs a JVM).
