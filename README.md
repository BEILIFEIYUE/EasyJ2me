# EasyJ2me

A button-first **J2ME (MIDP 2.0 / CLDC)** game player for Gizlet OS handhelds, built on the
[FreeJ2ME](https://github.com/hex007/freej2me) emulator.

EasyJ2me plays the player's own `.jar` MIDlets — the classic 2000s feature-phone games — from
three folders on Gizlet OS: `/home/EasyJ2me`, `/media/tf1/EasyJ2me` and `/media/tf2/EasyJ2me`
(a workstation preview uses `j2me/` inside its save directory).  Every start scans all of them and
merges the JARs into one library.  Starting a game installs its JAR into the app's own `j2me-data`
folder and later starts launch that installed copy directly; deleting the game also removes the
installed data.  The library has All / Favorites / History tabs (L2/R2), L1/R1 paging, held D-pad
auto-repeat and a sequence number + scrollbar per list.

## UI on 640x480

The interface is designed at 640x480 with a **24 px minimum text size** (`FONT_CAPTION`; body 26,
titles 34, header 40) and every layout has been rebuilt around that type scale: the library shows
four 60 px rows with a two-line hint footer, and the overlays use full-height 608 px panels.
Larger displays scale every design unit proportionally (`ui->scale`), so text stays sharp at
1024x768 and above.

Since v0.3.0 every panel, tab, row, keycap and indicator is a square-cornered rectangle (no rounded
rectangles or decorative circles). The header and About screen show the actual packaged app icon
decoded from `icon.png` with `stb_image`; the title is vertically centred on the icon.

The app icon is the hand-made `assets/icon-user.png`: an orange gradient tile with the dark navy
coffee-cup glyph (steam, cup, handle, saucer) drawn directly on it and **EasyJ2me** in navy
underneath; no card, no phone. The Store copy `store/icon.png` is the same 512x512 artwork as a
full-bleed PNG; `scripts/make_art.py` reads it for the cover and preview sizes.
`scripts/normalize_icon.py` is only needed when a source icon has rounded transparent corners;
`scripts/icon_design.py` is the old fallback when no `store/icon.png` exists.

## What is in the box

| Part | Location | Notes |
| --- | --- | --- |
| Native front end (C11 + SDL2) | `src/main.c`, `src/ui.c`, `src/host.c`, `src/settings.c`, `src/logic.c`, `src/layout.c`, `src/utf8.c` | Gamepad-first library, menus, display scaling, audio output and the host lifecycle. |
| FreeJ2ME core | `freej2me-master/src`, `api/` (MIDP/CLDC/Nokia/ASM classes) | The MIDlet runtime. `src/java/` and the EasyJ2me changes in `freej2me-master/` and `api/` are listed in `THIRD_PARTY_NOTICES.md`. |
| Overrides | `src/java/org/recompile/mobile/MIDletLoader.java`, `PlatformPlayer.java`, `src/java/org/recompile/freej2me/EasyJ2meHost.java`, `src/java/javafx/scene/canvas/WritableImage.java` | See "Porting notes" below. |
| Shared Java runtime | `runtimes = ["github.com/gizlet/runtime-java"]` in `gizlet.toml` | Not bundled since v0.3.0. Gizlet OS installs the shared OpenJDK 21 LTS runtime once and exposes its mount in `GIZLET_RUNTIMES_JSON`; the app runs `<path>/bin/java`. For previews set `EASYJ2ME_JAVA` to a JDK 21 `java`. |
| Demo MIDlet | `sample/BeanSaga.java` → `runtime/demo/BeanSaga.jar` | An original endless jumper written for this project; shipped as a legal, playable demo. |
| Build scripts | `scripts/dev.py`, `scripts/make_frame_png.py`, `scripts/make_art.py`, `scripts/subset_font.py` | Test, build, capture and package. |

## Controls (Gizlet baseline: east = A, south = B)

The library and every menu use fixed gamepad controls:

- **D-pad**: move focus; in a game, send the direction keys.
- **A**: confirm / run; in a game, the right softkey.
- **B**: back / cancel; in a game, OK.
- **X**: in the library — refresh the All tab, remove the focused favourite on Favorites, clear play history on History; in a game, key 0.
- **L2 / R2**: switch the library tab (All / Favorites / History); **L1 / R1**: page up / page down.
- **Y**: game menu (favorites, sort order, delete JAR); in a game, the left softkey.
- **SELECT**: program menu at any time — 显示设置, 按键映射, 机型与声音, 关于, 退出.
- **START**: "返回主页？" — A exits the running game back to the library, B keeps playing.
- **L1/R1/L2/R2, analog sticks**: mapped to the remaining keypad keys (see 按键映射).

The key-to-J2ME mapping follows FreeJ2ME's original input tables: digits are ASCII `0`–`9`, softkeys
`Q`/`W`, `*`/`#` are `E`/`R`, OK is Enter (`FIRE`/5 depending on the phone layout) and the D-pad
sends real arrow keys.  Settings live in `settings.ini` under the profile's save directory
(`GIZLET_SAVE_DIR`), favorites in `favorites.txt` beside it.

## Porting notes (FreeJ2ME → Gizlet OS)

1. **Headless host instead of AWT/SDL windows.**  FreeJ2ME's own front ends open desktop windows and
   read a keyboard.  EasyJ2me instead starts one headless Java process per game
   (`org.recompile.freej2me.EasyJ2meHost`) and exchanges data through files in the profile's save
   directory:
   - `start.txt` — `WIDTH`, `HEIGHT`, `WORK` (MIDlet working directory) and `PATH` (the JAR).
   - `input.bin` — appended by the native side: `K + <keycode>`, `K - <keycode>`.
   - `frame.raw` / `frame.seq` / `frame.size` — the 240×320 RGB565 canvas, a sequence byte and the
     MIDlet's real LCD size, written by the Java thread at up to 60 Hz.
   - `audio.pcm` — 16-bit stereo PCM at 22 050 Hz mixed by the Java side and played by SDL.
2. **Lifecycle.**  Upstream `MIDletLoader` called `System.exit(0)` whenever a MIDlet failed to
   construct or threw from `startApp()`, which on a handheld kills the emulator.  The patched loader
   reports the failure through `getFailure()`; the host emits `{"ok":false,"error":"…"}` and the
   native front end shows the reason and returns to the library.  A JAR that exits on its own also
   returns to the library.
3. **Pure-Java sound.**  FreeJ2ME's `PlatformPlayer` opens `javax.sound` MIDI/SAMPLED lines, which
   need the optional JDK sound modules (`libjsound`, `libjsoundalsa`, `libsndfile`) that a 90 MB JRE
   does not carry and that the handheld audio stack represents as SDL.  EasyJ2me's `PlatformPlayer`
   implements the same `Player` API but decodes WAV, JSR-135 tone sequences and Standard MIDI Files
   in pure Java and mixes them into `audio.pcm`.
4. **JAR paths with spaces.**  `EasyJ2meHost` turns the JAR path into a `file:` URL with
   `toURI().toURL()`, so `"Bean Saga.jar"` (or any CJK file name) loads correctly.
5. **JavaFX stub.**  A full desktop JDK contains JavaFX classes that make the JVM refuse to run
   without its native toolkit when the host jar puts another `javafx.*` class on the classpath; the
   headless Gizlet runtime has no JavaFX.  A tiny `javafx.scene.canvas.WritableImage` stub keeps the
   same host jar runnable on both.
6. **Build.**  `zig cc -target aarch64-linux-gnu.2.36` builds `bin/easy-j2me` from the seven C
   sources with only SDL2 as a dynamic dependency (from Runtime 1).  Since v0.3.0 no JRE is
   bundled: `gizlet.toml` declares the shared `github.com/gizlet/runtime-java` (OpenJDK 21 LTS)
   and the host resolves its mount from `GIZLET_RUNTIMES_JSON` (a preview can set
   `EASYJ2ME_JAVA` instead).  No browser (web) package exists: the FreeJ2ME core needs a JVM,
   which the web player does not provide.
7. `scripts/squashfs.py` (pure-Python SquashFS 4.0 writer/reader with a round-trip test) is kept as
   a packaging utility for SquashFS payloads; the published app does not need one.
8. **Face buttons.**  Since the Gizlet OS update SDL's south button is the physical **A** and the
   east button is **B**, so `controller_button_to_pad()` maps them straight through
   (`EASYJ2ME_SWAP_AB`/`GIZLET_SWAP_AB=1` still swaps them for older cards).

## Build and test on the workstation

```sh
scripts/dev.sh test            # 155 pure-C checks + SquashFS round-trip test
scripts/dev.sh jars            # rebuild easyj2me-host.jar and j2me-cli.jar
scripts/dev.sh sample          # rebuild runtime/demo/BeanSaga.jar
scripts/dev.sh build           # build/preview/easyj2me.exe (Windows preview)
scripts/dev.sh package         # dist/<id>-<version>-aarch64-unknown-linux-gnu-lite.gzl
```

`scripts/dev.py` is the same entry point on hosts without a POSIX shell.  Optional environment
variables: `ZIG`, `JAVA_HOME` (a JDK 8 for compiling the host), `SDL2_INCLUDE`, `SDL2_DLL`,
`GIZLET_SDL2_LIB`, `MKSQUASHFS`.

## When a game does not start

The Java host writes its stdout/stderr to `<save_dir>/session/host.log`; if it exits before its
first frame, the failing message (for example a JVM error or a missing library) is appended to the
"Java runtime did not start" toast and the full log is copied to `<save_dir>/host.log`. Send that
text when reporting a launch failure.
On Linux the JAR is passed to Java through an ASCII `game.jar` symlink in the session folder, so
non-ASCII game file names do not depend on the JVM's filename charset.

## Verification status

- **Unit tests:** 155 pure-C checks pass (`settings.c`, `layout.c`, `logic.c`).
- **Desktop full-stack test:** the Windows preview launched the IME test MIDlet and real games
  through OpenJDK 21, including a run that resolved the runtime path only from
  `GIZLET_RUNTIMES_JSON`.
- **Packaging:** `check-project.py` reports 0 errors; the `.gzl` carries `bin/easy-j2me`, the two
  host jars, the fonts and licences.  Since v0.3.0 it does not contain a JRE; Gizlet OS supplies
  the shared `runtime-java` package.
- **Real handheld:** the first package is published as a development build; A/B feel, frame pacing,
  sound and per-game compatibility on the physical R36S still need on-device play testing.

Current version at the time of this source update: v0.3.0 (shared runtime-java). See `AGENTS.md`
for the detailed per-version changelog, including the v0.2.1 size reduction, v0.2.2 MIDI/WAV
audio fixes, v0.2.3–v0.2.4 text input/library X-key changes and the v0.3.0 runtime switch.

## Credits and licences

- EasyJ2me: GPL-3.0-only (see `LICENSE`).
- FreeJ2ME runtime and MIDP/CLDC classes: GPL-3.0-only, by David Richardson (Recompile) and Saket
  Dandawate (Hex) and contributors; details in `THIRD_PARTY_NOTICES.md` and `licenses/`.
- Shared Java runtime: Gizlet's `github.com/gizlet/runtime-java` package (OpenJDK 21 LTS JRE,
  GPL-2.0-only WITH Classpath-exception-2.0) — installed by Gizlet OS, not bundled here.
- UI font: GizletSans subset bundled for fallback, see `assets/fonts/NOTICE.txt`.
- Pinyin data: pypinyin 0.56 (MIT, `licenses/pypinyin-MIT.txt`) with the frequency ordering list
  from <https://github.com/elephantnose/characters> — see `THIRD_PARTY_NOTICES.md`.

EasyJ2me's own source is distributed under **GPL-3.0-only**; the full corresponding source is
this repository. Third-party components keep their respective licences (see `NOTICE.md`,
`THIRD_PARTY_NOTICES.md` and `licenses/`).


## Emulated screen size and per-game profiles

Display settings has a **Screen size** row cycling the presets (240x320 default, 320x240, 176x220,
176x208, 128x160, 128x128, 208x208, 240x400, 352x416, 360x640, 640x360, 480x800, 800x480).  The
chosen size is sent to the Java host in start.txt and used for the whole frame pipeline: `frame.raw`
is w*h RGB565 with stride w, `frame.size` is written before `frame.seq` is bumped, and the native
LCD texture is recreated when the size changes.  (The v1.3 JAR "AUTO" detection was removed again —
it almost never found a hint.)

The Y game menu has **游戏专属配置 / Game profile** below the favourite rows: [0] an enable switch,
[1] Display settings, [2] Key mapping.  A profile is keyed by the JAR's relative path and stored in
`<save_dir>/profiles.ini`.  With the switch OFF (default) the game uses the global Settings; with it
ON the profile's display settings and key mapping are used when that game runs.  Editing opens the
same display-settings / mapping screens, pointed at the profile's edit buffer; leaving the config
menu commits and saves the profile.  `--lcd WxH` on the preview command line selects a global preset
directly (captures/tests).
