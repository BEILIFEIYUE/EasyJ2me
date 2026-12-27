# EasyJ2me app assets

Store art files are produced by `scripts/make_art.py` from the captures in `build/captures/` (1024×768 BMPs written by the preview's `--capture-dir`):

| File | Size | Source |
| --- | --- | --- |
| `store/icon.png` | 512×512 | hand-made `assets/icon-user.png` (orange gradient tile, navy coffee-cup glyph, navy EasyJ2me), saved as full-bleed RGB PNG |
| `store/cover.jpg` | 1920×1080 | `make_cover()` — navy cover with the EasyJ2me icon, copy column (FreeJ2ME core, shared OpenJDK 21, speed/HD/filter chips) and the live game capture (`game.bmp`, `--keys "F,,"`); text drawn with `assets/fonts/GizletSans-Regular.ttf` |
| `store/screenshot-*.png` | 1024×768 | headless preview capture `--size 1024x768 --lang zh --scenario <name>` (`library`, `menu`, `display_adv`, `mapping`, `game --keys "F,,"`, `phone`, `about`) |
| `store/icon-64.png`, `icon-128.png`, `cover-640x360.png` | 64/128/640×360 | `make_cover()` / `make_icon()` previews of the same art |

Regenerate:

```sh
# captures (run from build/preview; SDL_VIDEODRIVER=dummy, EASYJ2ME_JAVA=<jdk21 java>)
./easy-j2me --size 1024x768 --root <jars> --data-dir <dir> --save-dir <dir> \
  --lang zh --capture-dir ../../build/captures --scenario game --keys "F,,"
python3 scripts/make_art.py    # needs Pillow
```

`game --keys "F,,"` is the deterministic live-gameplay capture (other key sequences can end in GAME OVER).

Preview sizes for review: `store/icon-64.png`, `store/icon-128.png`, `store/cover-640x360.png`.
The original rounded-corner user icon is kept at `assets/icon-user.png`; rebuild the Store icon with
`python scripts/normalize_icon.py assets/icon-user.png store/icon.png`.

Screenshots and cover show the bundled original demo *Bean Saga* and the UI with a sample library
(Bean Saga, ElementalMage, Tumbleweed) placed in a local test folder — no commercial game content is
included in the package.  The display-settings screenshot (`screenshot-3-display.png`) is the
`display_adv` scenario showing the scrolled rows (game speed, HD render, picture filter).
