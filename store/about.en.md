# EasyJ2me

**A J2ME game player for Gizlet OS handhelds.**

EasyJ2me plays J2ME (MIDP 2.0 / CLDC) games with the gamepad; it is built on the FreeJ2ME engine and uses Gizlet OS's shared OpenJDK 21 runtime (`runtime-java`).

## Where games go

Copy `.jar` games into any of these folders (subfolders are fine). Every start scans all of them and merges the result into one library:

- `/home/EasyJ2me`
- `/media/tf1/EasyJ2me`
- `/media/tf2/EasyJ2me`

The library also scans games already installed in `j2me-data`. The first time a game is started, the app installs its JAR into its own `j2me-data` folder; later starts launch the installed copy directly. Deleting a game from the game menu also removes its installed data in `j2me-data`.

## Features

- **Library**: All / Favorites / History tabs (switch with L2 / R2); hold a direction to move repeatedly, speeding up over three seconds; L1 / R1 page up and down; a sequence number on the left of each row and a scrollbar on the right; sort by name or size; X refreshes the All tab, removes the focused favorite on Favorites and clears play history on History.
- **Game menu (Y)**: add or remove a favorite, per-game configuration, sort order, delete.
- **Display settings**: position, scaling, emulated screen size, rotation, frame-rate cap, game speed (1x-4x), HD rendering (1x-4x supersampling, 2x recommended) and picture filter (Smooth / Off).
- **Key mapping**: every pad input can be mapped to any J2ME key.
- **Phone & sound**: emulated phone key layout (General, Nokia, Standard, Siemens, Motorola) and volume.

## Controls

| Button | Library / menus | In a game (defaults) |
| --- | --- | --- |
| D-pad | Move focus (hold to repeat, gets faster) | Arrow keys |
| A | Confirm / run | Right softkey |
| B | Back / cancel | OK key |
| X | Refresh (All) / unfavorite (Favorites) / clear history (History) | Key 0 |
| Y | Game menu | Left softkey |
| L2 / R2 | Switch tab | 7 / 9 |
| L1 / R1 | Previous / next page | 1 / 3 |
| L3 | — | 5 |
| Left stick | — | 2 / 4 / 6 / 8 |
| Right stick | — | `*` / `#` |
| SELECT | Program menu | Program menu |
| START | — | Ask to return home (A exits, B keeps playing) |

## Tips

- Press SELECT at any time to open the program menu, even while a game is running. Changing **Game speed** or **Picture filter** there takes effect immediately; **HD render** changes apply the next time the game starts.
- 2x HD rendering is the recommended balance; 4x looks sharpest but is slower on the R36S.
- Use the Y game menu's per-game configuration to give a single game its own display settings (including speed and HD level) and key mapping.
- The Smooth picture filter softens the pixel grid without changing the game; turn it Off for the classic sharp-pixel look.
- If a game does not start, send the text shown in the error message and `<save_dir>/host.log` when reporting it.

## Credits

Built on FreeJ2ME (GPL-3.0-only) by David Richardson (Recompile), Saket Dandawate (Hex) and contributors. Shared Java runtime: Gizlet's `github.com/gizlet/runtime-java` (OpenJDK 21 LTS). UI font: GizletSans subset. See `THIRD_PARTY_NOTICES.md` for details.
