// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Input from a text file, for tests with nobody at the keys: on the PC
// (host/) and in the badge's debug build (/sd/freesynd/script.txt).
//
// The first line can be "args <FreeSynd's options>". Then one action a line,
// "<ms> <action>", in order of time:
//   1000 move 320 200        the pointer, in the coordinates of the screen
//   1200 click               also: rclick, down <button>, up <button>
//   1500 key 4               an FS_KeyCode; also: keydown, keyup
//   1550 mods 64             FS_KeyMod bits that are held from now on
//   1600 text HELLO
//   2000 shot name           a picture of the screen, name.ppm
//   9000 quit                ends the run

#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "fs_platform.h"

class FsScript {
public:
    bool load(const std::string &path);
    const std::vector<std::string> &args() const { return args_; }

    // Does what is due. The input goes to `events`; `picture` is what was
    // just shown, for a shot, which goes to `folder`. True: the run ends.
    bool run(uint32_t now, const uint16_t *picture, int w, int h, const std::string &folder,
             std::deque<fsp_event_t> &events);

private:
    struct Step {
        uint32_t at;
        std::string action, rest;
    };
    std::deque<Step> steps_;
    std::vector<std::string> args_;
};
