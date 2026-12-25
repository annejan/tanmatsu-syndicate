// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// See fs_script.h.

#include "fs_script.h"

#include <cstdio>
#include <fstream>
#include <sstream>

#include "fs-engine/system/system.h"

bool FsScript::load(const std::string &path) {
    std::ifstream in(path);
    if (!in) {
        return false;
    }
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::istringstream words(line);
        if (line.rfind("args ", 0) == 0) {
            std::string word;
            words >> word;
            while (words >> word) {
                args_.push_back(word);
            }
            continue;
        }
        Step s;
        words >> s.at >> s.action;
        std::getline(words >> std::ws, s.rest);
        steps_.push_back(s);
    }
    return true;
}

static void writePicture(const std::string &path, const uint16_t *p, int w, int h) {
    FILE *f = fopen(path.c_str(), "wb");
    if (f == nullptr) {
        return;
    }
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    std::vector<uint8_t> line(static_cast<size_t>(w) * 3);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint16_t v = p[y * w + x];
            line[x * 3] = static_cast<uint8_t>((v >> 11) << 3);
            line[x * 3 + 1] = static_cast<uint8_t>(((v >> 5) & 63) << 2);
            line[x * 3 + 2] = static_cast<uint8_t>((v & 31) << 3);
        }
        fwrite(line.data(), 1, line.size(), f);
    }
    fclose(f);
}

bool FsScript::run(uint32_t now, const uint16_t *picture, int w, int h, const std::string &folder,
                   std::deque<fsp_event_t> &events) {
    auto push = [&events](fsp_event_type_t type, uint32_t code, int dx = 0, int dy = 0) {
        events.push_back({type, code, dx, dy});
    };
    while (!steps_.empty() && steps_.front().at <= now) {
        const Step s = steps_.front();
        steps_.pop_front();
        std::istringstream in(s.rest);
        if (s.action == "move") {
            int x = 0, y = 0;
            in >> x >> y;
            Point2D at;
            g_System.getMousePos(at);
            push(FSP_MOVE, 0, x - at.x, y - at.y);
        } else if (s.action == "click" || s.action == "rclick") {
            push(FSP_BUTTON_DOWN, s.action == "click" ? 1 : 3);
            push(FSP_BUTTON_UP, s.action == "click" ? 1 : 3);
        } else if (s.action == "down" || s.action == "up") {
            uint32_t button = 1;
            in >> button;
            push(s.action == "down" ? FSP_BUTTON_DOWN : FSP_BUTTON_UP, button);
        } else if (s.action == "key" || s.action == "keydown" || s.action == "keyup") {
            uint32_t code = 0;
            in >> code;
            if (s.action != "keyup") {
                push(FSP_KEY_DOWN, code);
            }
            if (s.action != "keydown") {
                push(FSP_KEY_UP, code);
            }
        } else if (s.action == "mods") {
            uint32_t mask = 0;
            in >> mask;
            push(FSP_MODS, mask);
        } else if (s.action == "text") {
            for (const char c : s.rest) {
                push(FSP_TEXT, static_cast<unsigned char>(c));
            }
        } else if (s.action == "shot") {
            writePicture(folder + "/" + s.rest + ".ppm", picture, w, h);
            fsp_printf("script: %s at %u ms\n", s.rest.c_str(), static_cast<unsigned>(now));
        } else if (s.action == "quit") {
            return true;
        } else {
            fsp_printf("ERROR: unknown script action %s\n", s.action.c_str());
        }
    }
    return false;
}
