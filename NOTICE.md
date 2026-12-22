# EasyJ2me - attribution

EasyJ2me is a FreeJ2ME port and is licensed under GPL-3.0-only (LICENSE). The complete
corresponding source of this build is this repository. It bundles or links the following
third-party components, each under its own licence:

- FreeJ2ME (https://github.com/hex007/freej2me) - GPL-3.0-only. The `freej2me-master/` tree is
  the upstream source used as the porting base; `licenses/FreeJ2ME-GPL-3.0.txt` carries the
  licence. EasyJ2me modifies the upstream runtime (lifecycle loader, pure-Java audio, text input
  and Chinese pinyin IME, additions under `api/`, ...). See `THIRD_PARTY_NOTICES.md` and the git
  history for the modified and added source files.
- Java runtime - not bundled. EasyJ2me uses the shared Gizlet runtime
  `github.com/gizlet/runtime-java` (OpenJDK 21 LTS JRE, GPL-2.0-only WITH Classpath-exception-2.0),
  installed once by Gizlet OS and mounted read-only for the app. The runtime package ships its own
  licence/source notice; see https://github.com/gizlet/runtime-java.
- SDL2 - dynamically linked from Gizlet OS Runtime 1 (`libSDL2-2.0.so.0`, zlib licence); SDL2
  is not bundled here.
- Gizlet Sans - `assets/fonts/GizletSans-Regular.ttf` is the game-text font and
  `assets/fonts/EasyJ2meSans.ttf` the smaller fallback UI subset (SIL Open Font License 1.1,
  see `assets/fonts/`).
- stb_truetype and stb_image - public domain / MIT (`src/stb_truetype.h`, `src/stb_image.h`).
- Pinyin candidate ordering - the frequency ordering used by `PinyinTable.java` derives from
  the "3500常用汉字" list at https://github.com/elephantnose/characters; the pinyin readings are
  converted from pypinyin 0.56 (MIT, `licenses/pypinyin-MIT.txt`).
- Bean Saga - `sample/BeanSaga.java` and `runtime/demo/BeanSaga.jar` are original demo code
  released under GPL-3.0-only. No commercial game, ROM or firmware content is included.

See also `THIRD_PARTY_NOTICES.md`, `ASSETS.md`, `licenses/` and `assets/fonts/NOTICE.txt`.
