# Syndicate for Tanmatsu

[FreeSynd](https://github.com/bni/freesynd), the free engine for Syndicate
(Bullfrog, 1993), on the [Tanmatsu](https://tanmatsu.cloud) badge (ESP32-P4,
800x480, no GPU).

**Status:** it runs on the badge with picture, sound and music: intro, menus,
missions, saves. Missions show 30 to 40 pictures a second. The release build
has been played on the badge. Not every mission has been tried.

The app for the badge is on the
[releases page](https://github.com/annejan/tanmatsu-syndicate/releases).

You need your own copy of the game. The app and this repository contain no
game data.

## Game data

Copy the files of the game's `DATA` folder to `/freesynd/data` on the SD card
(11 MB). In the GOG edition of Syndicate Plus that is `SYNDICAT/DATA`;
`innoextract` opens its installer. American Revolt (`DATADISK`) is not
supported by the engine.

Without the files the app says which one it misses and goes back to the
launcher. Settings (`user.conf`), saves and, in a debug build, the log
(`freesynd-log.txt`) go into `/freesynd`.

## Keys

| Key | Does |
|---|---|
| Arrows | move the pointer (faster while held); at the edge of the screen the map moves |
| Left space bar | left mouse button: walk, pick up, get in, menus |
| Right space bar | right mouse button: shoot |
| Middle space bar | Space: ends a mission that is won or lost |
| Fn + arrows, or W A S D | move the map |
| Tab (hold) + arrows | move the map with the pointer |
| 1 ... 4 | select an agent; 0: all agents, or one |
| F1 ... F6, Fn + F1, Fn + F2 | pick item 1 to 8 of the agent |
| Both outer space bars | all agents to full power |
| P | pause |
| Esc | leave the mission or menu |
| Fn + F1 ... F6 | F7 ... F12 |
| Fn + Backspace | Delete |
| Fn + F | pictures per second |
| Volume keys | volume |
| Power button | leave the game (twice: at once) |

A USB mouse on the USB-A port works too. The other keys are the engine's own.

## Build

```
git clone --recursive https://github.com/annejan/tanmatsu-syndicate
cd tanmatsu-syndicate
make badgelink                 # once: the upload tool
make build DEVICE=tanmatsu
make install DEVICE=tanmatsu   # over badgelink, with the launcher running
```

ESP-IDF v6.0.2. `RELEASE=1` builds without log and console. The engine is an
unchanged submodule; `components/freesynd/sources.cmake` says what is built
of it and what the build changes in copies. `components/freesynd/port` has the
picture, the sound and the input, without SDL.

`host/` builds the same engine and port for a PC without a window: input comes
from a script, pictures and sound go to files (`host/host_platform.cpp`,
`components/freesynd/port/fs_script.h`).

`NOTES.md` has the decisions and the measurements.

## Licence

GPL-3.0-or-later, like FreeSynd. `LICENSE` lists the parts.

Syndicate is a trademark of Electronic Arts. This port is not made, endorsed
or supported by Electronic Arts or by the FreeSynd team.
