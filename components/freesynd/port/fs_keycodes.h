// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// The numbers of FreeSynd's FS_KeyCode and FS_KeyMod (engine/include/
// fs-engine/io/keys.h) for C code. fs_tanmatsu.cpp compares them.

#pragma once

enum {
    FSK_ESCAPE    = 1,
    FSK_BACKSPACE = 2,
    FSK_SPACE     = 3,
    FSK_RETURN    = 4,
    FSK_UP        = 11,
    FSK_DOWN      = 12,
    FSK_RIGHT     = 13,
    FSK_LEFT      = 14,
    FSK_INSERT    = 15,
    FSK_HOME      = 16,
    FSK_END       = 17,
    FSK_PAGEUP    = 18,
    FSK_PAGEDOWN  = 19,
    FSK_DELETE    = 20,
    FSK_F1        = 21,  // F1..F12
    FSK_A         = 33,  // A..Z
    FSK_0         = 59,  // 0..4
    FSK_PLUS      = 64,
    FSK_MINUS     = 65,
    FSK_TAB       = 109,
};

enum {
    FSM_LSHIFT = 0x0001,
    FSM_RSHIFT = 0x0002,
    FSM_LCTRL  = 0x0040,
    FSM_RCTRL  = 0x0080,
    FSM_LALT   = 0x0100,
    FSM_RALT   = 0x0200,
};
