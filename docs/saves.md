# Using a save from an emulator

This page shows you how to carry a save between OunceRecomp and the emulators and ports that run the Switch 2 Ocarina of
Time. They all keep the game's saves as the same files, so nothing is converted: the files are copied across, and you
continue at the same spot. `tools/oot_saves.py` finds the folders and does the copy safely.

You need your own copy of the game. Nothing here comes with game files.

## The files

Every one of them keeps one folder per user profile, holding:

```
account.sav
option.sav            (the game's own settings)
slot_00/ ... slot_NN/ (one per save slot)
  progress.sav
  caption.sav
```

Only the folder they are in differs.

## Where the saves are

| Program | Linux | Windows | How sure |
|---|---|---|---|
| OunceRecomp | `<game folder>/user/save/0400486024dec000/<user id>/`; a folder without `user/`: `~/.local/share/ounce/save/0400486024dec000/<user id>/` | (Linux only) | OunceRecomp's source; tested |
| [Lichii](https://github.com/zortos293/Lichii) | `~/.local/share/eden/` + Eden's save path below | `%APPDATA%\eden\` + Eden's save path | Lichii's source; Linux tested, Windows not |
| [Frizti (Fritchii)](https://github.com/Frizti/Lichii), a Lichii fork | (Windows only) | `%APPDATA%\eden\` + Eden's save path | its source (`fritchii-v5.5`); not tried |
| [Orchid](https://github.com/MythosOfs/Orchid) | `~/.local/share/eden/` + Eden's save path | `%APPDATA%\eden\` + Eden's save path | its source; not tried |
| [PokeDinner](https://git.eden-emu.dev/Franseven/PokeDinner-a-Eglantine-Fork) | `~/.local/share/eden/` + Eden's save path | `%APPDATA%\eden\` + Eden's save path | its source; not tried |
| [Eglantine](https://github.com/Djihads80/Eglantine) | `~/.local/share/eglantine/` + Eden's save path | `%APPDATA%\eglantine\` + Eden's save path | its source; not tried |
| [NX2navi](https://github.com/tangerineturtle1/NX2navi) | `<game folder>/profile/save/<account>/` (its AppImage builds into `~/Games/Ocarina`) | `<game folder>\profile\save\<account>\` (the launcher's game folder is `%LOCALAPPDATA%\Programs\NX2navi\game` unless you chose another) | its documentation (`docs/launcher.md`, `docs/installer.md`, `docs/README-BuildKit.md`); not tried |

Eden's save path, under that data folder: `nand/user/save/0000000000000000/<profile id>/0400486024DEC000/`.

- Beside OunceRecomp's `<user id>` folder is `<user id>.staging/`: a save is written there first and moved over once it is
  whole on the disk, so a crash or a power cut leaves the old save or the new one. After one, start and quit the game before
  copying: a file `<n>/commit` in there is a save that the next start finishes. The script says so and refuses; with
  `--force` it moves the staging folder into the backups, beside the backup of the save (`<backup>.staging`).
- If something else changed the save folder in between (another build, a backup put back), the next start does not finish that
  save: it undoes what was done of it and keeps it in `<user id>.staging/superseded.<k>/files/`. If that happens while the game
  runs, the game's save counts, and the other program's files are kept in `<user id>.staging/other.<k>/`. The game says so.
- Two PCs must not run the game on one save folder at the same time (a network share, a folder kept in step): the lock that
  keeps two programs apart may not reach the other PC.
- If the disk refuses to flush a file, the file is written anew from what the system still has of it. If the system has dropped
  that by then, it is not the game's data any more. This is very unlikely.
- While OunceRecomp cannot save (a full disk, a folder that is not writable any more), a line over the picture says so and why.
  The game keeps trying, the line goes once a save succeeds, and the last save stays as it is until then.
- `0400486024DEC000` is the game's title id. OunceRecomp keeps each game's saves in a folder named by its title id,
  as the console does, so games that share a data folder keep their saves apart. Temporary and cache storage are kept the
  same way, in
  `temp/<title id>/` and `cache/<title id>/`. Eden's `<profile id>` is the Switch user profile you play with;
  OunceRecomp's `<user id>` and NX2navi's `<account>` are one folder with a 32-character hex name.
- **Lichii, Frizti, Orchid and PokeDinner share one folder**, Eden's (`eden`): a save there is the same save in all of
  them. Eglantine has its own (`eglantine`).
- The emulators use a `user` folder beside the program (Linux: in the folder you start it from) instead of the paths
  above when that folder exists (their "portable" mode). Point the script at it with `--from`/`--to`.
- Newer Eden code also reads a save from `nand/user/save/account/<profile>/0400486024DEC000/0/` when that folder
  exists, and then uses it first. The script looks there too.
- NX2navi writes a save to `profile/save-tx` first and moves it into place after. While something is waiting there,
  that is the save the game loads next, so the script refuses to copy until NX2navi has been started and quit (or
  `--force`). NX2navi's launcher also has its own **Import Saves**, which takes an emulator's save folder.
- `$XDG_DATA_HOME` replaces `~/.local/share` when it is set. OunceRecomp's `--user <folder>` puts its saves in
  `<folder>/save/0400486024dec000/<user id>/` ([Build and run](../readme.md#build-and-run)). For a game folder's saves, give
  `tools/oot_saves.py` `--ounce <game folder>/user`.
- The emulator paths come from each one's `src/common/fs/fs_paths.h`, `path_util.cpp` and
  `src/core/file_sys/savedata_factory.cpp`. Official Eden does not run Switch 2 games; its name is accepted because
  the forks above use its folder.
- Not listed: Ryujinx and its forks (Ryubing, ...) do not run Switch 2 games. Any other program that keeps these files
  works through `--from`/`--to` with the folder that holds them.

## Copy with the script

`tools/oot_saves.py` (Python 3, nothing to install) copies the slots, `account.sav` and `option.sav` one way, after
backing up the side it overwrites. From the OunceRecomp folder (or a clone):

```sh
python -I tools/oot_saves.py list              # every save it finds, its slots and when each was saved
python -I tools/oot_saves.py import lichii     # Lichii -> OunceRecomp
python -I tools/oot_saves.py export lichii     # OunceRecomp -> Lichii
python -I tools/oot_saves.py import --from ~/Downloads/my-save   # any folder holding a save -> OunceRecomp
python -I tools/oot_saves.py export --to ~/Lichii/user           # OunceRecomp -> a portable emulator
```

The names are `lichii`, `frizti` (or `fritchii`), `orchid`, `pokedinner`, `eden`, `eglantine` and `nx2navi`.
`to-lichii` and `to-ounce` are the same as `export lichii` and `import lichii`.

| Option | What it does |
|---|---|
| `--dry-run` | Says what it would copy and where, and changes nothing |
| `--keep-settings` | Leaves the target's `option.sav` alone, so each program keeps its own settings |
| `--profile <id>` | The emulator's profile to use. Needed when more than one profile has saves: the script lists them and stops rather than pick one |
| `--from <folder>`, `--to <folder>` | The emulator's side: the save folder itself, or a folder above it to search (a data folder, a portable `user` folder, NX2navi's game folder). With a name, it replaces where that emulator is looked for; without one, any folder works |
| `--ounce <folder>` | OunceRecomp's data folder, or its `save/0400486024dec000/<user id>` folder |
| `--backup-dir <folder>` | Where the backup goes, outside the target save folder |
| `--force` | Copies even if a game seems to be running, or NX2navi or OunceRecomp has a save waiting |

The script refuses to run while it sees OunceRecomp or any of the programs above running. The side being overwritten is
copied to `~/.local/share/oot-save-backups/<import or export>-<name>-<date>-<time>/` first. To undo a copy, put the
backup's contents back.

## Copy by hand

Close both programs, then copy the **contents** of the folder you are leaving into the folder you are going to (see
the table above). Keep a copy of the target first. Delete the target's old `slot_*` folders before copying, so a slot
that only exists on that side does not stay mixed in with the new save.

## Before you copy

- **Close both programs first.** A game that is running can write its save again on exit and undo the copy.
- **Never run two of them on the same save at the same time.** Pointing two at one folder with a symlink may work,
  since the files are the same, but it has not been tried.
- **Settings follow the save.** `option.sav` holds the game's own settings (camera, text speed, ...) and is copied too.
  Use `--keep-settings` (or skip that file by hand) if you want different settings in each.
- **Profiles.** If your emulator has several user profiles, make sure you copy to and from the one you play on.
- **Backups.** The script keeps one for every copy. Delete old ones when you no longer need them.
- Start each program once and save in it before the first copy, so that its save folder exists.

## What was tested

- On Linux, a OunceRecomp save copied to Lichii loads at the same spot, and a Lichii save copied to OunceRecomp arrives
  identical.
- The check `python::oot_saves` (`ounce/tests/py/oot_saves.py`) covers the script's discovery for every program above, its copies and its backups, on
  temporary folders.
- Windows and every program but Lichii are not tested. Their folders come from their source or documentation, as the
  table says.
