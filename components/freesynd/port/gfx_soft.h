// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The drawing of the FreeSynd port: 8-bit textures through a table of 256
// colours into RGB565 pictures. In place of SDL's renderer in
// engine/src/system/sdl of FreeSynd.

#pragma once

#include <cstdint>
#include <memory>

#include "fs-engine/enginecommon.h"
#include "fs-engine/gfx/fstexture.h"
#include "fs-utils/common.h"

namespace fs_eng {

//! A picture to draw into.
struct Surface565 {
    uint16_t *pixels = nullptr;
    int width = 0;
    int height = 0;
};

//! Where the drawing goes, and the part of it that may be drawn on.
class Canvas {
public:
    void setTarget(const Surface565 &target);
    const Surface565 &target() const { return target_; }

    //! Coordinates are relative to the viewport, and clipped to it.
    void setViewport(int x, int y, int width, int height);
    void resetViewport();

    void clear();
    void fillRect(int x, int y, int width, int height, FSColor color);
    void line(int x0, int y0, int x1, int y1, FSColor color);

    int originX = 0, originY = 0;
    int clipX0 = 0, clipY0 = 0, clipX1 = 0, clipY1 = 0;  // in the target; X1 and Y1 are outside

    uint32_t tileCount = 0, spriteCount = 0;  // for the statistics

private:
    Surface565 target_;
};

inline uint16_t toRgb565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

class SoftTexture final : public FSTexture {
public:
    explicit SoftTexture(Canvas &canvas) : canvas_(canvas) {}
    ~SoftTexture() override;

    bool createStreamingTexture(int width, int height) override;
    bool updateStreamingTexture(const uint8_t *pixels, const Palette &colorPalette) override;
    void createRenderTargetTexture(int width, int height) override;
    bool setAsRenderTarget() override;
    bool create8bitsSurfaceFromData(const uint8_t *srcPixels, int width, int height, uint8_t colorKey) override;
    bool loadTextureFromSurface() override;
    void render(Point2D src, Point2D dst, int width, int height) override;
    void renderStretch(Point2D src, Point2D dst, int width, int height, int ratio) override;
    void renderExtended(Point2D src, Point2D dst, int width, int height, int ratio, bool flipped) override;
    void renderFullTextureStrech(int width, int height) override;
    bool getColorFromPalette(const int index, FSColor &color) override;
    bool setPalette(const Palette &palette) override;
    void setColorInPalette(int index, FSColor color) override;
    void setColorModulation(FSColor color) override;

private:
    void release();
    void makeTable();
    void blit(Point2D src, Point2D dst, int width, int height, int ratio, bool flipped);

    Canvas &canvas_;
    int width_ = 0, height_ = 0;
    uint8_t *indexed_ = nullptr;    // 8-bit pixels, or
    uint16_t *picture_ = nullptr;   // a render target
    bool keyed_ = false;
    uint8_t key_ = 255;
    bool loaded_ = false;           // the palette was put into the texture
    Palette palette_ {};            // as set, for the next loadTextureFromSurface()
    Palette loadedPalette_ {};      // what the texture shows
    FSColor modulation_ {255, 255, 255, 255};
    uint16_t table_[256] {};
};

}  // namespace fs_eng
