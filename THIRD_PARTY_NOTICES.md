# EasyJ2me third-party notices

EasyJ2me is licensed under **GPL-3.0-only** (`LICENSE`).  It bundles or redistributes the following
components; each keeps its own licence.

## FreeJ2ME

- Source: <https://github.com/hex007/freej2me> (`freej2me-master/` in this repository, unmodified
  upstream snapshot used as the porting base).
- Licence: **GNU General Public License v3.0 only** (`licenses/FreeJ2ME-GPL-3.0.txt`).
- Used for: the MIDP 2.0 / CLDC J2ME runtime (`org.recompile.mobile`, `javax.microedition.*`,
  Nokia/Siemens/Samsung vendor APIs, ObjectWeb ASM 3.x vendored inside the upstream tree).
- EasyJ2me changes to upstream Java classes:
  - `src/java/org/recompile/mobile/MIDletLoader.java` — reports lifecycle failures instead of
    calling `System.exit(0)` (Source: `org.recompile.mobile.MIDletLoader`).
  - `src/java/org/recompile/mobile/PlatformPlayer.java` — pure-Java WAV / tone / SMF MIDI synthesis
    into the native mixer (Source: `org.recompile.mobile.PlatformPlayer`).
  - `src/java/org/recompile/freej2me/EasyJ2meHost.java` — new headless host.
  - `api/org/recompile/mobile/PlatformImage.java` and `MobilePlatform.java` — add
    `getCanvasRaster()` so the host reads the LCD without the AWT raster pipeline.
  - `src/java/javafx/scene/canvas/WritableImage.java` — compatibility stub so the same host jar can
    run on JDK builds that contain JavaFX.

## Java runtime

- **OpenJDK 8 (8u514) aarch64 JRE**, bundled as `runtime/jre.tar.gz` and unpacked into the app's
  save directory on first launch.  Licences: **GPL-2.0 with the Classpath Exception**
  (`licenses/LICENSE`, `licenses/ASSEMBLY_EXCEPTION`, `licenses/THIRD_PARTY_README`).
- The sources of the same release are published upstream (OpenJDK 8u514-b01); see
  `licenses/runtime-java8-NOTICE.md` for the exact artefact paths.

## SDL2

- Linked dynamically against Gizlet Runtime 1's `libSDL2-2.0.so.0` (zlib licence).  SDL2 is not
  bundled in this package.

## Fonts

- The bundled fallback UI font `assets/fonts/EasyJ2meSans.ttf` is a character subset of **Gizlet
  Sans** (see `assets/fonts/NOTICE.txt`, `Atkinson-OFL.txt`, `Noto-OFL.txt`).  On Gizlet OS the full
  system font from `GIZLET_FONT_DIR` is used when present.
- `src/stb_truetype.h` is from the public-domain `stb` project (dual public domain / MIT).

## Demo game

- `sample/BeanSaga.java` and `runtime/demo/BeanSaga.jar` ("Bean Saga") is an original demo written
  for EasyJ2me and released under GPL-3.0-only.  The package ships **no commercial game, ROM or
  firmware**.
