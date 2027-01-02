# Git on the MCDU

A plugin for msfs-linux-companion that puts your repositories on the WINCTRL (Winwing) MCDU: what is left to commit, push and pull,
and how their GitHub Actions runs went. You can stage, commit, push, pull, fetch and stash from it.

It uses the computer's own `git`, and `gh` for GitHub, with the logins they already have: the plugin asks for no password and keeps none.

## Setting it up

In **Settings > Plugins > Git**, add your **folders**: a folder of repositories (looked into 3 folders deep) or a repository itself.
Untick the repositories you do not want on the MCDU, then **Save**. For GitHub, `gh auth login` once in a terminal.

## Pages

Open it with **MCDU MENU > GIT**.

| Key | Page |
|---|---|
| DATA | The repositories, those with something to do first: `↑2` to push, `↓1` to pull, `3CHG` changed files, `FAILED` a failed run. L6 shows all of them or only those. FETCH ALL asks every remote |
| PERF | The repository: branch, changes, to push, to pull, last commit, stash, fetch, GitHub. ← → go to the previous or next one |
| INIT | Changes: L1-L4 stage or unstage a file, L5 all of them |
| SEC F-PLN | Commit: type the message, L1 puts it in place |
| F-PLN | Log: the last 100 commits (`↑`: not pushed yet); L1-L5 open one |
| ATC COMM | GitHub: open pull requests, issues, the newest run of each workflow, and RERUN for a failed one |
| PROG | The transfer under way, or the last one |

↑ ↓ scroll a list.

**Confirming.** PUSH, PULL, STASH and RERUN first show the page as it would be, like a temporary flight plan: `TMPY`, what changes in
yellow, and the commits or files concerned. `PUSH*` (R6) does it, `<CANCEL` (L6) goes back. COMMIT* needs no second press.

**Typing a message.** The unit only has capitals: **LETTERS** SENTENCE keeps the first one and makes the others small, CAPITALS leaves
them. OVFY types a colon. CLR then L1 empties the message; L1 with an empty scratchpad takes it back down to correct it. If git
refuses the commit (a hook, for example), the message comes back.

**Transfers.** PROG shows each step git reports with its percentage, the size sent and the speed. Git sends everything as one pack, so
there is no percentage per file; a pull lists its files at the end. A transfer goes on when you leave the page.

**Failed runs.** When a run fails, the MCDU switches to that repository's GitHub page (never while an aircraft has the screen). Runs are
checked with the automatic fetch, and every minute after a push from here or while one is running.

## What it never does

Force push, merge, rebase, or throw away changes. PULL only moves forward (`--ff-only`): when both sides have commits it says
`DIVERGED: USE A PC`. Files in conflict are left alone. STASH takes new files too; get them back with `git stash pop`.

## When it runs git

The repositories are read every 30 s and the one you look at every 5 s, only while GIT is on the MCDU. **Fetch every** (30 min by
default) also works in the background, at the lowest priority; Off stops it.

## Building and installing

```sh
cmake -S plugins/git -B build/git -DCMAKE_BUILD_TYPE=Release
cmake --build build/git -j2
mkdir -p ~/.config/msfs-linux-companion/plugins/git
cp build/git/git.so ~/.config/msfs-linux-companion/plugins/git/
```

For the Flatpak, build it with the Flatpak's own SDK:

```sh
flatpak run --filesystem="$PWD" --command=sh org.freedesktop.Sdk//25.08 -c \
  'cmake -S plugins/git -B build/git-flatpak -DCMAKE_BUILD_TYPE=Release && cmake --build build/git-flatpak -j2'
D=~/.var/app/io.github.Kyr4l.MsfsLinuxCompanion/config/msfs-linux-companion/plugins/git
mkdir -p "$D"
cp build/git-flatpak/git.so "$D/git.so.new" && mv "$D/git.so.new" "$D/git.so"
```

Then **Settings > Plugins > Reload plugins**.

`-DGIT_PLUGIN_TESTS=ON` also builds `git_test`, which runs the pages against throwaway repositories in a temporary folder.
