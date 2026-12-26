# Using a save from an emulator

OunceRecomp and the emulators and ports that run the Switch 2 Ocarina of Time keep the game's saves as the same files
(`account.sav`, `option.sav`, `slot_*/`), so they are copied across and nothing is converted. `tools/oot_saves.py` (Python 3, nothing to
install) finds the folders, backs up the side it overwrites and copies:

```sh
python -I tools/oot_saves.py list              # every save it finds, its slots and when each was saved
python -I tools/oot_saves.py import lichii     # Lichii -> OunceRecomp
python -I tools/oot_saves.py export lichii     # OunceRecomp -> Lichii
python -I tools/oot_saves.py import --from ~/Downloads/my-save   # any folder holding a save -> OunceRecomp
python -I tools/oot_saves.py export --to ~/Lichii/user           # OunceRecomp -> a portable emulator
```

`--help` has the options (`--dry-run`, `--keep-settings`, `--profile <id>`, ...) and the names. A copy between OunceRecomp and Lichii is
tested on Linux; the other programs' folders come from their source or documentation.

## Before you copy

- **Close both programs first.** A game that is running can write its save again on exit and undo the copy.
- Start each program once and save in it before the first copy, so that its save folder exists.
- **Settings follow the save** (`option.sav`); `--keep-settings` leaves the target's.
- Lichii, Frizti, Orchid and PokeDinner share one folder, Eden's: a save there is the same save in all of them.
- To undo a copy, put the backup's contents back (`~/.local/share/oot-save-backups/`).

## OunceRecomp's folder

`<game folder>/user/save/0400486024dec000/<user id>/`, or without a `user/` folder
`~/.local/share/ounce/save/0400486024dec000/<user id>/`. For a game folder's saves, give the script `--ounce <game folder>/user`.

- A save is written to `<user id>.staging/` first and moved over once it is whole, so a crash leaves the old save or the new
  one. After a crash, start and quit the game before copying: the next start finishes the save.
- If something else changed the save folder in between, the next start keeps the unfinished save in
  `<user id>.staging/superseded.<k>/files/` and says so.
- Two PCs must not run the game on one save folder at the same time (a network share, a synced folder): the lock may not
  reach the other PC.
- To copy by hand, copy the folder's contents, and delete the target's old `slot_*` folders first.
