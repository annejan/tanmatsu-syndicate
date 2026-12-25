// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// FreeSynd's System on fs_platform.h: the screen, the pointer and the keys.
// It behaves as engine/src/system/sdl/system_sdl.cpp of FreeSynd does.

#pragma once

#include "fs-engine/system/system.h"
#include "fs_platform.h"
#include "gfx_soft.h"

namespace fs_eng {

class SystemSoft final : public System {
public:
    SystemSoft() = default;
    ~SystemSoft() override;

    void initialize(bool fullscreen) override;
    void showError(const char *errorMsg) override;
    bool clearScreen() override;
    void updateScreen() override;
    bool resetRenderTarget() override;
    bool setViewport(int x, int y, int width, int height) override;
    bool resetViewport() override;
    void setNativeAspectRatio(bool native) override;
    int getGameHeight() const override { return height_; }
    int getGameWidth() const override { return width_; }

    bool pumpEvents(FS_Event &evtOut) override;
    void delay(uint32_t msec) override { fsp_delay_ms(msec); }
    uint32_t getTicks() override { return fsp_ticks_ms(); }

    void drawPoint(Point2D start, FSColor color) override;
    void drawVLine(Point2D start, int length, FSColor color) override;
    void drawHLine(Point2D start, int length, FSColor color) override;
    void drawDashedVLine(Point2D start, int length, int dashLength, int dashOffset, FSColor color) override;
    void drawDashedHLine(Point2D start, int length, int dashLength, int dashOffset, FSColor color) override;
    void drawLine(Point2D start, Point2D end, FSColor color) override;
    void drawRect(Point2D pos, int width, int height, FSColor color) override;
    void drawFillRect(Point2D pos, int width, int height, FSColor color) override;

    uint32_t getMousePos(Point2D &point) override;
    void hideCursor() override { cursorVisible_ = false; }
    void showCursor() override { cursorVisible_ = true; }
    void warpMouseToCenter() override { warpMouseTo(width_ / 2, height_ / 2); }
    void setRelativeMouseMode(bool enabled) override { relative_ = enabled; }
    void warpMouseTo(int gameX, int gameY) override;
    void getLastMouseRelDelta(float &xrel, float &yrel) const override;
    void useMenuCursor() override { setCursor(0, 0, 0); }
    void usePointerCursor() override { setCursor(24, 0, 0); }
    void usePointerYellowCursor() override { setCursor(24, 24, 0); }
    void useTargetCursor() override { setCursor(48, 0, 10); }
    void useTargetRedCursor() override { setCursor(72, 0, 10); }
    void usePickupCursor() override { setCursor(0, 24, 2); }

    int getKeyModState() override { return mods_; }
    bool isKeyModStatePressed(const int keyMod) override { return (mods_ & keyMod) != 0; }
    bool isKeyDown(FS_KeyCode key) const override;
    void startReceiveText() override { fsp_text_input(true); }
    void stopReceiveText() override { fsp_text_input(false); }

    std::unique_ptr<FSTexture> createTexture() override;
    FS_Lang getLanguageFromSystem() override { return ENGLISH; }

private:
    void setCursor(int x, int y, int hotspot);
    void drawCursor();
    void drawFps();
    void dashed(Point2D start, int length, int dashLength, int dashOffset, bool vertical, FSColor color);
    void nextPicture();

    Canvas canvas_;
    uint16_t *picture_ = nullptr;  // the one that is being drawn
    bool native_ = false;          // a mission: the panel's own pixels
    int width_ = kScreenWidth, height_ = kScreenHeight;

    bool cursorVisible_ = false;
    int cursorX_ = 0, cursorY_ = 0, cursorHotspot_ = 0;
    int mouseX_ = kScreenWidth / 2, mouseY_ = kScreenHeight / 2;
    uint32_t buttons_ = 0;  // as SDL's mask: bit 0 left, bit 1 middle, bit 2 right
    bool relative_ = false;
    bool warped_ = false;   // the engine has not had a motion event for it
    float relX_ = 0, relY_ = 0;
    int mods_ = KMD_NONE;
    bool keys_[128] {};

    uint32_t drawStart_ = 0;
    uint32_t fpsStart_ = 0;
    int fpsCount_ = 0, fps_ = 0;
};

}  // namespace fs_eng
