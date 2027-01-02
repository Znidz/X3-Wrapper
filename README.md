# Tx3

*Called X3 Wrapper until version 0.2.19.*

Runs the PlayStation game Tempest X3 on the R36S and similar handhelds, and adds new effects, proper stick control and a soundtrack that writes itself as you play.

![Tx3](docs/preview.png)

You need your own disc image of the **American** version (SLUS-00283). No game data is included.

## What it adds

- **Looks:** glow, colour trails and backdrops that change with each level. Pick from Neon, Melt, Trippy, Tempest 3000 or the original picture.
- **Reactions:** shockwaves for the Superzapper, a flash when you lose a life.
- **Stick control:** the game's hidden analogue mode, spread over the whole stick.
- **Music:** composed live by the [GROOVE-36](https://github.com/Znidz/GROOVE-36) sound engine, and flowing across every genre it knows: the drums, the bass and the rest each drift from one to another as you play, from jungle and techno to 8-bit, psytrance and tape-studio electronics, with ambient for the menus. Every game gets new tunes, and each one builds up and re-phrases itself as you play. Mark a tune good or bad and it learns what you like. The original music is a setting away.
- **Or just one kind:** **Music** is on MIX to begin with. You can also hold it to jungle, rave, ambient, 8-bit, glitch hop, Detroit techno, synthwave, electro, psytrance or radiophonic (early Moog records, 1960s tape studios and new age cassettes in one). Those from 8-bit on also play in the menus, more gently.
- **Restart Best:** start from any level you have reached, with your best score and most lives from there.
- **Bullet time:** a second of slow motion when something is about to catch you, then a recharge.
- **[Online leaderboard](https://x3-scores.stdenys.workers.dev):** the best Tempest X scores of the day, the week, the month and all time, if you want to be in it. No account, just a nickname.

## Install

1. Download [Tx3-R36S.zip](download/Tx3-R36S.zip) and unzip it.
2. Copy `Tx3.sh` and the `x3wrapper` folder into `roms/ports`.
3. Put your disc image (`.chd`, or `.bin` and `.cue`) in `x3wrapper/game` or `roms/psx`.
4. Refresh the game list and start it from Ports.

## Controls

| Button | What it does |
|---|---|
| Left stick | Move: the further you push, the faster |
| D-pad | Move at the original speed |
| B or R1 | Fire |
| Y or L2 | Superzapper |
| A | Jump, once you have the power-up |
| L1 | Change view |
| Right stick | Music: left and right for the filter, up for echo. Off until you turn on **Right stick bends music** in the menu |
| START | Pause |
| SELECT | Menu |
| SELECT + up / down | This tune is good / bad |
| SELECT + L1 / R1 | Change the look |
| SELECT + START | Quit. Your place is kept |

## Leaderboard

The first time you start it, Tx3 asks for a nickname (up to 16 characters; everyone can see it) and suggests one. Change or remove it with **NICKNAME** in the menu. Without one nothing is sent, and with one only the name, the score and the level are.

- **Android:** your score is sent by itself when a game of Tempest X ends. **LEADERBOARD** in the menu shows the ten best.
- **R36S:** **LEADERBOARD** shows a QR code. Scan it with your phone to send your best score, then press A.

Android and the R36S each have a leaderboard of their own.

A game counts from its very start: one begun with Restart Best, or taken up again from **Go back to saved place**, does not. Carrying on where you left off when you quit is fine. The older Tempest games on the disc have no board. [How it works](server/README.md)

If something goes wrong, `log.txt` in the `x3wrapper` folder says what happened.

## Android

![The phone version: the web fills an upright screen](docs/android.jpg)

A test version for phones: Android 7 or later, 64-bit ARM. Download `Tx3.apk` from the [Android release](https://github.com/Znidz/Tx3/releases/tag/android) and open it on the phone. It asks for your disc image the first time: `.chd`, `.7z`, `.zip`, or `.bin` with its `.cue`.

| On the phone | What it does |
|---|---|
| Slide a thumb left and right | Steer. The claw follows it like a dial |
| Finger on the screen | Fire, for as long as it is down |
| Two quick taps | Jump, once you have the power-up |
| AUTO | Autofire on or off |
| ZAP | Superzapper |
| Three lines, or Back | Menu. The game waits |
| In the game's own menus | Swipe to move, tap to choose |

The films at the start are skipped, so it opens on the game's menu. What the PlayStation cut off at the edges of its picture, such as the menus' patterns, the zap's rays, wire-frame shapes, explosions and the spiral behind GAME OVER, carries on over the whole screen, and the edge itself is blended away. The warp triangles you have collected are shown under the level number.

The menu opens on five parts: GAME, EFFECTS, AUDIO, CONTROLS and ABOUT. Tap one for its settings, and tap its name at the top, or Back, to return. When there is a newer version, ABOUT has **UPDATE TO ...**: tap it to download it, then open the file. The app asks GitHub for the newest version when you first open the menu.

Under CONTROLS:

- **Phone held**: UPRIGHT or SIDEWAYS.
- **Picture**: FILL makes the web as big as the screen allows without stretching it, WHOLE shows the game's picture as it was.
- **Vibration**: OFF, LIGHT, MEDIUM or STRONG. You feel each line of the web you cross, jumps and landings, kills, power-ups, the Superzapper, a flipper beside you on the rim, and more. **Tick on every lane** turns off just the first of those.
- **Steer with**: THUMB, or TILT to steer by tilting the phone. **Thumb speed**, **Tilt sensitivity**, **Tilt dead zone** and **Reverse steering** adjust them.
- **FlipPad mode**: for an 8BitDo FlipPad. The game stays above the pad and the pad's buttons play. It turns on by itself if the pad gives its name. **FlipPad edge** moves the picture's lower edge by up to 6 mm.

`android/build.sh` builds it, and GitHub Actions does so at each change (`.github/workflows/android.yml`).

## How it works

| File | What it does |
|---|---|
| `src/main.c` | Runs the emulator, reads the buttons, watches the game's memory, draws the picture and the menu |
| `src/shaders.h` | The effects: small programs for the graphics chip |
| `src/music.c` | The composer: chords, bass, a hook and drums, and what you like |
| `src/groove/` | GROOVE-36's sound engine, with small additions made by `tools/patch_groove.py` |
| `tools/listen.c` | Renders the soundtrack to a file on a PC, without the game |

`build.sh` builds the program. The emulator, `core.so` in the download, is PCSX-ReARMed built from its own source: see [CREDITS.md](CREDITS.md).

## Licence

GPL-3.0-or-later. An unofficial fan project, not connected with Atari, Interplay, High Voltage Software or Llamasoft.
