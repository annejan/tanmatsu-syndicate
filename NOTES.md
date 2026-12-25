# NOTES: Syndicate (FreeSynd) on the Tanmatsu

## The human's answers
- 2026-12-25: `/port-game FreeSynd`; "GoG files in ~/Downloads"; "I'm not near computer but Tanmatsu is
  connected". So: tests run unattended, with a script on the card and the camera.
- 2026-12-25, with the release build on the badge: "Everything is perfect", "plz do release",
  "mouse works too", "and sound is great".

## Decisions
- Engine: bni/freesynd 2f8657e, an unchanged submodule. GPL-3.0-or-later. C++20 with exceptions and RTTI.
- No SDL: `port/system_soft`, `gfx_soft` and `audio_soft` implement the engine's own System, texture and
  Audio classes. 8-bit textures go through a 256-entry RGB565 table into an RGB565 picture.
- Missions run at 800x480, 1:1. Menus are 640x400 with a pixel aspect of 1.2, as on a 4:3 monitor.
- Sound: 16 channels, 44100 Hz. Music: libADLMIDI, bank 19 "AIL (Syndicate)", DOSBox OPL3 at 22050 Hz.
- Data in `/sd/freesynd/data`; the engine's own text files are in the app and go to `/sd/freesynd/files`
  at start. No check of all data files at start (`test_data = false`): it reads 11 MB.
- American Revolt is not supported by the engine.
- `port/float_to_chars.cpp`: std::format pulled in 154 KB of float tables. Debug app 1800112 -> 1645424 bytes.
- Slug `com.annejan.freesynd`, release macro `FS_RELEASE`, port file prefix `fs_`.

## Badge protocol
- `badge_claim` with `/sd/freesynd`, `appfs_install`, release after. Data: `tools/upload_tree.py`.
- Unattended: `/sd/freesynd/script.txt` (format: `port/fs_script.h`), debug builds only. Remove it after.

## Builds (2026-12-25, all debug, all unattended with a script)
- 1: first boot to the menus and briefing at 48 fps. Crash when a mission starts: `initMinimapTexture()` has
  a 256 KB array on the stack, and the game's stack was 256 KB. Now 512 KB in PSRAM.
- 2: mission 1 runs at 13 fps (74.6 ms a frame). `std::bad_alloc` at the first walk order: plain `char` is
  unsigned on RISC-V and `createPath()` counts below zero in one. `-fsigned-char` for the engine.
- 3: recorded drawing in bands on both cores: raster 74.6 -> 18.8 ms, 19 fps. Mission 1 to the debrief.
- 4: two engine loops patched (`sources.cmake`: the spatial grid, the map walk): mission 1 near the panel's
  limit. Mission 18 (1284 tiles in view) 21 fps, raster 36 ms.
- 5: front to back with a bit for each pixel that is done, no band buffers: raster 24.6 ms, 28.6 fps.
- 6: runs before pixels in the tile data: no gain. Kept, it is not slower.
- 7: whole tiles skipped per band, runs joined over words: raster 21.6 ms, 30 fps in mission 18, 40 fps in
  lighter scenes (the ceiling at 800x480), menus and intro 58 to 60 fps.
- 8: fixes from the code review (pointer warp, typing on a USB keyboard, power button while loading, short arrow
  taps, a crash when quitting between two films, repeating bips). Mission 1 by script to the debrief: 34 fps
  in a street scene, clean quit. This debug build (crc32 0x7cba7811) is on the badge.
- The release build is 1477472 bytes, 23 pages. It takes no script.
- The film of a won mission has applause with 99 repeats, and nothing in the engine stops it: only sounds
  shorter than a second repeat (`audio_soft.cpp`).
- 9: speaker volume 100 at start (was 60). A 60 s recording of the intro at volume 60 (2026-12-25 09:35) has no
  match with the host's sound of the intro: the microphone did not hear the badge. The Heroes II port found
  the same with a human. At 100 the microphone hears it up to 18 dB above the room, and
  the recording matches the host's sound (correlation 0.73, next best place 0.28). This build (crc32
  0x3546a7fe) was on the badge until the release build.
- Release build (crc32 0x018a2db7) in AppFS and as a package in `/sd/apps/com.annejan.freesynd`. The human:
  "Everything is perfect".
- Tested by script: intro, menus, briefing, team selection, missions 1 and 18, walking, shooting, debrief,
  save, load, a text field, quit. By the human: the USB mouse and the sound.
  They did not say which missions they tried.

## Release 0.1.0 (2026-12-25)
- Repository public, tag `v0.1.0`, app repository pull request Nicolai-Electronics/app-repository#362.
- The CI binary (crc32 0xead24b0f) is in AppFS and in `/sd/apps/com.annejan.freesynd`. It differs from the build that
  the human played only in version, build time and hashes (74 bytes). It was started; the camera was dark, so
  nobody has confirmed its picture yet.
- For a next version: the engine got six commits of game logic on 2026-12-25 (2f8657e..9c2a151: weapon timers, aim and
  armour fixes, a new AI for enemy agents that its author calls "in progress"). Our patched copies
  (`sources.cmake`) touch mission.cpp, which changed there.
- Gaps in the engine at 2f8657e: American Revolt; objective type 0x00 and part of the mission scripts
  (`missionmanager.cpp`); persuaded civilians bring no money and dead civilians do not change a country's mood
  (`Mission::updateStats()`); two halves of slopes for the pointer (`adjustForSlopeNS/EW`).

## Lessons for the skill
- `std::format` links libstdc++'s `floating_to_chars.o`, 154 KB, even when no float is printed. Own
  definitions of `std::to_chars` for float, double and long double (snprintf) keep it out. Source:
  `components/freesynd/port/float_to_chars.cpp`. Badge: no. Belongs: scaffold/size-and-make.md.
- `idf_component_register` needs its include folders to exist: make a folder for generated headers first,
  and not in the early expansion pass. Source: `components/freesynd/CMakeLists.txt`. Belongs:
  scaffold/patching.md.
- One badgelink connection for a whole folder of small files: `tools/upload_tree.py`. Belongs:
  storage-memory.md.
- Plain `char` is unsigned on RISC-V: `-fsigned-char` for every engine from the PC. FreeSynd's path search
  looped until memory was full. Source: `components/freesynd/CMakeLists.txt`. Badge: yes. Belongs:
  scaffold/toolchain.md.
- An isometric map with much overdraw: record the drawing steps, then paint them from the last to the first
  with a bit for each pixel that is done, in bands on both cores. 74.6 -> 21.6 ms for a heavier scene.
  Source: `components/freesynd/port/gfx_soft.cpp`. Badge: yes. Belongs: display.md, symptoms/6-slow.md.
- A C++ engine can spend a third of the frame on `vector<vector<T>>::assign()` for each tile of the map.
  The profiler showed it in one run. Source: `sources.cmake`, the patch of mission.cpp. Badge: yes.
  Belongs: symptoms/6-slow.md.
- A script file on the card (move, click, key, text, shot, quit; `port/fs_script.h`), the same format as the
  host build, let a whole port be brought up with nobody at the badge. The app must leave by itself on an
  error then, not wait for a key. Badge: yes. Belongs: playtest.md, "Unattended runs".
- To know that a recording is the game and not the room: compare its log spectrum in 40 bands with the host
  build's sound.wav at every offset. `badge_listen`'s level alone misled: 3 dB over an older baseline was the
  room. Use 30 s; a recording of 5 or 10 s matched a silent part. Start at speaker volume 100, 60 is not heard.
  Badge: yes. Belongs: audio.md, playtest.md, "Unattended runs".
