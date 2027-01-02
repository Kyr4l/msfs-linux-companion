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
| F-PLN | Allies / enemies in role order (TOP JGL MID ADC SUP, guessed: Riot's live game has no roles): champion, rank, win rate, mastery on the champion, tags, most important first (premade groups DUO / TRIO / PRE4 / PRE5, DUO1 and DUO2 when a team has two; then 1ST, LOW, HOT, OTP, VET). After the champion, as chosen in Settings › Plugins › League of Legends › Champion line: the premade group in small letters (default: the name line then keeps the other tags), the last 5 games, games on the champion of the last 10, or KDA on the champion. L1-L5 rank page, R1-R5 recent games |
| PROG | The live game: queue, clock, average rank, win rate and mastery of each team, bans. PROG again (or ↑ ↓): matchups, your record on your champion against each enemy and with each ally |
| DIR | Players: your last game's allies and enemies, who you played with most in your last 20 games, the last 5 profiles you opened; ↑ ↓ switch lists, L1-L5 open a profile |
| DATA | Every game kept (your whole history): ↑↓ a page, ←→ ten pages; L1-L5 opens the scoreboard, where L1-L5 / R1-R5 open a player |
| PERF | Your champions: average kills / deaths / assists, games, win rate, role, CS per minute (vision score per minute for supports). R6 switches the mode, L1-L5 open a champion |
| RAD NAV | Your 10 best champions by mastery; L1-L5 / R1-R5 open a champion |
| FUEL PRED | LP: to the next division, average gain, wins needed, streak, today and the season |
| SEC F-PLN | Watch list: up to 5 players, their rank and whether they are in a game. CLR then a player's key removes them |
| ATC COMM | Server status of your region (maintenance, incidents) |
| AIRPORT | This week's free champions |

A champion has five pages (← → between them): **mastery** (points to the next level, marks, season milestone), **stats**
(kill participation and, for a support, vision, wards, control wards, wards cleared, shielding and healing; for other roles CS, damage,
gold, share of the team's damage), **against** each lane opponent, **with** each lane partner, and its **newest games** (L1-L5 open
the scoreboard). R6 on CHAMPIONS and on these pages switches the **mode**: LAST 20 games, 30 DAYS, SEASON, ALL. Summoner's Rift
games only (no ARAM or Arena).

Nothing is typed on the MCDU: most Riot IDs have letters it has no key for. A player's profile has **WATCH>** (R1), which adds them
to the watch list or takes them off. Any other player: **Settings > Plugins > League of Legends > Find a player**, type the Riot ID with
any characters, then **Show on MCDU** or **Add to watch list**.

### On the FCU

With a WINCTRL FCU plugged in, it follows the LEAGUE pages:

| | In game | Between games |
|---|---|---|
| SPD | your team's average win rate | your LP |
| HDG | the enemies' average win rate | today's wins-losses (`3-1`; the wins alone past 3 characters) |
| ALT | | the season's wins-losses (`41-37`; the win rate past 5 characters) |
| V/S | today's LP, with its sign | today's LP, with its sign |

| Button | Press | Lamp |
|---|---|---|
| AP1 | GAME | you are in a game |
| LOC | ENEMIES | an enemy premade group |
| APPR | MATCHUPS | an enemy one-trick |
| AP2 | WATCH | a watched player is in a game |
| A/THR | UPDATE | flashes while Riot asks to wait |
| EXPED | LP | 3 losses in a row |

HDG knob: ↑ ↓ (push: back, L6). ALT knob: ← →.

The bottom line shows messages (RIOT LIMIT, WAITING, HISTORY 12/40, ...). As on an Airbus MCDU, **CLR** clears the one shown;
it comes back only if its cause ends and starts again.

The MCDU draws only ASCII and a few signs. Accented Latin letters lose their accents (`É` shows `E`); other letters, such as
Korean or Cyrillic names, show as squares (☐).

## Getting a key

1. Sign in at [developer.riotgames.com](https://developer.riotgames.com) with your Riot account.
2. The dashboard shows a **development key** (`RGAPI-...`). It works at once but stops after 24 hours; regenerate it there.
3. For a key that does not expire, register a **personal product** on the same site (a short description of what it does is
   enough) and wait for Riot's approval.

The key goes in **Settings > Plugins > League of Legends** with your Riot ID (`Name#TAG`) and region, then **Save**. It is stored in the
companion's `config.json`, in the plugin's settings. Never put it in this folder or in a commit.

## When it asks Riot

Only while LEAGUE is on the MCDU screen (a plugged-in unit or the MCDU panel open). Then it checks for a live game every 30 s
(**Look for game** in the settings), your profile every 10 minutes, the watch list every 5 minutes, and reads the match history.
On any other mode, or with no MCDU, it sends nothing on its own: only what you ask for in the settings (Find a player). Picking
LEAGUE again checks for a game at once.

## Your match history

The stats come from your own games, kept on disk. The plugin lists every match Riot has for your account once (100 ids a request),
then reads them newest first (while LEAGUE is on the MCDU), one request per game, using at most 60 of the 100 requests Riot allows every
2 minutes, so a live game still loads quickly. About 1,000 games take 35 minutes the first time; then only new games are read. It goes
on where it stopped after a restart. Settings > Plugins > League of Legends shows how far it is; the mode on the MCDU is amber (and the
scratchpad says `HISTORY 640/1371`) while that period is not all read.

Riot lists only about your last 1,000 games (checked 2026-12-07: nothing past the 985th, and nothing older by date either). Games
the plugin has kept stay, so from then on the history grows past that limit. Your games are on DATA and, per champion and mode, on the
champion's fifth page.

**SEASON** counts from the start of the newest ranked season (2026: January 8, April 29, July 29). **Season started** in Settings
changes that, for example to January 8 for the whole year.

## Building and installing

The plugin is built against the companion's source (this repository) and must match its version: this one needs plugin API 3
(companion 0.9.32 or newer).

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
D=~/.var/app/io.github.Kyr4l.MsfsLinuxCompanion/config/msfs-linux-companion/plugins/league
mkdir -p "$D"
cp build-league-flatpak/league.so "$D/league.so.new" && mv "$D/league.so.new" "$D/league.so"
```

Copy, then rename: companions up to 0.9.31 run the plugin straight from that file, and a plain `cp` over it while they run crashes
them. Later versions run a copy of their own.

Then **Settings > Plugins > Reload plugins** (or restart the companion).

## What it keeps

In the plugin's data folder (`~/.local/state/msfs-linux-companion/plugins/league/`; in the Flatpak
`~/.var/app/io.github.Kyr4l.MsfsLinuxCompanion/.local/state/msfs-linux-companion/plugins/league/`):

* `ddragon.json`: champion, spell and rune names from Data Dragon, checked once a day;
* `seen.json`: the rank each player had when you last met them (at most 2000 players), for SEEN BEFORE;
* `lp.json`: your solo/duo rank each time it changed (at most 300 entries), for the LP page;
* `state.json`: the watch list and the profiles opened lately;
* `history-<account>.jsonl`: your games, one line of numbers each (about 120 bytes; at most 20,000 games);
* `history-<account>.json`: how far the listing and the reading are.

## Limits

* Roles and premades are guessed. Roles: Smite is always the jungler. Then the role each champion is played in, counted in every
  game of your kept history (the other nine players), then each player's recent positions (above all on the champion played now).
  The other spells only break a tie: Ignite goes anywhere, top laners take Ghost or Ignite as often as Teleport.
  Premades: teammates in at least 2 of either player's 10 recent games; two players who met by chance twice look the same.
* Riot's limits for personal keys are 20 requests a second and 100 every 2 minutes. The plugin stays under both and fills a game
  in order: ranks and mastery of everyone first, recent games after. A full game takes a minute or two with a fresh cache.
* A game shows once it has started: Riot's API has no champion select.
* Riot's API has no rank of past seasons: SEEN BEFORE is the plugin's own record.
* No ability, summoner spell or ultimate timers for enemies: Riot's policies do not allow them.
