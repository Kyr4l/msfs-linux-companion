# League of Legends on the MCDU

A plugin for msfs-linux-companion that puts League of Legends on the WINCTRL (Winwing) MCDU: the players of your live game with
their rank, mastery and recent games, your own history, champions, mastery and LP, a watch list and the server status.

It reads Riot's web API with your own key. League does not have to run on this computer: the plugin works from your Riot ID, so it
also shows a game you play on another PC.

## Pages

Open it with **MCDU MENU > LEAGUE**. When a game of yours starts, the MCDU switches to it by itself (unless an aircraft has the screen).

| Key | Page |
|---|---|
| INIT | Home: your rank, today's games, links to every page |
| F-PLN | Allies / enemies: champion, rank, win rate, mastery on the champion, tags (HOT, 1ST, OTP, DUO, LOW, VET). L1-L5 rank page, R1-R5 recent games |
| PROG | The live game: queue, clock, average rank, win rate and mastery of each team, bans |
| DIR | Look up any player by Riot ID, and the last 5 you looked up |
| DATA | Your last 10 games; L1-L5 opens the scoreboard |
| PERF | Your champions over the last 20 games: games, win rate, KDA, role, CS per minute |
| RAD NAV | Your 10 best champions by mastery |
| FUEL PRED | LP: to the next division, average gain, wins needed, streak, today and the season |
| SEC F-PLN | Watch list: up to 5 players, their rank and whether they are in a game |
| ATC COMM | Server status of your region (maintenance, incidents) |
| AIRPORT | This week's free champions |

Typing: letters and digits go to the scratchpad; `/` types `#` (the MCDU has no `#` key), so `NAME/TAG` then L6 looks a player up.
On the watch list, L6 adds the typed Riot ID; CLR (with the scratchpad empty) then a player's key removes them.

The MCDU draws only ASCII and a few signs. Accented Latin letters lose their accents (`É` shows `E`); other letters, such as
Korean or Cyrillic names, show as squares (☐).

## Getting a key

1. Sign in at [developer.riotgames.com](https://developer.riotgames.com) with your Riot account.
2. The dashboard shows a **development key** (`RGAPI-...`). It works at once but stops after 24 hours; regenerate it there.
3. For a key that does not expire, register a **personal product** on the same site (a short description of what it does is
   enough) and wait for Riot's approval.

The key goes in **Settings > League of Legends** with your Riot ID (`Name#TAG`) and region, then **Save**. It is stored in the
companion's `config.json`, in the plugin's settings. Never put it in this folder or in a commit.

## Building and installing

The plugin is built against the companion's source (this repository) and must match its version.

```sh
cmake -S plugins/league -B build-league -DCMAKE_BUILD_TYPE=Release
cmake --build build-league -j2
mkdir -p ~/.config/msfs-linux-companion/plugins/league
cp build-league/league.so ~/.config/msfs-linux-companion/plugins/league/
```

For the Flatpak, build it with the Flatpak's own SDK (the host's compiler may be newer than the Flatpak's C++ runtime):

```sh
flatpak run --filesystem="$PWD" --command=sh org.freedesktop.Sdk//25.08 -c \
  'cmake -S plugins/league -B build-league-flatpak -DCMAKE_BUILD_TYPE=Release && cmake --build build-league-flatpak -j2'
mkdir -p ~/.var/app/io.github.Kyr4l.MsfsLinuxCompanion/config/msfs-linux-companion/plugins/league
cp build-league-flatpak/league.so ~/.var/app/io.github.Kyr4l.MsfsLinuxCompanion/config/msfs-linux-companion/plugins/league/
```

Then **Settings > Plugins > Reload plugins** (or restart the companion).

## What it keeps

In the companion's state folder (`~/.local/state/msfs-linux-companion/league/`, in the Flatpak under `~/.var/app/...`):

* `ddragon.json`: champion, spell and rune names from Data Dragon, checked once a day;
* `seen.json`: the rank each player had when you last met them (at most 2000 players), for SEEN BEFORE;
* `lp.json`: your solo/duo rank each time it changed (at most 300 entries), for the LP page;
* `state.json`: the watch list and the recent look-ups.

## Limits

* Riot's limits for personal keys are 20 requests a second and 100 every 2 minutes. The plugin stays under both and fills a game
  in order: ranks and mastery of everyone first, recent games after. A full game takes a minute or two with a fresh cache.
* A game shows once it has started: Riot's API has no champion select.
* Riot's API has no rank of past seasons: SEEN BEFORE is the plugin's own record.
* No ability, summoner spell or ultimate timers for enemies: Riot's policies do not allow them.
