# NOTES: Syndicate (FreeSynd) on the Tanmatsu

## The human's answers
- 2026-12-25: `/port-game FreeSynd`; "GoG files in ~/Downloads"; "I'm not near computer but Tanmatsu is
  connected". So: tests run unattended, with a script on the card and the camera.

## Questions for the human (open)
- Nobody has played it yet. Publishing waits for the human.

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

## Builds
- 1 (debug): first boot. Nothing measured yet.

## Lessons for the skill
- `std::format` links libstdc++'s `floating_to_chars.o`, 154 KB, even when no float is printed. Own
  definitions of `std::to_chars` for float, double and long double (snprintf) keep it out. Source:
  `components/freesynd/port/float_to_chars.cpp`. Badge: no. Belongs: scaffold/size-and-make.md.
- `idf_component_register` needs its include folders to exist: make a folder for generated headers first,
  and not in the early expansion pass. Source: `components/freesynd/CMakeLists.txt`. Belongs:
  scaffold/patching.md.
- One badgelink connection for a whole folder of small files: `tools/upload_tree.py`. Belongs:
  storage-memory.md.
