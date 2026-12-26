# Continuous integration

The repository is public, and so is everything a workflow shows: its logs, its artifacts and its caches, which any run can
restore, a fork's pull request too. **No game data, no code made from it (lifted IR, objects, disassembly) and no text
from the game may reach any of them. Only numbers may:** timings, counts and sizes.

The workflows are described at the top of their files in `.github/workflows`. Rules for a change:

- Every step calls `cargo` or an `ounce` command; give a step that needs more than a few lines of shell a documented `ounce`
  command. Every action and tool is pinned.
- Caches are saved on `master` only: a cache another ref saves is seen by that ref alone, and the repository has 10 GB.
- Lint with [actionlint](https://github.com/rhysd/actionlint) before you push.

## The lift profile

`ounce tool lift-stats` lifts and compiles the exefs and prints numbers only; `--compare` judges them against the newest `master`
run. A regression on `master` fails once: its numbers become the next baseline. Only CI writes `gh-pages`, the history's
charts (**Settings > Pages**, branch `gh-pages`, folder `/`).

The exefs lives in a private repository, which the job reads with a read-only deploy key. To set it up:

1. Create a private repository, and in a new folder pack the exefs of the dump that `ounce config get oot.dump` names:

   ```sh
   mkdir -p oot
   tar -C <OoT dump>/exefs -cf - . | zstd -19 -T0 > oot/exefs.tar.zst
   ```

   Commit it with plain Git, not Git LFS (every run downloads it, and LFS has a bandwidth limit), with a message that names
   nothing of the game.
2. Make a key pair: `ssh-keygen -t ed25519 -N '' -C ci-data -f ci-data`. Add `ci-data.pub` to the private repository under
   **Settings > Deploy keys**, without **Allow write access**.
3. In the public repository, under **Settings > Secrets and variables > Actions**, add the secret `OUNCE_CI_DATA_KEY` (the
   contents of `ci-data`) and the variable `OUNCE_CI_DATA_REPO` (`<owner>/<private repository>`).
4. Delete `ci-data` and `ci-data.pub` from your PC.

The job runs once the variable is set, and never for a fork.
