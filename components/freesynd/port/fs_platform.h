// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// What the FreeSynd port layer (system_soft.cpp, audio_soft.cpp) needs from
// the machine below it. Two implementations: the badge (fs_tanmatsu.cpp,
// fs_input.c) and the PC, for tests (host/host_platform.cpp).

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The largest picture: the panel, which is what a mission is drawn at.
#define FSP_MAX_W 800
#define FSP_MAX_H 480

// Pictures. fsp_picture() gives a free RGB565 picture of FSP_MAX_W x
// FSP_MAX_H pixels to draw into; it waits when the panel still reads it.
// fsp_present() offers it, with lines `w` pixels apart, and `aspect` the
// height of a pixel over its width.
uint16_t* fsp_picture(void);
void      fsp_present(const uint16_t* picture, int w, int h, float aspect);

uint32_t fsp_ticks_ms(void);
void     fsp_delay_ms(uint32_t ms);

// Input. `code` is the engine's FS_KeyCode for the key events, a Unicode
// code point for FSP_TEXT, the engine's FS_KeyMod bits for FSP_MODS, and the
// button number for the button events (1 left, 2 middle, 3 right).
typedef enum {
    FSP_NONE = 0,
    FSP_QUIT,
    FSP_KEY_DOWN,
    FSP_KEY_UP,
    FSP_TEXT,
    FSP_MODS,
    FSP_MOVE,  // the pointer moved by dx, dy
    FSP_BUTTON_DOWN,
    FSP_BUTTON_UP,
} fsp_event_type_t;

typedef struct {
    fsp_event_type_t type;
    uint32_t         code;
    int              dx, dy;
} fsp_event_t;

bool fsp_poll(fsp_event_t* ev);
// Text events are wanted (a text field has the focus).
void fsp_text_input(bool on);

// Sound: `fill` is called for interleaved stereo frames at FSP_AUDIO_RATE,
// from a task of its own.
#define FSP_AUDIO_RATE 44100
typedef void (*fsp_audio_fill_t)(int16_t* samples, int frames);
bool fsp_audio_start(fsp_audio_fill_t fill);
void fsp_audio_stop(void);

// Memory that is read for every pixel or sample; NULL when there is none.
void* fsp_alloc_fast(uint32_t bytes);
void  fsp_free_fast(void* p);

// Calls work(arg, i, worker) once for each i from 0 to count - 1, on both
// cores, and returns when all are done. `worker` is 0 or 1: two calls at the
// same time have different ones.
void fsp_parallel(void (*work)(void* arg, int i, int worker), void* arg, int count);

// An error that ends the game, to be shown to the player at the end.
void fsp_error(const char* text);
// The engine's printf(), into the log.
int fsp_printf(const char* format, ...) __attribute__((format(printf, 1, 2)));

// Implemented by the port layer, for the heartbeat and the frame rate.
typedef struct {
    uint32_t frames;
    uint32_t draw_us;     // from the start of the drawing to the present
    uint32_t raster_us;   // of draw_us: Canvas::flush()
    uint32_t wait_us;     // waiting for a free picture
    uint32_t mix_us;      // sound effects
    uint32_t music_us;    // the OPL synthesizer
    uint32_t tiles;       // blits from the tile set
    uint32_t sprites;     // all other blits
} fsp_stats_t;
void fsp_take_stats(fsp_stats_t* out);  // and starts again from zero
void fsp_toggle_fps(void);
uint32_t fsp_micros(void);

#ifdef __cplusplus
}
#endif
