# EasyJ2me third-party notices

EasyJ2me is licensed under **GPL-3.0-only** (`LICENSE`).  It bundles or redistributes the following
components; each keeps its own licence.

## FreeJ2ME

- Source: <https://github.com/hex007/freej2me> (`freej2me-master/` plus the `api/` copy in this
  repository, used as the porting base).  The files in this repository, including the EasyJ2me
  modifications listed below, are the complete corresponding source for the app's FreeJ2ME-derived
  runtime.
- Licence: **GNU General Public License v3.0 only** (`licenses/FreeJ2ME-GPL-3.0.txt`).
- Used for: the MIDP 2.0 / CLDC J2ME runtime (`org.recompile.mobile`, `javax.microedition.*`,
  Nokia/Siemens/Samsung vendor APIs, ObjectWeb ASM 3.x vendored inside the upstream tree).
- EasyJ2me changes to upstream Java classes:
  - `src/java/org/recompile/mobile/MIDletLoader.java` — reports lifecycle failures instead of
    calling `System.exit(0)` (Source: `org.recompile.mobile.MIDletLoader`).
  - `src/java/org/recompile/mobile/PlatformPlayer.java` — pure-Java WAV / tone / SMF MIDI synthesis
    into the native mixer, including MIDI percussion and offline SMS-free tone helpers
    (Source: `org.recompile.mobile.PlatformPlayer`); `api/org/recompile/mobile/PlatformPlayer.java`
    is the small standalone API copy.
  - `src/java/org/recompile/freej2me/EasyJ2meHost.java` — new headless host.
  - `api/org/recompile/mobile/PlatformImage.java` and `MobilePlatform.java` — add
    `getCanvasRaster()` so the host reads the LCD without the AWT raster pipeline.
  - `api/org/recompile/mobile/PlatformGraphics.java` — deterministic integer-pixel text hints and
    canvas raster support.
  - `freej2me-master/src/javax/microedition/lcdui/TextInput.java` and `PinyinTable.java` (new),
    `TextBox.java`, `TextField.java`, `Form.java` — on-screen keyboard, Chinese pinyin IME,
    TextBox/TextField rendering and Form field editing.  `Font.java` carries the resolution-aware
    font size table.
  - `freej2me-master/src/javax/wireless/messaging/LocalSmsConnection.java` (new) and
    `javax/microedition/io/Connector.java` — offline simulated `sms://` MessageConnection.
  - `freej2me-master/src/com/nokia/mid/sound/Sound.java`, `javax/microedition/media/Manager.java`,
    `javax/microedition/rms/RecordStore.java` and the corresponding `api/` copies — audio,
    tone-sequence and RecordStore path fixes.
  - `api/org/recompile/mobile/MobileHttpConnection.java`, `MobileSocketConnection.java` — real
    `Connector.open` HTTP/HTTPS/socket support.
  - `src/java/javafx/scene/canvas/WritableImage.java` — compatibility stub so the same host jar can
    run on JDK builds that contain JavaFX.
  - The complete list of easyj2me changes is in the git history of this repository.  Everything
    under `freej2me-master/`, `api/`, `src/` is distributed under GPL-3.0-only.

## Java runtime (shared, not bundled)

- EasyJ2me declares `runtimes = ["github.com/gizlet/runtime-java"]` in `gizlet.toml` and, at run
  time, uses the runtime path listed in `GIZLET_RUNTIMES_JSON` (id `io.gizlet.runtime-java`,
  `<path>/bin/java`). Since v0.3.0 the app no longer ships `runtime/jre.tar.gz` and no longer
  carries or unpacks its own OpenJDK 8.
- **Gizlet runtime-java** (`io.gizlet.runtime-java`) is the official shared Gizlet runtime:
  OpenJDK 21 LTS ARM64 JRE under **GPL-2.0-only WITH Classpath-exception-2.0**, built for
  Gizlet OS 0.11.9+ on Runtime 1. Installed/updated separately by Gizlet OS and mounted
  read-only; it is not redistributed inside the EasyJ2me package.
- Source and releases: <https://github.com/gizlet/runtime-java>. Its release assets include the
  runtime `.gzl`, `NOTICE.md` and matching source tar; the runtime's own notices travel with
  that package.

## SDL2

- Linked dynamically against Gizlet Runtime 1's `libSDL2-2.0.so.0` (zlib licence).  SDL2 is not
  bundled in this package.

## Fonts

- The bundled fallback UI font `assets/fonts/EasyJ2meSans.ttf` is a character subset of **Gizlet
  Sans** (see `assets/fonts/NOTICE.txt`, `Atkinson-OFL.txt`, `Noto-OFL.txt`).  On Gizlet OS the full
  system font from `GIZLET_FONT_DIR` is used when present.
- `src/stb_truetype.h` and `src/stb_image.h` are from the public-domain `stb` project (dual
  public domain / MIT). `stb_image` decodes the app's own icon and the PNG icons embedded in
  installed MIDlet JARs.
- `assets/fonts/GizletSans-Regular.ttf` is the game-text font (a character subset of Gizlet
  Sans); `assets/fonts/EasyJ2meSans.ttf` is the smaller UI fallback subset.

## Pinyin data

- `freej2me-master/src/javax/microedition/lcdui/PinyinTable.java` was generated from the toneless
  pinyin readings of **pypinyin 0.56** (MIT licence; `licenses/pypinyin-MIT.txt`) and the
  "3500常用汉字" frequency ordering list from <https://github.com/elephantnose/characters>.
  It is a derived data table embedded in the host jar for the offline Chinese input method.

## Demo game

- `sample/BeanSaga.java` and `runtime/demo/BeanSaga.jar` ("Bean Saga") is an original demo written
  for EasyJ2me and released under GPL-3.0-only.  The package ships **no commercial game, ROM or
  firmware**.
