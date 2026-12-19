# EasyJ2me

**Your own J2ME games, on the R36S handheld.**

EasyJ2me is a gamepad-first J2ME (MIDP 2.0 / CLDC) game player for Gizlet OS, built from the
FreeJ2ME emulator and styled after EasyMrp.  Put your `.jar` games in the J2ME folder (on a handheld
the default is `EasyJ2me` on the TF2 card, then TF1, then `/home/EasyJ2me`), pick one in the library
and play.  No games are bundled: the library only shows the `.jar` files you put there.

## Features

- A gamepad-first library with favorites, sort order (name / size) and a per-game menu.
- EasyMrp-style fixed controls: SELECT opens the program menu, START asks to return home, A/B
  confirm and go back.  Mouse and touch are ignored.
- **Display settings**: position (top / center / bottom), scaling (fit, 1x, full screen, integer
  2x–6x, clamped to what fits), rotation (0° / 90° / 180° / 270°) and frame-rate cap (auto, 60, 30,
  15 FPS).
- **Key mapping** for every pad input: Y, A, B, X, D-pad, left/right sticks, L1/R1/L2/R2.  Gameplay
  sends only real mapped keys — never synthesized buttons.
- **Phone & sound**: emulated phone key layout (General, Nokia, Standard, Siemens, Motorola) and
  master volume.  The frame-rate cap is set in Display settings.
- **J2ME directory picker**: browse folders on the handheld and switch the game folder without
  leaving the app.  Games in the folder and its subfolders are listed automatically; X refreshes.
- Ships its own OpenJDK 8 runtime (unpacked on first launch), so no separate Java install is
  needed; only the Gizlet OS libraries are required.

## Controls

| Button | Library / menus | In a game (defaults) |
| --- | --- | --- |
| D-pad | Move focus | Arrow keys |
| A | Confirm / run | Right softkey |
| B | Back / cancel | OK key |
| X | Refresh list | Key 0 |
| Y | Game menu | Left softkey |
| SELECT | Program menu (any time) | Program menu |
| START | — | Ask to return home (A exits, B keeps playing) |
| L1 / R1 | — | `*` / `#` |
| L2 / R2 | — | `1` / `3` |
| Left stick | — | `2` / `4` / `6` / `8` |
| R stick left/right | — | `7` / `9` |
| L3 | — | `5` |

`GIZLET_SWAP_AB=1` swaps A and B if your layout prefers it.  All mappings are editable in
**SELECT → 按键映射**.

## Compatibility notes

EasyJ2me runs MIDlets on the FreeJ2ME engine.  MIDP 1.0/2.0 games, CLDC 1.0/1.1, Nokia UI / FullCanvas,
and JSR-135 sound are supported; 3D (M3D/JSR-184) and Bluetooth are not available.  WAV, tone
sequences and Standard MIDI are rendered in pure Java and mixed by the app.  Some games rely on
specific key codes: if a game ignores a button, open **按键映射** and assign a different target key.

## Notes

- Settings and favorites are stored in the profile's save directory (`settings.ini`,
  `favorites.txt`).
- The display font falls back to the bundled Gizlet Sans subset when the system font is
  unavailable.
- Built from FreeJ2ME (GPL-3.0-only) and run on the shared OpenJDK runtime; see
  `THIRD_PARTY_NOTICES.md`.
