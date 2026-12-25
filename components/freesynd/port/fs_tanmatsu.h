// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define FS_SD_MOUNT  "/sd"
#define FS_FOLDER    "/freesynd"             // as the player sees it on the card
#define FS_GAME_DIR  FS_SD_MOUNT FS_FOLDER   // settings, log and saves
#define FS_DATA_DIR_SD FS_GAME_DIR "/data"   // the player's copy of Syndicate
#define FS_FILES_DIR FS_GAME_DIR "/files"    // FreeSynd's own files, written by the app

// Shows a text until a key goes down, then starts the launcher.
typedef void (*fs_fatal_fn)(const char* text);

// Starts the game on a task of its own and returns.
void fs_tanmatsu_start(fs_fatal_fn fatal);

#ifdef __cplusplus
}
#endif
