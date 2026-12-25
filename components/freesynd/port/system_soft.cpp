// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// See system_soft.h.

#include "system_soft.h"

#include <algorithm>
#include <cstring>

#include "audio_soft.h"
#include "fs_cursors.h"  // generated from data/cursors/cursors.png (tools/gen_cursors.py)

namespace {
fsp_stats_t stats;
bool showFps;
}  // namespace

extern "C" void fsp_take_stats(fsp_stats_t *out) {
    *out = stats;
    memset(&stats, 0, sizeof(stats));
    fs_eng::AudioSoft::takeStats(out->mix_us, out->music_us);
}

extern "C" void fsp_toggle_fps(void) {
    showFps = !showFps;
}

namespace fs_eng {

std::unique_ptr<System> System::createSystem() {
    return std::make_unique<SystemSoft>();
}

SystemSoft::~SystemSoft() {
    if (audio_) {
        audio_->quit();
    }
}

void SystemSoft::initialize([[maybe_unused]] bool fullscreen) {
    nextPicture();
    if (picture_ == nullptr) {
        throw InitializationFailedException("Not enough memory for the screen");
    }
    canvas_.clear();
    useMenuCursor();

    audio_ = std::make_unique<AudioSoft>();
    if (!audio_->init()) {
        fsp_printf("ERROR: no sound\n");
    }
}

void SystemSoft::showError(const char *errorMsg) {
    fsp_error(errorMsg);
}

void SystemSoft::nextPicture() {
    const uint32_t start = fsp_micros();
    picture_ = fsp_picture();
    drawStart_ = fsp_micros();
    stats.wait_us += drawStart_ - start;
    canvas_.setTarget({picture_, width_, height_});
}

bool SystemSoft::clearScreen() {
    canvas_.clear();
    return true;
}

void SystemSoft::updateScreen() {
    const uint32_t now = fsp_ticks_ms();
    fpsCount_++;
    if (now - fpsStart_ >= 1000) {
        fps_ = fpsCount_ * 1000 / static_cast<int>(now - fpsStart_);
        fpsCount_ = 0;
        fpsStart_ = now;
    }
    if (showFps) {
        drawFps();
    }
    canvas_.flush();
    if (cursorVisible_) {
        drawCursor();
    }
    stats.frames++;
    stats.draw_us += fsp_micros() - drawStart_;
    stats.tiles += canvas_.tileCount;
    stats.sprites += canvas_.spriteCount;
    stats.raster_us += canvas_.rasterUs;
    canvas_.tileCount = canvas_.spriteCount = canvas_.rasterUs = 0;

    // The menus are 320x200 pictures, doubled, which a monitor of 4:3 showed
    // with pixels that are higher than wide. FreeSynd shows a mission with
    // square pixels, and more of the map.
    fsp_present(picture_, width_, height_, native_ ? 1.0f : 1.2f);
    nextPicture();
}

bool SystemSoft::resetRenderTarget() {
    canvas_.setTarget({picture_, width_, height_});
    return true;
}

bool SystemSoft::setViewport(int x, int y, int width, int height) {
    canvas_.setViewport(x, y, width, height);
    return true;
}

bool SystemSoft::resetViewport() {
    canvas_.resetViewport();
    return true;
}

void SystemSoft::setNativeAspectRatio(bool native) {
    if (native == native_) {
        return;
    }
    native_ = native;
    // The pointer stays where it is on the panel: a menu is 640x480 panel
    // pixels, in the middle.
    const int border = (FSP_MAX_W - kScreenWidth) / 2;
    if (native) {
        width_ = FSP_MAX_W;
        height_ = FSP_MAX_H;
        mouseX_ += border;
        mouseY_ = mouseY_ * FSP_MAX_H / kScreenHeight;
    } else {
        width_ = kScreenWidth;
        height_ = kScreenHeight;
        mouseX_ -= border;
        mouseY_ = mouseY_ * kScreenHeight / FSP_MAX_H;
    }
    mouseX_ = std::clamp(mouseX_, 0, width_ - 1);
    mouseY_ = std::clamp(mouseY_, 0, height_ - 1);
    if (picture_ != nullptr) {
        canvas_.setTarget({picture_, width_, height_});
        canvas_.clear();
    }
}

bool SystemSoft::pumpEvents(FS_Event &evtOut) {
    evtOut.type = EVT_NONE;
    if (warped_ && !relative_) {
        // SDL reports a warp as a motion, and the engine's map panning
        // needs it to know where the pointer is.
        warped_ = false;
        relX_ = relY_ = 0;
        evtOut.motion.type = EVT_MSE_MOTION;
        evtOut.motion.state = buttons_;
        evtOut.motion.keyMods = mods_;
        evtOut.motion.x = mouseX_;
        evtOut.motion.y = mouseY_;
        return true;
    }
    fsp_event_t in;
    // Goes on past what the engine does not get: false means "no more".
    while (evtOut.type == EVT_NONE && fsp_poll(&in)) {
        switch (in.type) {
        case FSP_QUIT:
            evtOut.quit.type = EVT_QUIT;
            break;
        case FSP_MODS: {
            const bool ctrlUp = (mods_ & KMD_CTRL) != 0 && (in.code & KMD_CTRL) == 0;
            mods_ = static_cast<int>(in.code);
            if (ctrlUp) {
                evtOut.key.type = EVT_KEY_UP;
                evtOut.key.key.keyCode = kKeyCode_Ctrl;
                evtOut.key.key.codePoint = 0;
                evtOut.key.keyMods = mods_;
            }
            break;
        }
        case FSP_TEXT:
            evtOut.key.type = EVT_KEY_DOWN;
            evtOut.key.key.keyCode = kKeyCode_Text;
            evtOut.key.key.codePoint = in.code;
            evtOut.key.keyMods = mods_;
            break;
        case FSP_KEY_DOWN:
        case FSP_KEY_UP:
            if (in.code < sizeof(keys_)) {
                keys_[in.code] = in.type == FSP_KEY_DOWN;
            }
            evtOut.key.type = in.type == FSP_KEY_DOWN ? EVT_KEY_DOWN : EVT_KEY_UP;
            evtOut.key.key.keyCode = static_cast<FS_KeyCode>(in.code);
            evtOut.key.key.codePoint = 0;
            evtOut.key.keyMods = mods_;
            break;
        case FSP_MOVE:
            evtOut.motion.type = EVT_MSE_MOTION;
            evtOut.motion.state = buttons_;
            evtOut.motion.keyMods = mods_;
            if (relative_) {
                // The pointer stands still, and the engine reads how far the
                // mouse went (getLastMouseRelDelta()).
                relX_ = static_cast<float>(in.dx);
                relY_ = static_cast<float>(in.dy);
                evtOut.motion.x = width_ / 2 + in.dx;
                evtOut.motion.y = height_ / 2 + in.dy;
            } else {
                relX_ = relY_ = 0;
                mouseX_ = std::clamp(mouseX_ + in.dx, 0, width_ - 1);
                mouseY_ = std::clamp(mouseY_ + in.dy, 0, height_ - 1);
                evtOut.motion.x = mouseX_;
                evtOut.motion.y = mouseY_;
            }
            break;
        case FSP_BUTTON_DOWN:
        case FSP_BUTTON_UP: {
            const uint32_t mask = 1u << (in.code - 1);
            buttons_ = in.type == FSP_BUTTON_DOWN ? (buttons_ | mask) : (buttons_ & ~mask);
            evtOut.button.type = in.type == FSP_BUTTON_DOWN ? EVT_MSE_DOWN : EVT_MSE_UP;
            evtOut.button.button = static_cast<uint8_t>(in.code);
            evtOut.button.x = mouseX_;
            evtOut.button.y = mouseY_;
            evtOut.button.keyMods = mods_;
            break;
        }
        default:
            break;
        }
    }
    return evtOut.type != EVT_NONE;
}

bool SystemSoft::isKeyDown(FS_KeyCode key) const {
    return static_cast<size_t>(key) < sizeof(keys_) && keys_[key];
}

uint32_t SystemSoft::getMousePos(Point2D &point) {
    point = {mouseX_, mouseY_};
    return buttons_;
}

void SystemSoft::warpMouseTo(int gameX, int gameY) {
    mouseX_ = std::clamp(gameX, 0, width_ - 1);
    mouseY_ = std::clamp(gameY, 0, height_ - 1);
    warped_ = true;
}

void SystemSoft::getLastMouseRelDelta(float &xrel, float &yrel) const {
    xrel = relX_;
    yrel = relY_;
}

std::unique_ptr<FSTexture> SystemSoft::createTexture() {
    return std::make_unique<SoftTexture>(canvas_);
}

// The drawing primitives. A line has both its ends, as in SDL.

void SystemSoft::drawPoint(Point2D start, FSColor color) {
    canvas_.fillRect(start.x, start.y, 1, 1, color);
}

void SystemSoft::drawVLine(Point2D start, int length, FSColor color) {
    canvas_.line(start.x, start.y, start.x, start.y + length, color);
}

void SystemSoft::drawHLine(Point2D start, int length, FSColor color) {
    canvas_.line(start.x, start.y, start.x + length, start.y, color);
}

void SystemSoft::drawLine(Point2D start, Point2D end, FSColor color) {
    canvas_.line(start.x, start.y, end.x, end.y, color);
}

void SystemSoft::drawRect(Point2D pos, int width, int height, FSColor color) {
    if (width <= 0 || height <= 0) {
        return;
    }
    canvas_.fillRect(pos.x, pos.y, width, 1, color);
    canvas_.fillRect(pos.x, pos.y + height - 1, width, 1, color);
    canvas_.fillRect(pos.x, pos.y, 1, height, color);
    canvas_.fillRect(pos.x + width - 1, pos.y, 1, height, color);
}

void SystemSoft::drawFillRect(Point2D pos, int width, int height, FSColor color) {
    canvas_.fillRect(pos.x, pos.y, width, height, color);
}

void SystemSoft::drawDashedVLine(Point2D start, int length, int dashLength, int dashOffset, FSColor color) {
    dashed(start, length, dashLength, dashOffset, true, color);
}

void SystemSoft::drawDashedHLine(Point2D start, int length, int dashLength, int dashOffset, FSColor color) {
    dashed(start, length, dashLength, dashOffset, false, color);
}

// The segments of drawDashedVLine() and drawDashedHLine() in FreeSynd's
// system_sdl.cpp, which differ only in the direction.
void SystemSoft::dashed(Point2D start, int length, int dashLength, int dashOffset, bool vertical, FSColor color) {
    if (dashLength <= 0) {
        return;
    }
    auto segment = [&](int from, int to) {
        if (vertical) {
            canvas_.line(start.x, start.y + from, start.x, start.y + to, color);
        } else {
            canvas_.line(start.x + from, start.y, start.x + to, start.y, color);
        }
    };
    dashOffset %= 2 * dashLength;
    int from = 0, to = 0;
    if (dashOffset <= dashLength) {
        to = dashOffset;
    } else {
        from = dashOffset - dashLength;
        to = from + dashLength;
    }
    segment(from, to);
    int done = dashOffset;
    for (int i = 0; done < length && i < 100; i++) {
        if (to + dashLength > length) {
            break;
        }
        from = to + dashLength;
        to = std::min(from + dashLength, length);
        segment(from, to);
        done += dashLength + (to - from);
    }
}

// The cursor, straight into the picture: after Canvas::flush().

void SystemSoft::setCursor(int x, int y, int hotspot) {
    cursorX_ = x;
    cursorY_ = y;
    cursorHotspot_ = hotspot;
}

void SystemSoft::drawCursor() {
    const Surface565 &target = canvas_.target();
    const int left = mouseX_ - cursorHotspot_, top = mouseY_ - cursorHotspot_;
    for (int y = 0; y < FS_CURSOR_SIZE; y++) {
        const int py = top + y;
        if (py < 0 || py >= target.height) {
            continue;
        }
        const int row = (cursorY_ + y) * FS_CURSORS_W + cursorX_;
        for (int x = 0; x < FS_CURSOR_SIZE; x++) {
            const int px = left + x;
            if (px >= 0 && px < target.width && (fs_cursor_mask[(row + x) >> 3] >> ((row + x) & 7)) & 1) {
                target.pixels[static_cast<size_t>(py) * target.width + px] = fs_cursor_pixels[row + x];
            }
        }
    }
}

// The frame rate in the top right corner, on Fn+F: digits of 3x5, enlarged.
void SystemSoft::drawFps() {
    static const uint16_t digits[10] = {0x7B6F, 0x4924, 0x73E7, 0x79E7, 0x49ED, 0x79CF, 0x7BCF, 0x4927, 0x7BEF, 0x79EF};
    const int scale = 3;
    int x = width_ - 3 * scale - 6;
    const FSColor black {0, 0, 0, 255}, yellow {255, 220, 60, 255};
    canvas_.fillRect(width_ - 8 * scale - 12, 2, 8 * scale + 10, 5 * scale + 8, black);
    for (int value = std::min(fps_, 99), i = 0; i < 2; i++, value /= 10, x -= 4 * scale) {
        for (int bit = 0; bit < 15; bit++) {
            if ((digits[value % 10] >> bit) & 1) {
                canvas_.fillRect(x + (bit % 3) * scale, 6 + (bit / 3) * scale, scale, scale, yellow);
            }
        }
    }
}

}  // namespace fs_eng
