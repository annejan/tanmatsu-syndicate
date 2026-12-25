// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// See gfx_soft.h.

#include "gfx_soft.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace fs_eng {

void Canvas::setTarget(const Surface565 &target) {
    target_ = target;
    resetViewport();
}

void Canvas::setViewport(int x, int y, int width, int height) {
    originX = x;
    originY = y;
    clipX0 = std::clamp(x, 0, target_.width);
    clipY0 = std::clamp(y, 0, target_.height);
    clipX1 = std::clamp(x + width, clipX0, target_.width);
    clipY1 = std::clamp(y + height, clipY0, target_.height);
}

void Canvas::resetViewport() {
    setViewport(0, 0, target_.width, target_.height);
}

void Canvas::clear() {
    if (target_.pixels != nullptr) {
        memset(target_.pixels, 0, static_cast<size_t>(target_.width) * target_.height * sizeof(uint16_t));
    }
}

void Canvas::fillRect(int x, int y, int width, int height, FSColor color) {
    const int x0 = std::max(x + originX, clipX0), x1 = std::min(x + originX + width, clipX1);
    const int y0 = std::max(y + originY, clipY0), y1 = std::min(y + originY + height, clipY1);
    if (x0 >= x1) {
        return;
    }
    // The palettes of the game have no meaningful alpha: always opaque.
    const uint16_t c = toRgb565(color.r, color.g, color.b);
    for (int row = y0; row < y1; row++) {
        uint16_t *p = target_.pixels + static_cast<size_t>(row) * target_.width;
        std::fill(p + x0, p + x1, c);
    }
}

// Both ends are drawn, as SDL_RenderLine() does.
void Canvas::line(int x0, int y0, int x1, int y1, FSColor color) {
    if (y0 == y1) {
        fillRect(std::min(x0, x1), y0, std::abs(x1 - x0) + 1, 1, color);
        return;
    }
    if (x0 == x1) {
        fillRect(x0, std::min(y0, y1), 1, std::abs(y1 - y0) + 1, color);
        return;
    }
    const int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    const int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        fillRect(x0, y0, 1, 1, color);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

SoftTexture::~SoftTexture() {
    release();
}

void SoftTexture::release() {
    free(indexed_);
    free(picture_);
    indexed_ = nullptr;
    picture_ = nullptr;
    loaded_ = false;
    width_ = height_ = 0;
}

void SoftTexture::makeTable() {
    const unsigned r = modulation_.r, g = modulation_.g, b = modulation_.b;
    for (int i = 0; i < kPaletteMaxColor; i++) {
        const FSColor &c = loadedPalette_[i];
        table_[i] = toRgb565(static_cast<uint8_t>(c.r * r / 255), static_cast<uint8_t>(c.g * g / 255),
                             static_cast<uint8_t>(c.b * b / 255));
    }
}

bool SoftTexture::createStreamingTexture(int width, int height) {
    release();
    indexed_ = static_cast<uint8_t *>(calloc(1, static_cast<size_t>(width) * height));
    if (indexed_ == nullptr) {
        return false;
    }
    width_ = width;
    height_ = height;
    keyed_ = false;
    loaded_ = true;
    return true;
}

bool SoftTexture::updateStreamingTexture(const uint8_t *pixels, const Palette &colorPalette) {
    if (indexed_ == nullptr) {
        return false;
    }
    memcpy(indexed_, pixels, static_cast<size_t>(width_) * height_);
    loadedPalette_ = colorPalette;
    makeTable();
    return true;
}

void SoftTexture::createRenderTargetTexture(int width, int height) {
    release();
    picture_ = static_cast<uint16_t *>(calloc(static_cast<size_t>(width) * height, sizeof(uint16_t)));
    if (picture_ == nullptr) {
        throw InitializationFailedException("Not enough memory for the menu background");
    }
    width_ = width;
    height_ = height;
    loaded_ = true;
}

bool SoftTexture::setAsRenderTarget() {
    if (picture_ == nullptr) {
        return false;
    }
    canvas_.setTarget({picture_, width_, height_});
    return true;
}

bool SoftTexture::create8bitsSurfaceFromData(const uint8_t *srcPixels, int width, int height, uint8_t colorKey) {
    release();
    const size_t bytes = static_cast<size_t>(width) * height;
    // Aligned and with a whole word at the end: blit() reads words.
    indexed_ = static_cast<uint8_t *>(malloc((bytes + 7) & ~static_cast<size_t>(3)));
    if (indexed_ == nullptr) {
        return false;
    }
    memcpy(indexed_, srcPixels, bytes);
    width_ = width;
    height_ = height;
    keyed_ = true;
    key_ = colorKey;
    return true;
}

bool SoftTexture::loadTextureFromSurface() {
    if (indexed_ == nullptr) {
        return false;
    }
    loadedPalette_ = palette_;
    loaded_ = true;
    makeTable();
    return true;
}

bool SoftTexture::setPalette(const Palette &palette) {
    if (indexed_ == nullptr) {
        return false;
    }
    palette_ = palette;
    return true;
}

void SoftTexture::setColorInPalette(int index, FSColor color) {
    if (index >= 0 && index < kPaletteMaxColor) {
        palette_[index] = color;
    }
}

bool SoftTexture::getColorFromPalette(const int index, FSColor &color) {
    if (indexed_ == nullptr || index < 0 || index >= kPaletteMaxColor) {
        return false;
    }
    color = palette_[index];
    return true;
}

void SoftTexture::setColorModulation(FSColor color) {
    if (color.r != modulation_.r || color.g != modulation_.g || color.b != modulation_.b) {
        modulation_ = color;
        makeTable();
    }
}

void SoftTexture::render(Point2D src, Point2D dst, int width, int height) {
    blit(src, dst, width, height, 1, false);
}

void SoftTexture::renderStretch(Point2D src, Point2D dst, int width, int height, int ratio) {
    blit(src, dst, width, height, ratio, false);
}

void SoftTexture::renderExtended(Point2D src, Point2D dst, int width, int height, int ratio, bool flipped) {
    blit(src, dst, width, height, ratio, flipped);
}

void SoftTexture::renderFullTextureStrech(int width, int height) {
    // The engine uses it for the menu background, at the texture's own size.
    if (width == width_ && height == height_) {
        blit({0, 0}, {0, 0}, width_, height_, 1, false);
    } else if (width_ > 0) {
        blit({0, 0}, {0, 0}, width_, height_, std::max(1, width / width_), false);
    }
}

namespace {

// One line, as large as the texture. `key` is 255 in all of the engine's
// textures, which lets it look at four pixels at a time: most of a tile is
// either solid or empty.
inline void lineKeyed(uint16_t *out, const uint8_t *in, int count, const uint16_t *table) {
    while (count > 0 && (reinterpret_cast<uintptr_t>(in) & 3) != 0) {
        if (*in != 255) {
            *out = table[*in];
        }
        in++;
        out++;
        count--;
    }
    while (count >= 4) {
        const uint32_t four = *reinterpret_cast<const uint32_t *>(in);
        const uint32_t inverse = ~four;
        if (inverse != 0) {
            if (((inverse - 0x01010101u) & four & 0x80808080u) == 0) {  // no byte is 255
                out[0] = table[four & 0xFF];
                out[1] = table[(four >> 8) & 0xFF];
                out[2] = table[(four >> 16) & 0xFF];
                out[3] = table[four >> 24];
            } else {
                for (int i = 0; i < 4; i++) {
                    if (in[i] != 255) {
                        out[i] = table[in[i]];
                    }
                }
            }
        }
        in += 4;
        out += 4;
        count -= 4;
    }
    while (count > 0) {
        if (*in != 255) {
            *out = table[*in];
        }
        in++;
        out++;
        count--;
    }
}

}  // namespace

void SoftTexture::blit(Point2D src, Point2D dst, int width, int height, int ratio, bool flipped) {
    const Surface565 &target = canvas_.target();
    if (!loaded_ || target.pixels == nullptr || ratio < 1) {
        return;
    }
    // Only what the texture has.
    if (src.x < 0 || src.y < 0) {
        const int cutX = std::max(0, -src.x), cutY = std::max(0, -src.y);
        src.x += cutX;
        src.y += cutY;
        dst.x += flipped ? 0 : cutX * ratio;
        dst.y += cutY * ratio;
        width -= cutX;
        height -= cutY;
    }
    if (src.x + width > width_) {
        const int cut = src.x + width - width_;
        dst.x += flipped ? cut * ratio : 0;
        width -= cut;
    }
    height = std::min(height, height_ - src.y);
    if (width <= 0 || height <= 0) {
        return;
    }

    // The part of the destination that may be drawn.
    const int left = dst.x + canvas_.originX, top = dst.y + canvas_.originY;
    const int x0 = std::max(left, canvas_.clipX0), x1 = std::min(left + width * ratio, canvas_.clipX1);
    const int y0 = std::max(top, canvas_.clipY0), y1 = std::min(top + height * ratio, canvas_.clipY1);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    if (width == 64 && height == 48) {
        canvas_.tileCount++;
    } else {
        canvas_.spriteCount++;
    }

    if (picture_ != nullptr) {
        // A render target: as large as it is, or by whole factors.
        for (int y = y0; y < y1; y++) {
            const uint16_t *in = picture_ + static_cast<size_t>(src.y + (y - top) / ratio) * width_ + src.x;
            uint16_t *out = target.pixels + static_cast<size_t>(y) * target.width;
            if (ratio == 1) {
                memcpy(out + x0, in + (x0 - left), static_cast<size_t>(x1 - x0) * sizeof(uint16_t));
            } else {
                for (int x = x0; x < x1; x++) {
                    out[x] = in[(x - left) / ratio];
                }
            }
        }
        return;
    }

    const uint16_t *table = table_;
    if (ratio == 1 && !flipped && keyed_ && key_ == 255) {
        const uint8_t *in = indexed_ + static_cast<size_t>(src.y + (y0 - top)) * width_ + src.x + (x0 - left);
        uint16_t *out = target.pixels + static_cast<size_t>(y0) * target.width + x0;
        for (int y = y0; y < y1; y++) {
            lineKeyed(out, in, x1 - x0, table);
            in += width_;
            out += target.width;
        }
        return;
    }

    for (int y = y0; y < y1; y++) {
        const uint8_t *in = indexed_ + static_cast<size_t>(src.y + (y - top) / ratio) * width_ + src.x;
        uint16_t *out = target.pixels + static_cast<size_t>(y) * target.width;
        int column = (x0 - left) / ratio;
        int rest = ratio - (x0 - left) % ratio;  // how often this column comes again
        const int step = flipped ? -1 : 1;
        const uint8_t *p = in + (flipped ? width - 1 - column : column);
        for (int x = x0; x < x1; x++) {
            const uint8_t index = *p;
            if (!keyed_ || index != key_) {
                out[x] = table[index];
            }
            if (--rest == 0) {
                rest = ratio;
                p += step;
            }
        }
    }
}

}  // namespace fs_eng
