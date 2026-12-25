// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The badge below fs_platform.h, and FreeSynd's start and end. After
// tanmatsu-homm2's port/fh_tanmatsu.cpp.

#include "fs_tanmatsu.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include <sys/stat.h>

extern "C" {
#include "badge_hid_host.h"  // has no C++ guard
}
#include "bsp/device.h"
#include "bsp/power.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "tpk_audio.h"
#include "tpk_crashlog.h"
#include "tpk_display.h"
#include "tpk_profiler.h"
#include "tpk_sdlog.h"

#include "app.h"
#include "fs-engine/io/keys.h"
#include "fs_input.h"
#include "fs_keycodes.h"
#include "fs_platform.h"
#include "fs_script.h"
#include "usb_mouse.h"

static_assert(TPK_AUDIO_SAMPLE_RATE == FSP_AUDIO_RATE);
// fs_keycodes.h has the engine's numbers.
constexpr bool same(int ours, int theirs) {
    return ours == theirs;
}
static_assert(same(FSK_ESCAPE, fs_eng::kKeyCode_Escape) && same(FSK_BACKSPACE, fs_eng::kKeyCode_Backspace) &&
              same(FSK_SPACE, fs_eng::kKeyCode_Space) && same(FSK_RETURN, fs_eng::kKeyCode_Return));
static_assert(same(FSK_UP, fs_eng::kKeyCode_Up) && same(FSK_DOWN, fs_eng::kKeyCode_Down) &&
              same(FSK_RIGHT, fs_eng::kKeyCode_Right) && same(FSK_LEFT, fs_eng::kKeyCode_Left));
static_assert(same(FSK_INSERT, fs_eng::kKeyCode_Insert) && same(FSK_HOME, fs_eng::kKeyCode_Home) &&
              same(FSK_END, fs_eng::kKeyCode_End) && same(FSK_PAGEUP, fs_eng::kKeyCode_PageUp) &&
              same(FSK_PAGEDOWN, fs_eng::kKeyCode_PageDown) && same(FSK_DELETE, fs_eng::kKeyCode_Delete));
static_assert(same(FSK_F1, fs_eng::kKeyCode_F1) && same(FSK_F1 + 11, fs_eng::kKeyCode_F12) &&
              same(FSK_A, fs_eng::kKeyCode_A) && same(FSK_A + 25, fs_eng::kKeyCode_Z) && same(FSK_0, fs_eng::kKeyCode_0) &&
              same(FSK_0 + 4, fs_eng::kKeyCode_4) && same(FSK_PLUS, fs_eng::kKeyCode_Plus) &&
              same(FSK_MINUS, fs_eng::kKeyCode_Minus) && same(FSK_TAB, fs_eng::kKeyCode_Tab));
static_assert(same(FSM_LSHIFT, fs_eng::KMD_LSHIFT) && same(FSM_RSHIFT, fs_eng::KMD_RSHIFT) &&
              same(FSM_LCTRL, fs_eng::KMD_LCTRL) && same(FSM_RCTRL, fs_eng::KMD_RCTRL) && same(FSM_LALT, fs_eng::KMD_LALT) &&
              same(FSM_RALT, fs_eng::KMD_RALT));

namespace {

const char TAG[] = "freesynd";

// In PSRAM. GamePlayMinimapRenderer::initMinimapTexture() alone has an array
// of 256 KB on the stack, MissionManager::loadMission() one of 112 KB.
const uint32_t kGameStack = 512 * 1024;
const int kStartVolume = 60;             // of 100, in decibels
// How long the game gets to stop after the power button.
const uint32_t kLeaveTimeoutMs = 8000;

fs_fatal_fn showError;
TaskHandle_t gameHandle, leaveHandle;
std::atomic<bool> quitAsked {false};
char errorText[320];

uint16_t *pictures[2];
int pictureNumber;
bool displayReady;

#ifndef FS_RELEASE
FsScript script;
bool scripted;
std::deque<fsp_event_t> scriptEvents;
#endif

[[noreturn]] void quitToLauncher() {
    // The game that ends and the power button can both get here.
    static std::atomic_flag quitting = ATOMIC_FLAG_INIT;
    if (quitting.test_and_set()) {
        for (;;) {
            vTaskDelay(portMAX_DELAY);
        }
    }
    tpk_crashlog_pause(true);
    ESP_LOGI(TAG, "Quitting to the launcher");
#ifndef FS_RELEASE
    tpk_profiler_stop(FS_GAME_DIR "/freesynd-profile.bin");
#endif
    // Nothing may keep running that could hold the badge on a blank screen:
    // the sound, the last picture, USB.
    tpk_audio_stop();
    if (displayReady) {
        tpk_display_present_wait_ms(500);
    }
    fs_input_stop();
    if (badge_hid_deinit() == ESP_OK) {
        bsp_power_set_usb_host_boost_enabled(false);
    }
    tpk_sdlog_flush();
    tpk_sdlog_stop();
    bsp_device_restart_to_launcher();
    for (;;) {
        vTaskDelay(portMAX_DELAY);
    }
}

// An error that ends the game: on the screen, with lines that fit.
[[noreturn]] void fail(const char *text) {
    ESP_LOGE(TAG, "%s", text);
    strlcpy(errorText, text, sizeof(errorText));
    int column = 0, space = -1;
    for (int i = 0; errorText[i] != '\0'; i++) {
        if (errorText[i] == '\n') {
            column = 0;
            space = -1;
            continue;
        }
        if (errorText[i] == ' ') {
            space = i;
        }
        if (++column > 44 && space >= 0) {
            errorText[space] = '\n';
            column = i - space;
            space = -1;
        }
    }
    tpk_crashlog_pause(true);
    tpk_audio_stop();
    if (displayReady) {
        tpk_display_present_wait_ms(500);
    }
    fs_input_stop();
#ifndef FS_RELEASE
    if (scripted) {
        quitToLauncher();  // nobody is there to press a key
    }
#endif
    if (showError != nullptr) {
        showError(errorText);  // waits for a key and starts the launcher
    }
    quitToLauncher();
}

// A failed allocation is logged at once, at most 5 lines a second.
void allocFailed(size_t size, uint32_t caps, const char *function) {
    static int64_t windowUs;
    static int lines;
    const int64_t now = esp_timer_get_time();
    if (now - windowUs > 1000000) {
        windowUs = now;
        lines = 0;
    }
    if (++lines <= 5) {
        ESP_LOGW(TAG, "Allocation of %u bytes (caps 0x%x) failed in %s; internal %u free, PSRAM %u free",
                 (unsigned)size, (unsigned)caps, function ? function : "?",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    }
}

// FreeSynd's own files (data/lang and data/ref of the submodule), in the app.
#define EMBEDDED(name)                                             \
    extern const uint8_t name##_start[] asm("_binary_" #name "_start"); \
    extern const uint8_t name##_end[] asm("_binary_" #name "_end");
EMBEDDED(english_lng)
EMBEDDED(french_lng)
EMBEDDED(german_lng)
EMBEDDED(italian_lng)
EMBEDDED(research_dat)
EMBEDDED(weapons_dat)

const struct {
    const char *path;
    const uint8_t *start, *end;
} ownFiles[] = {
    {FS_FILES_DIR "/lang/english.lng", english_lng_start, english_lng_end},
    {FS_FILES_DIR "/lang/french.lng", french_lng_start, french_lng_end},
    {FS_FILES_DIR "/lang/german.lng", german_lng_start, german_lng_end},
    {FS_FILES_DIR "/lang/italian.lng", italian_lng_start, italian_lng_end},
    {FS_FILES_DIR "/ref/research.dat", research_dat_start, research_dat_end},
    {FS_FILES_DIR "/ref/weapons.dat", weapons_dat_start, weapons_dat_end},
};

bool sameFile(const char *path, const uint8_t *data, size_t size) {
    FILE *f = fopen(path, "rb");
    if (f == nullptr) {
        return false;
    }
    std::vector<uint8_t> have(size + 1);
    const size_t got = fread(have.data(), 1, have.size(), f);
    fclose(f);
    return got == size && memcmp(have.data(), data, size) == 0;
}

bool writeFile(const char *path, const void *data, size_t size) {
    FILE *f = fopen(path, "wb");
    if (f == nullptr) {
        return false;
    }
    // fclose() does not tell of a write that failed.
    bool ok = fwrite(data, 1, size, f) == size;
    ok = fflush(f) == 0 && ferror(f) == 0 && ok;
    fclose(f);
    return ok;
}

bool writeOwnFiles() {
    mkdir(FS_FILES_DIR, 0777);
    mkdir(FS_FILES_DIR "/lang", 0777);
    mkdir(FS_FILES_DIR "/ref", 0777);
    for (const auto &file : ownFiles) {
        const size_t size = file.end - file.start;
        if (!sameFile(file.path, file.start, size)) {
            if (!writeFile(file.path, file.start, size)) {
                ESP_LOGE(TAG, "Could not write %s", file.path);
                return false;
            }
            ESP_LOGI(TAG, "Wrote %s", file.path);
        }
    }
    static const char ini[] = "freesynd_data_dir = " FS_FILES_DIR "\n"
                              "data_dir = " FS_DATA_DIR_SD "\n"
                              "time_for_click = 80\n";
    const char *iniPath = FS_FILES_DIR "/freesynd.ini";
    if (!sameFile(iniPath, reinterpret_cast<const uint8_t *>(ini), sizeof(ini) - 1) &&
        !writeFile(iniPath, ini, sizeof(ini) - 1)) {
        return false;
    }
    // The settings of a first start. The player can change them. No check of
    // all files: it reads 14 MB before the first picture.
    struct stat st;
    const char *confPath = FS_GAME_DIR "/user.conf";
    if (stat(confPath, &st) != 0 || st.st_size == 0) {
        static const char conf[] = "fullscreen = true\n"
                                   "play_intro = true\n"
                                   "test_data = false\n"
                                   "language = 4\n"
                                   "save_data_dir = " FS_GAME_DIR "/save\n"
                                   "sound_volume = 100\n";
        return writeFile(confPath, conf, sizeof(conf) - 1);
    }
    return true;
}

void gameTask(void *) {
    ESP_LOGI(TAG, "Starting FreeSynd");
    tpk_sdlog_flush();
    if (!writeOwnFiles()) {
        fail("Could not write to the folder " FS_FOLDER " on the SD card. Is the card full or locked?");
    }

    pictures[0] = tpk_display_alloc_buffer(FSP_MAX_W, FSP_MAX_H);
    pictures[1] = tpk_display_alloc_buffer(FSP_MAX_W, FSP_MAX_H);
    if (pictures[0] == nullptr || pictures[1] == nullptr || tpk_display_init(FSP_MAX_W, FSP_MAX_H) != ESP_OK) {
        fail("Could not start the display.");
    }
    displayReady = true;

    srand(esp_random());
    std::vector<std::string> args {"freesynd", "-i", FS_FILES_DIR, "-u", FS_GAME_DIR};
#ifndef FS_RELEASE
    scripted = script.load(FS_GAME_DIR "/script.txt");
    if (scripted) {
        ESP_LOGW(TAG, "Input from " FS_GAME_DIR "/script.txt");
        args.insert(args.end(), script.args().begin(), script.args().end());
    }
#endif
    std::vector<char *> argv;
    for (std::string &a : args) {
        argv.push_back(a.data());
    }

    errorText[0] = '\0';
    int res = 1;
    try {
        // As main() in game/freesynd.cpp, which is not in this build.
        auto app = std::make_unique<App>();
        res = app->run(static_cast<int>(argv.size()), argv.data());
        if (errorText[0] == '\0') {
            app->destroy();
        }
    } catch (const std::exception &e) {
        fsp_error(e.what());
    } catch (...) {
        fsp_error("Unknown error");
    }
    ESP_LOGI(TAG, "The game ended (%d)", res);
    if (errorText[0] != '\0') {
        const std::string text = std::string("FreeSynd stopped:\n") + errorText;
        fail(text.c_str());
    }
    quitToLauncher();
}

#ifndef FS_RELEASE
// Every few seconds: the frame rate and where the time goes, free memory,
// the game's stack. Free sizes only: walking the heap for the largest block
// made the panel blink in tanmatsu-fallout.
void heartbeatTask(void *) {
    int64_t lastUs = esp_timer_get_time();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(4000));
        const int64_t now = esp_timer_get_time();
        const float secs = (float)(now - lastUs) / 1e6f;
        lastUs = now;
        fsp_stats_t s;
        fsp_take_stats(&s);
        const float frames = s.frames > 0 ? (float)s.frames : 1.0f;
        ESP_LOGI(TAG,
                 "alive: %.1f fps; draw %.1f ms (raster %.1f), wait %.1f ms a frame; %u tiles, %u sprites; music %.1f ms, "
                 "effects %.1f ms a second; internal %u, PSRAM %u free, stack %u left",
                 (float)s.frames / secs, (float)s.draw_us / 1000.0f / frames,
                 (float)s.raster_us / 1000.0f / frames, (float)s.wait_us / 1000.0f / frames,
                 (unsigned)((float)s.tiles / frames), (unsigned)((float)s.sprites / frames),
                 (float)s.music_us / 1000.0f / secs, (float)s.mix_us / 1000.0f / secs,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                 gameHandle ? (unsigned)uxTaskGetStackHighWaterMark(gameHandle) : 0u);
        tpk_sdlog_sync();
    }
}
#endif

// The power button. The game gets a quit request, saves its settings and
// ends. A game that loads or hangs does not: a second press, or some
// seconds, and this task ends it.
void leaveTask(void *) {
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kLeaveTimeoutMs));
    ESP_LOGW(TAG, "The game did not stop by itself");
    quitToLauncher();
}

}  // namespace

extern "C" {

void fs_tanmatsu_leave(void) {
    if (leaveHandle != nullptr) {
        xTaskNotifyGive(leaveHandle);
        return;
    }
    ESP_LOGI(TAG, "Power button: leaving");
    quitAsked = true;
    // 8 KB: the quit flushes files and stops USB on this stack.
    if (xTaskCreatePinnedToCore(leaveTask, "fs-leave", 8192, nullptr, 7, &leaveHandle, 1) != pdPASS) {
        leaveHandle = nullptr;
    }
}

void fs_tanmatsu_start(fs_fatal_fn fatal) {
    showError = fatal;
#if CONFIG_PM_ENABLE
    // The sdkconfig turns on frequency scaling. The game wants full speed.
    static esp_pm_lock_handle_t pmLock;
    if (esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "freesynd", &pmLock) == ESP_OK) {
        esp_pm_lock_acquire(pmLock);
    }
#endif
    heap_caps_register_failed_alloc_callback(allocFailed);
    usb_mouse_start();

    if (xTaskCreatePinnedToCoreWithCaps(gameTask, "fs-game", kGameStack, nullptr, 5, &gameHandle, 0,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        fail("Not enough memory to start the game.");
    }
#ifndef FS_RELEASE
    xTaskCreatePinnedToCore(heartbeatTask, "fs-heartbeat", 6144, nullptr, 2, nullptr, 1);
    // The last minute before the quit, for port-kit/tools/profile_report.py.
    tpk_profiler_start(gameHandle, 0);
#endif
    tpk_crashlog_watch();
}

// fs_platform.h

uint16_t *fsp_picture(void) {
    uint16_t *p = pictures[pictureNumber];
    while (tpk_display_picture_busy(p)) {
        vTaskDelay(1);
    }
    return p;
}

void fsp_present(const uint16_t *picture, int w, int h, float aspect) {
    // Not before the panel has the picture before this one: a picture that
    // replaces another in the queue was drawn for nothing.
    const uint16_t *before = pictures[pictureNumber ^ 1];
    while (tpk_display_picture_busy(before)) {
        vTaskDelay(1);
    }
    tpk_display_set_pixel_aspect(aspect);
    tpk_display_present_async_sized(picture, w, h, w);
    pictureNumber ^= 1;
#ifndef FS_RELEASE
    if (scripted && script.run(fsp_ticks_ms(), picture, w, h, FS_GAME_DIR, scriptEvents)) {
        ESP_LOGI(TAG, "script: the end");
        quitToLauncher();
    }
#endif
}

uint32_t fsp_ticks_ms(void) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

uint32_t fsp_micros(void) {
    return (uint32_t)esp_timer_get_time();
}

void fsp_delay_ms(uint32_t ms) {
    vTaskDelay(pdMS_TO_TICKS(ms));
}

bool fsp_poll(fsp_event_t *ev) {
    if (quitAsked.exchange(false)) {
        *ev = {FSP_QUIT, 0, 0, 0};
        return true;
    }
#ifndef FS_RELEASE
    if (!scriptEvents.empty()) {
        *ev = scriptEvents.front();
        scriptEvents.pop_front();
        return true;
    }
#endif
    return fs_input_poll(ev);
}

// The second core's half of fsp_parallel(). Its priority is under those of
// the sound and the panel.
static struct {
    void (*work)(void *, int, int);
    void *arg;
    int count;
    std::atomic<int> next;
    SemaphoreHandle_t start, done;
} job;

static void drainJob(int worker) {
    for (int i; (i = job.next.fetch_add(1)) < job.count;) {
        job.work(job.arg, i, worker);
    }
}

static void helperTask(void *) {
    for (;;) {
        xSemaphoreTake(job.start, portMAX_DELAY);
        drainJob(1);
        xSemaphoreGive(job.done);
    }
}

void fsp_parallel(void (*work)(void *arg, int i, int worker), void *arg, int count) {
    static bool ready, helped;
    if (!ready) {
        ready = true;
        job.start = xSemaphoreCreateBinary();
        job.done = xSemaphoreCreateBinary();
        helped = job.start != nullptr && job.done != nullptr &&
                 xTaskCreatePinnedToCore(helperTask, "fs-draw", 4096, nullptr, 4, nullptr, 1) == pdPASS;
    }
    job.work = work;
    job.arg = arg;
    job.count = count;
    job.next = 0;
    if (helped) {
        xSemaphoreGive(job.start);
    }
    drainJob(0);
    if (helped) {
        xSemaphoreTake(job.done, portMAX_DELAY);
    }
}

bool fsp_audio_start(fsp_audio_fill_t fill) {
    tpk_audio_set_volume(kStartVolume);
    return tpk_audio_start(fill) == ESP_OK;
}

void fsp_audio_stop(void) {
    tpk_audio_stop();
}

void *fsp_alloc_fast(uint32_t bytes) {
    return heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

void fsp_free_fast(void *p) {
    heap_caps_free(p);
}

void fsp_error(const char *text) {
    ESP_LOGE(TAG, "%s", text);
    strlcpy(errorText, text, sizeof(errorText));
}

// The engine prints a line in pieces (utils/include/fs-utils/log/log.h).
int fsp_printf(const char *format, ...) {
    static char line[240];
    static size_t used;
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(line + used, sizeof(line) - used, format, args);
    va_end(args);
    if (n > 0) {
        used = std::min(used + (size_t)n, sizeof(line) - 1);
    }
    if (used > 0 && (line[used - 1] == '\n' || used == sizeof(line) - 1)) {
        while (used > 0 && line[used - 1] == '\n') {
            line[--used] = '\0';
        }
        if (used > 0) {
            ESP_LOGI("engine", "%s", line);
        }
        used = 0;
    }
    return n;
}

// exit() from anywhere in the engine goes back to the launcher.
void __wrap_exit(int status) {
    ESP_LOGI(TAG, "exit(%d)", status);
    quitToLauncher();
}

}  // extern "C"
