# EasyJ2me app assets

Store art files are produced by `scripts/make_art.py` from the captures in `build/captures/`:

| File | Size | Source |
| --- | --- | --- |
| `store/icon.png` | 512×512 | `assets/icon-user.png` flattened to full bleed by `scripts/normalize_icon.py` (orange tile, navy card, white coffee cup, EasyJ2me wordmark) |
| `store/cover.jpg` | 1920×1080 | `make_cover()` — EasyMrp-style navy cover with the EasyJ2me icon, copy column and the running demo |
| `store/screenshot-*.png` | 1024×768 | `easyj2me.exe --size 1024x768 --capture-dir build/captures --scenario <name>` |

Regenerate:

```powershell
$env:PYTHONPATH = 'D:\R36S\EasyJ2me\build\pydeps'   # Pillow installed locally
python scripts/make_art.py
```

Preview sizes for review: `store/icon-64.png`, `store/icon-128.png`, `store/cover-640x360.png`.
The original rounded-corner user icon is kept at `assets/icon-user.png`; rebuild the Store icon with
`python scripts/normalize_icon.py assets/icon-user.png store/icon.png`.

Screenshots and cover show the bundled original demo *Bean Saga* and the UI with a sample library
(Bean Saga, ElementalMage, Tumbleweed) placed in a local test folder — no commercial game content is
included in the package.
