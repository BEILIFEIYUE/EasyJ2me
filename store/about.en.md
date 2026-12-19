# EasyJ2me

**A J2ME game player for Gizlet OS handhelds.**

EasyJ2me is a gamepad-first player for J2ME (MIDP 2.0 / CLDC) games, built on the FreeJ2ME engine.
Put your `.jar` games into the J2ME folder (on a handheld: `EasyJ2me` on the TF2 card, `EasyJ2me` on
TF1, or `/home/EasyJ2me`), pick one in the library and play.  Any other folder can be chosen from the
menu as well; the library lists the `.jar` files in that folder and its subfolders.

## Features

- A gamepad-first library with favourites, name/size sorting and a per-game menu.
- Fixed controls: SELECT opens the program menu, START asks to return home, A and B confirm and go
  back.  Mouse and touch do not drive the interface.
- **Display settings**: position (top / center / bottom), scaling (fit, 1x, full screen, integer
  2x–6x, clamped to what fits), rotation (0° / 90° / 180° / 270°) and frame-rate cap (auto, 60, 30,
  15 FPS).
- **Key mapping** for every pad input: Y, A, B, X, D-pad, left/right sticks, L1/R1/L2/R2.
- **Phone & sound**: emulated phone key layout (General, Nokia, Standard, Siemens, Motorola) and
  master volume.
- **J2ME directory picker**: browse folders on the handheld and switch the game folder from the menu.
  X refreshes the list.
- Uses the OpenJDK 8 runtime (unpacked into the save directory on first launch).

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

EasyJ2me runs MIDlets on the FreeJ2ME engine: MIDP 1.0/2.0, CLDC 1.0/1.1, Nokia UI / FullCanvas and
JSR-135 sound.  WAV, tone sequences and Standard MIDI are rendered in pure Java and mixed by the app.
Font sizes follow the emulated screen resolution.  Phone key-code sets (General, Nokia, Standard,
Siemens, Motorola) can be selected for games that read raw key codes, and individual buttons can be
remapped in **按键映射**.

## Notes

- Settings and favourites are stored in the profile's save directory (`settings.ini`,
  `favorites.txt`).
- Interface text uses Gizlet Sans, with the app's own font subset as a fallback.
- Built on FreeJ2ME (GPL-3.0-only); see `THIRD_PARTY_NOTICES.md`.
