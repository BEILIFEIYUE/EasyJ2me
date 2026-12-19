# EasyJ2me - attribution

EasyJ2me is a FreeJ2ME port and is licensed under GPL-3.0-only (LICENSE). This build bundles
the following third-party components, each under its own licence.

- FreeJ2ME (https://github.com/hex007/freej2me) - GPL-3.0-only. The freej2me-master/ tree is
  the upstream source used as the porting base; licenses/FreeJ2ME-GPL-3.0.txt carries the licence.
  EasyJ2me replaces org.recompile.mobile.MIDletLoader (no System.exit) and PlatformPlayer
  (pure-Java WAV/MIDI/tone synthesis) and adds org.recompile.freej2me.EasyJ2meHost;
  api/org/recompile/mobile/PlatformImage.java and MobilePlatform.java add getCanvasRaster().
- Java runtime - Gizlet OS's shared github.com/gizlet/runtime-java (OpenJDK 21 JRE,
  GPL-2.0 with the Classpath Exception). It is a runtime dependency, not bundled here.
- SDL2 - linked from Gizlet OS Runtime 1 (libSDL2-2.0.so.0, zlib licence).
- Gizlet Sans - the bundled assets/fonts/EasyJ2meSans.ttf is a character subset of Gizlet Sans
  (SIL Open Font License 1.1, see assets/fonts/).
- stb_truetype - public domain / MIT (src/stb_truetype.h).
- Bean Saga - sample/BeanSaga.java and runtime/demo/BeanSaga.jar are original demo code
  released under GPL-3.0-only. No commercial game, ROM or firmware content is included.
