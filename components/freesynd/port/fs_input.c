// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Input on the badge: its keyboard and a USB mouse. After
// tanmatsu-homm2's port/sdl2_events.c (MIT), without SDL.
//
// Syndicate is played with the mouse. Without one the badge keys make a
// pointer:
//   arrows          move the pointer (faster while held); at the edge of the
//                   screen the map moves
//   left space      left mouse button: walk, pick up, get in, menus
//   right space     right mouse button: shoot (hold)
//   both            all agents to full IPA (the engine's Panic Mode)
//   middle space    the space key: ends a mission that is won or lost
//   Fn + arrows     the arrow keys (move the map); W A S D do that too
//   Fn + F1..F6     F7..F12
//   Fn + Backspace  Delete
//   Fn + F          the frame rate on screen
// The volume keys change the speaker volume; the power button leaves.

#include <ctype.h>
#include <stddef.h>
#include <string.h>

#include "bsp/input.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "fs_input.h"
#include "fs_platform.h"
#include "tpk_audio.h"
#include "tpk_crashlog.h"
#include "usb_mouse.h"

// FS_KeyCode and FS_KeyMod of engine/include/fs-engine/io/keys.h, which is
// C++. fs_tanmatsu.cpp checks these numbers when it is compiled.
#include "fs_keycodes.h"

typedef struct {
    uint16_t pc;
    uint8_t  key;
} key_map_t;

// PC set 1 (BSP) to FS_KeyCode.
static const key_map_t key_map[] = {
    {BSP_INPUT_SCANCODE_ESC, FSK_ESCAPE},
    {BSP_INPUT_SCANCODE_ENTER, FSK_RETURN},
    {BSP_INPUT_SCANCODE_ESCAPED_KPENTER, FSK_RETURN},
    {BSP_INPUT_SCANCODE_TAB, FSK_TAB},
    {BSP_INPUT_SCANCODE_0, FSK_0},
    {BSP_INPUT_SCANCODE_1, FSK_0 + 1},
    {BSP_INPUT_SCANCODE_2, FSK_0 + 2},
    {BSP_INPUT_SCANCODE_3, FSK_0 + 3},
    {BSP_INPUT_SCANCODE_4, FSK_0 + 4},
    {BSP_INPUT_SCANCODE_MINUS, FSK_MINUS},
    {BSP_INPUT_SCANCODE_KPMINUS, FSK_MINUS},
    {BSP_INPUT_SCANCODE_EQUAL, FSK_PLUS},
    {BSP_INPUT_SCANCODE_KPPLUS, FSK_PLUS},
    {BSP_INPUT_SCANCODE_A, FSK_A + 'a' - 'a'},
    {BSP_INPUT_SCANCODE_B, FSK_A + 'b' - 'a'},
    {BSP_INPUT_SCANCODE_C, FSK_A + 'c' - 'a'},
    {BSP_INPUT_SCANCODE_D, FSK_A + 'd' - 'a'},
    {BSP_INPUT_SCANCODE_E, FSK_A + 'e' - 'a'},
    {BSP_INPUT_SCANCODE_F, FSK_A + 'f' - 'a'},
    {BSP_INPUT_SCANCODE_G, FSK_A + 'g' - 'a'},
    {BSP_INPUT_SCANCODE_H, FSK_A + 'h' - 'a'},
    {BSP_INPUT_SCANCODE_I, FSK_A + 'i' - 'a'},
    {BSP_INPUT_SCANCODE_J, FSK_A + 'j' - 'a'},
    {BSP_INPUT_SCANCODE_K, FSK_A + 'k' - 'a'},
    {BSP_INPUT_SCANCODE_L, FSK_A + 'l' - 'a'},
    {BSP_INPUT_SCANCODE_M, FSK_A + 'm' - 'a'},
    {BSP_INPUT_SCANCODE_N, FSK_A + 'n' - 'a'},
    {BSP_INPUT_SCANCODE_O, FSK_A + 'o' - 'a'},
    {BSP_INPUT_SCANCODE_P, FSK_A + 'p' - 'a'},
    {BSP_INPUT_SCANCODE_Q, FSK_A + 'q' - 'a'},
    {BSP_INPUT_SCANCODE_R, FSK_A + 'r' - 'a'},
    {BSP_INPUT_SCANCODE_S, FSK_A + 's' - 'a'},
    {BSP_INPUT_SCANCODE_T, FSK_A + 't' - 'a'},
    {BSP_INPUT_SCANCODE_U, FSK_A + 'u' - 'a'},
    {BSP_INPUT_SCANCODE_V, FSK_A + 'v' - 'a'},
    {BSP_INPUT_SCANCODE_W, FSK_A + 'w' - 'a'},
    {BSP_INPUT_SCANCODE_X, FSK_A + 'x' - 'a'},
    {BSP_INPUT_SCANCODE_Y, FSK_A + 'y' - 'a'},
    {BSP_INPUT_SCANCODE_Z, FSK_A + 'z' - 'a'},
    {BSP_INPUT_SCANCODE_F7, FSK_F1 + 6},
    {BSP_INPUT_SCANCODE_F8, FSK_F1 + 7},
    {BSP_INPUT_SCANCODE_F9, FSK_F1 + 8},
    {BSP_INPUT_SCANCODE_F10, FSK_F1 + 9},
    {BSP_INPUT_SCANCODE_F11, FSK_F1 + 10},
    {BSP_INPUT_SCANCODE_F12, FSK_F1 + 11},
    {BSP_INPUT_SCANCODE_ESCAPED_GREY_HOME, FSK_HOME},
    {BSP_INPUT_SCANCODE_ESCAPED_GREY_END, FSK_END},
    {BSP_INPUT_SCANCODE_ESCAPED_GREY_PGUP, FSK_PAGEUP},
    {BSP_INPUT_SCANCODE_ESCAPED_GREY_PGDN, FSK_PAGEDOWN},
    {BSP_INPUT_SCANCODE_ESCAPED_GREY_INSERT, FSK_INSERT},
    {BSP_INPUT_SCANCODE_ESCAPED_GREY_DEL, FSK_DELETE},
};

// The game's event queue

#define QUEUE_SIZE 128
static fsp_event_t queue[QUEUE_SIZE];
static int         queue_head, queue_count;

static void push(fsp_event_type_t type, uint32_t code, int dx, int dy)
{
    if (queue_count == QUEUE_SIZE) {
        return;
    }
    fsp_event_t* ev = &queue[(queue_head + queue_count) % QUEUE_SIZE];
    ev->type        = type;
    ev->code        = code;
    ev->dx          = dx;
    ev->dy          = dy;
    queue_count++;
}

static volatile bool text_wanted;

void fsp_text_input(bool on)
{
    text_wanted = on;
}

static void push_key(uint32_t key, bool pressed)
{
    // A letter that is typed into a text field comes as text. As a key it
    // would also start what the menu has on that letter.
    if (text_wanted && pressed && ((key >= FSK_A && key <= FSK_A + 25) || (key >= FSK_0 && key <= FSK_0 + 4) ||
                                   key == FSK_PLUS || key == FSK_MINUS)) {
        return;
    }
    push(pressed ? FSP_KEY_DOWN : FSP_KEY_UP, key, 0, 0);
}

// The pointer and its buttons, from a USB mouse and from the badge's keys.

static uint8_t usb_buttons, key_buttons;  // bit 0 left, 1 right, 2 middle

static void push_button(int b, bool pressed)
{
    static const uint8_t number[3] = {1, 3, 2};
    push(pressed ? FSP_BUTTON_DOWN : FSP_BUTTON_UP, number[b], 0, 0);
}

static void key_button(int b, bool pressed)
{
    if (((key_buttons >> b) & 1) == pressed) {
        return;
    }
    key_buttons = (uint8_t)(pressed ? (key_buttons | (1 << b)) : (key_buttons & ~(1 << b)));
    push_button(b, pressed);
}

static void poll_mouse(void)
{
    int     dx, dy, wheel;
    uint8_t now, changed;
    if (!usb_mouse_poll(&dx, &dy, &wheel, &now, &changed)) {
        return;
    }
    if (dx != 0 || dy != 0) {
        push(FSP_MOVE, 0, dx, dy);
    }
    for (int b = 0; b < 3; b++) {
        const bool was = (usb_buttons >> b) & 1, is = (now >> b) & 1;
        if (was != is) {
            push_button(b, is);
        } else if ((changed >> b) & 1) {
            // Down and up again (or up and down) since the last report.
            push_button(b, !is);
            push_button(b, is);
        }
    }
    usb_buttons = now;
}

static bool    arrow_down[4];  // left, right, up, down
static int64_t arrow_since;
static int64_t last_move;

// Move the pointer for the arrows that are down: slow at first, for a small
// target, and up to 875 pixels a second after a second and a half.
static void move_pointer(void)
{
    if (!(arrow_down[0] || arrow_down[1] || arrow_down[2] || arrow_down[3])) {
        return;
    }
    const int64_t now     = esp_timer_get_time();
    int           elapsed = (int)((now - last_move) / 1000);
    if (elapsed < 16) {
        return;
    }
    if (elapsed > 100) {
        elapsed = 16;  // the game was loading
    }
    last_move          = now;
    const int64_t held = now - arrow_since;
    const int     per_16ms = held < 250000 ? 2 : (held < 700000 ? 5 : (held < 1500000 ? 9 : 14));
    const int     step     = (per_16ms * elapsed + 8) / 16;
    const int     dx       = (arrow_down[1] ? step : 0) - (arrow_down[0] ? step : 0);
    const int     dy       = (arrow_down[3] ? step : 0) - (arrow_down[2] ? step : 0);
    if (dx != 0 || dy != 0) {
        push(FSP_MOVE, 0, dx, dy);
    }
}

// Badge input

static bool     fn_held;
static uint32_t mods;

// Keys that are another key with Fn held. `sent` is what the key sent when
// it went down, so that it releases the same key whatever Fn does.
static struct {
    uint32_t pc;
    uint8_t  plain, with_fn, sent;
} fn_keys[] = {
    {BSP_INPUT_SCANCODE_F1, FSK_F1, FSK_F1 + 6, 0},
    {BSP_INPUT_SCANCODE_F2, FSK_F1 + 1, FSK_F1 + 7, 0},
    {BSP_INPUT_SCANCODE_F3, FSK_F1 + 2, FSK_F1 + 8, 0},
    {BSP_INPUT_SCANCODE_F4, FSK_F1 + 3, FSK_F1 + 9, 0},
    {BSP_INPUT_SCANCODE_F5, FSK_F1 + 4, FSK_F1 + 10, 0},
    {BSP_INPUT_SCANCODE_F6, FSK_F1 + 5, FSK_F1 + 11, 0},
    {BSP_INPUT_SCANCODE_BACKSPACE, FSK_BACKSPACE, FSK_DELETE, 0},
};

static void handle_arrow(int which, uint8_t key, bool pressed)
{
    // Fn + arrow is the arrow key; an arrow alone moves the pointer. An
    // arrow that went down as a key goes up as a key.
    static bool as_key[4];
    if (pressed) {
        as_key[which] = fn_held;
    }
    if (as_key[which]) {
        push_key(key, pressed);
        return;
    }
    if (pressed && !(arrow_down[0] || arrow_down[1] || arrow_down[2] || arrow_down[3])) {
        arrow_since = esp_timer_get_time();
        last_move   = arrow_since;
        // The first step at once: a tap can be over before move_pointer().
        push(FSP_MOVE, 0, which == 0 ? -2 : (which == 1 ? 2 : 0), which == 2 ? -2 : (which == 3 ? 2 : 0));
    }
    arrow_down[which] = pressed;
}

static uint32_t mod_of(uint32_t code)
{
    switch (code) {
        case BSP_INPUT_SCANCODE_LEFTSHIFT: return FSM_LSHIFT;
        case BSP_INPUT_SCANCODE_RIGHTSHIFT: return FSM_RSHIFT;
        case BSP_INPUT_SCANCODE_LEFTCTRL: return FSM_LCTRL;
        case BSP_INPUT_SCANCODE_ESCAPED_RCTRL: return FSM_RCTRL;
        case BSP_INPUT_SCANCODE_LEFTALT: return FSM_LALT;
        case BSP_INPUT_SCANCODE_ESCAPED_RALT: return FSM_RALT;
        default: return 0;
    }
}

// The letters and digits of a text field, from the scancodes: a USB keyboard
// sends no characters. 0 for other keys.
static uint8_t char_of(uint32_t code)
{
    if (code >= BSP_INPUT_SCANCODE_1 && code <= BSP_INPUT_SCANCODE_0) {
        const bool shift = (mods & (FSM_LSHIFT | FSM_RSHIFT)) != 0;
        return shift ? 0 : (uint8_t)"1234567890"[code - BSP_INPUT_SCANCODE_1];
    }
    for (size_t i = 0; i < sizeof(key_map) / sizeof(key_map[0]); i++) {
        if (key_map[i].pc == code && key_map[i].key >= FSK_A && key_map[i].key <= FSK_A + 25) {
            const bool shift = (mods & (FSM_LSHIFT | FSM_RSHIFT)) != 0;
            return (uint8_t)((shift ? 'A' : 'a') + key_map[i].key - FSK_A);
        }
    }
    return 0;
}

static void handle_scancode(uint32_t code)
{
    const bool pressed = (code & BSP_INPUT_SCANCODE_RELEASE_MODIFIER) == 0;
    code &= ~(uint32_t)BSP_INPUT_SCANCODE_RELEASE_MODIFIER;
    if (code == BSP_INPUT_SCANCODE_SPACE) {
        return;  // the space keys come as navigation events
    }
    if (code == BSP_INPUT_SCANCODE_FN) {
        fn_held = pressed;
        return;
    }
    const uint32_t mod = mod_of(code);
    if (mod != 0) {
        mods = pressed ? (mods | mod) : (mods & ~mod);
        push(FSP_MODS, mods, 0, 0);
        return;
    }
    switch (code) {
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_LEFT: handle_arrow(0, FSK_LEFT, pressed); return;
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_RIGHT: handle_arrow(1, FSK_RIGHT, pressed); return;
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_UP: handle_arrow(2, FSK_UP, pressed); return;
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_DOWN: handle_arrow(3, FSK_DOWN, pressed); return;
        default: break;
    }
    for (size_t i = 0; i < sizeof(fn_keys) / sizeof(fn_keys[0]); i++) {
        if (fn_keys[i].pc == code) {
            if (pressed) {
                fn_keys[i].sent = fn_held ? fn_keys[i].with_fn : fn_keys[i].plain;
            }
            push_key(fn_keys[i].sent, pressed);
            return;
        }
    }
    if (code == BSP_INPUT_SCANCODE_F) {
        static bool was_fps;
        if (pressed) {
            was_fps = fn_held;
            if (fn_held) {
                fsp_toggle_fps();
            }
        }
        if (was_fps) {
            return;
        }
    }
    if (text_wanted && pressed && !fn_held && !(mods & (FSM_LCTRL | FSM_RCTRL | FSM_LALT | FSM_RALT))) {
        const uint8_t c = char_of(code);
        if (c != 0) {
            push(FSP_TEXT, c, 0, 0);
        }
    }
    for (size_t i = 0; i < sizeof(key_map) / sizeof(key_map[0]); i++) {
        if (key_map[i].pc == code) {
            push_key(key_map[i].key, pressed);
            return;
        }
    }
}

static void handle_navigation(const bsp_input_event_args_navigation_t* nav)
{
    switch (nav->key) {
        case BSP_INPUT_NAVIGATION_KEY_SPACE_L: key_button(0, nav->state); break;
        case BSP_INPUT_NAVIGATION_KEY_SPACE_R: key_button(1, nav->state); break;
        case BSP_INPUT_NAVIGATION_KEY_SPACE_M:
            if (text_wanted && nav->state) {
                push(FSP_TEXT, ' ', 0, 0);
            } else {
                push_key(FSK_SPACE, nav->state);
            }
            break;
        case BSP_INPUT_NAVIGATION_KEY_VOLUME_UP:
        case BSP_INPUT_NAVIGATION_KEY_VOLUME_DOWN:
            if (nav->state) {
                tpk_audio_set_volume(tpk_audio_get_volume() + (nav->key == BSP_INPUT_NAVIGATION_KEY_VOLUME_UP ? 5 : -5));
            }
            break;
        default: break;
    }
}

// The character of a keyboard event. The game's names are plain ASCII, and a
// space comes from the middle space key only: the other two click. Letters
// and digits come from handle_scancode().
static void handle_text(const bsp_input_event_args_keyboard_t* key)
{
    const uint8_t c = (uint8_t)key->utf8[0];
    if (text_wanted && !fn_held && c > ' ' && c < 127 && key->utf8[1] == '\0' && !isalnum(c)) {
        push(FSP_TEXT, c, 0, 0);
    }
}

// The BSP's input queue has 32 places, and what does not fit is lost. A
// task takes the events from it at once into a queue with more room.
static QueueHandle_t bsp_queue, game_queue;
static TaskHandle_t  drain_handle;

static bool wanted(const bsp_input_event_t* event)
{
    switch (event->type) {
        case INPUT_EVENT_TYPE_SCANCODE: return true;
        case INPUT_EVENT_TYPE_ACTION: return true;
        case INPUT_EVENT_TYPE_KEYBOARD: return text_wanted;
        case INPUT_EVENT_TYPE_NAVIGATION:
            switch (event->args_navigation.key) {
                case BSP_INPUT_NAVIGATION_KEY_SPACE_L:
                case BSP_INPUT_NAVIGATION_KEY_SPACE_M:
                case BSP_INPUT_NAVIGATION_KEY_SPACE_R:
                case BSP_INPUT_NAVIGATION_KEY_VOLUME_UP:
                case BSP_INPUT_NAVIGATION_KEY_VOLUME_DOWN: return true;
                default: return false;
            }
        default: return false;
    }
}

static bool power_pressed(const bsp_input_event_t* event)
{
    return event->type == INPUT_EVENT_TYPE_ACTION && event->args_action.type == BSP_INPUT_ACTION_TYPE_POWER_BUTTON &&
           event->args_action.state;
}

static void drain_task(void* arg)
{
    (void)arg;
    bsp_input_event_t event;
    for (;;) {
        if (xQueueReceive(bsp_queue, &event, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        // Here and not in fsp_poll(): a game that loads or hangs does not
        // get there.
        if (power_pressed(&event)) {
            fs_tanmatsu_leave();
        } else if (wanted(&event)) {
            xQueueSend(game_queue, &event, 0);
        }
    }
}

void fs_input_start(void)
{
    if (game_queue != NULL) {
        return;
    }
    if (bsp_input_get_queue(&bsp_queue) != ESP_OK || bsp_queue == NULL) {
        return;
    }
    game_queue = xQueueCreate(256, sizeof(bsp_input_event_t));
    if (game_queue == NULL ||
        xTaskCreatePinnedToCore(drain_task, "fs-input", 3072, NULL, 6, &drain_handle, 1) != pdPASS) {
        ESP_LOGE("fs-input", "Could not start the input task");
    }
}

void fs_input_stop(void)
{
    if (drain_handle != NULL && drain_handle != xTaskGetCurrentTaskHandle()) {
        vTaskDelete(drain_handle);
        drain_handle = NULL;
    }
}

static void pump(void)
{
    tpk_crashlog_progress();
    fs_input_start();
    bsp_input_event_t event;
    while (game_queue != NULL && queue_count < QUEUE_SIZE - 4 && xQueueReceive(game_queue, &event, 0) == pdTRUE) {
        switch (event.type) {
            case INPUT_EVENT_TYPE_SCANCODE: handle_scancode(event.args_scancode.scancode); break;
            case INPUT_EVENT_TYPE_NAVIGATION: handle_navigation(&event.args_navigation); break;
            case INPUT_EVENT_TYPE_KEYBOARD: handle_text(&event.args_keyboard); break;
            default: break;
        }
    }
    if (queue_count < QUEUE_SIZE - 16) {
        poll_mouse();
    }
    move_pointer();
}

bool fs_input_poll(fsp_event_t* ev)
{
    if (queue_count == 0) {
        pump();
    }
    if (queue_count == 0) {
        return false;
    }
    *ev        = queue[queue_head];
    queue_head = (queue_head + 1) % QUEUE_SIZE;
    queue_count--;
    return true;
}
