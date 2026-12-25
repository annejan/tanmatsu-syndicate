// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT

#pragma once

#include "fs_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

// The next event from the keys or the mouse.
bool fs_input_poll(fsp_event_t* ev);

// Stops the task that reads the badge's keys, before the launcher starts.
void fs_input_stop(void);

// From fs_tanmatsu.cpp: the power button was pressed.
void fs_tanmatsu_leave(void);

#ifdef __cplusplus
}
#endif
