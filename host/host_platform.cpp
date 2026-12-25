// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// fs_platform.h on a PC, for tests: no window, input from a script, and a
// clock of its own that goes 20 ms on with every picture, so that a run is
// fast and always the same.
//
//   fshost <data folder> <script> <output folder> [FreeSynd's options]
//
// port/fs_script.h describes the script. Its pictures go to the output folder.
// The sound goes to <output folder>/sound.wav.

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "app.h"
#include "fs_platform.h"
#include "fs_script.h"

namespace {

constexpr uint32_t kFrameMs = 20;

FsScript script;
std::deque<fsp_event_t> events;
std::string outFolder;
uint32_t clockMs = 1;
std::vector<uint16_t> pictures[2];
int pictureNumber;
fsp_audio_fill_t fillSound;
FILE *wav;
uint32_t wavFrames;
int soundPeak;
uint64_t soundClipped;
uint32_t framesTotal;
uint64_t drawMicros, tilesTotal, spritesTotal;

[[noreturn]] void finish(int status) {
    if (wav != nullptr) {
        const uint32_t bytes = wavFrames * 4;
        auto put = [](long at, uint32_t v) {
            fseek(wav, at, SEEK_SET);
            fwrite(&v, 4, 1, wav);
        };
        put(4, 36 + bytes);
        put(40, bytes);
        fclose(wav);
    }
    std::fprintf(stderr, "%u frames, %.2f ms each to draw; %.0f tiles, %.0f sprites a frame; sound peak %d, %llu samples clipped\n",
                 framesTotal, framesTotal ? drawMicros / 1000.0 / framesTotal : 0.0,
                 framesTotal ? static_cast<double>(tilesTotal) / framesTotal : 0.0,
                 framesTotal ? static_cast<double>(spritesTotal) / framesTotal : 0.0, soundPeak,
                 static_cast<unsigned long long>(soundClipped));
    std::_Exit(status);
}

}  // namespace

extern "C" {

uint16_t *fsp_picture(void) {
    return pictures[pictureNumber].data();
}

void fsp_present(const uint16_t *picture, int w, int h, float) {
    clockMs += kFrameMs;
    fsp_stats_t s;
    fsp_take_stats(&s);
    framesTotal += s.frames;
    drawMicros += s.draw_us;
    tilesTotal += s.tiles;
    spritesTotal += s.sprites;
    if (fillSound != nullptr) {
        int16_t block[FSP_AUDIO_RATE * kFrameMs / 1000 * 2];
        const int frames = sizeof(block) / 4;
        fillSound(block, frames);
        for (int16_t v : block) {
            soundPeak = std::max(soundPeak, std::abs(static_cast<int>(v)));
            soundClipped += v == 32767 || v == -32768;
        }
        fwrite(block, 4, frames, wav);
        wavFrames += frames;
    }
    if (script.run(clockMs, picture, w, h, outFolder, events)) {
        finish(0);
    }
    pictureNumber ^= 1;
}

uint32_t fsp_ticks_ms(void) {
    // The engine draws nothing while the clock stands still.
    static uint32_t last, calls;
    if (clockMs != last) {
        last = clockMs;
        calls = 0;
    } else if (++calls > 8) {
        clockMs++;
    }
    return clockMs;
}

void fsp_delay_ms(uint32_t ms) {
    clockMs += ms;
}

// Two threads, as the badge has two cores: a race shows here too.
void fsp_parallel(void (*work)(void *arg, int i, int worker), void *arg, int count) {
    std::atomic<int> next {0};
    auto drain = [&](int worker) {
        for (int i; (i = next.fetch_add(1)) < count;) {
            work(arg, i, worker);
        }
    };
    std::thread helper(drain, 1);
    drain(0);
    helper.join();
}

void *fsp_alloc_fast(uint32_t bytes) {
    return malloc(bytes);
}

void fsp_free_fast(void *p) {
    free(p);
}

uint32_t fsp_micros(void) {
    using namespace std::chrono;
    return static_cast<uint32_t>(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
}

bool fsp_poll(fsp_event_t *ev) {
    if (events.empty()) {
        return false;
    }
    *ev = events.front();
    events.pop_front();
    return true;
}

void fsp_text_input(bool) {}

bool fsp_audio_start(fsp_audio_fill_t fill) {
    wav = fopen((outFolder + "/sound.wav").c_str(), "wb");
    const uint32_t rate = FSP_AUDIO_RATE, bytes = rate * 4, sixteen = 16, zero = 0;
    const uint16_t format[2] = {1, 2}, align[2] = {4, 16};
    fwrite("RIFF", 1, 4, wav);
    fwrite(&zero, 4, 1, wav);
    fwrite("WAVEfmt ", 1, 8, wav);
    fwrite(&sixteen, 4, 1, wav);
    fwrite(format, 2, 2, wav);
    fwrite(&rate, 4, 1, wav);
    fwrite(&bytes, 4, 1, wav);
    fwrite(align, 2, 2, wav);
    fwrite("data", 1, 4, wav);
    fwrite(&zero, 4, 1, wav);
    fillSound = fill;
    return true;
}

void fsp_audio_stop(void) {
    fillSound = nullptr;
}

void fsp_error(const char *text) {
    std::fprintf(stderr, "FATAL: %s\n", text);
}

int fsp_printf(const char *format, ...) {
    va_list args;
    va_start(args, format);
    const int n = vfprintf(stderr, format, args);
    va_end(args);
    return n;
}

}  // extern "C"

int main(int argc, char *argv[]) {
    if (argc < 4) {
        std::fprintf(stderr, "fshost <data folder> <script> <output folder> [options]\n");
        return 2;
    }
    outFolder = argv[3];
    std::filesystem::create_directories(outFolder);
    if (!script.load(argv[2])) {
        std::fprintf(stderr, "no script %s\n", argv[2]);
        return 2;
    }
    for (auto &p : pictures) p.resize(FSP_MAX_W * FSP_MAX_H);

    const std::string ini = outFolder + "/conf";
    std::filesystem::create_directories(ini);
    std::ofstream(ini + "/freesynd.ini") << "freesynd_data_dir = " << FS_HOST_DATA << "\ndata_dir = " << argv[1]
                                         << "\ntime_for_click = 80\n";
    if (!std::filesystem::exists(ini + "/user.conf")) {
        std::ofstream(ini + "/user.conf") << "fullscreen = true\nplay_intro = false\ntest_data = false\nlanguage = 4\n"
                                          << "sound_volume = 100\nsave_data_dir = " << ini << "/save\n";
    }
    std::vector<std::string> args {"freesynd", "-i", ini, "-u", ini};
    args.insert(args.end(), script.args().begin(), script.args().end());
    for (int i = 4; i < argc; i++) args.push_back(argv[i]);
    std::vector<char *> raw;
    for (auto &a : args) raw.push_back(a.data());

    srand(1);
    int res;
    {
        App app;
        res = app.run(static_cast<int>(raw.size()), raw.data());
        app.destroy();
    }
    finish(res);
}
