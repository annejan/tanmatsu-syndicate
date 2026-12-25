// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// See gfx_soft.h.

#include "gfx_soft.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <new>

#include "fs_platform.h"

namespace fs_eng {

Canvas::~Canvas() {
    commands_.clear();
    flush();
    fsp_free_fast(band_[0]);
    fsp_free_fast(band_[1]);
}

void Canvas::setTarget(const Surface565 &target) {
    flush();
    target_ = target;
    resetViewport();
}

void Canvas::freeLater(void *memory) {
    if (memory == nullptr) {
        return;
    }
    if (pending()) {
        garbage_.push_back(memory);
    } else {
        free(memory);
    }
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
    // Whatever was recorded for this picture is not visible any more.
    commands_.clear();
    cleared_ = true;
}

void Canvas::fillRect(int x, int y, int width, int height, FSColor color) {
    const int x0 = std::max(x + originX, clipX0), x1 = std::min(x + originX + width, clipX1);
    const int y0 = std::max(y + originY, clipY0), y1 = std::min(y + originY + height, clipY1);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    DrawCommand c {};
    c.kind = DrawCommand::kFill;
    // The palettes of the game have no meaningful alpha: always opaque.
    c.color = toRgb565(color.r, color.g, color.b);
    c.x0 = static_cast<int16_t>(x0);
    c.x1 = static_cast<int16_t>(x1);
    c.y0 = static_cast<int16_t>(y0);
    c.y1 = static_cast<int16_t>(y1);
    add(c);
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
    if (tiles_ != nullptr) {
        for (int i = 0; i < 256; i++) {
            canvas_.freeLater(tiles_[i]);
        }
        free(tiles_);
        tiles_ = nullptr;
    }
    canvas_.freeLater(indexed_);
    canvas_.freeLater(picture_);
    canvas_.freeLater(table_);
    table_ = nullptr;
    indexed_ = nullptr;
    picture_ = nullptr;
    loaded_ = false;
    width_ = height_ = 0;
}

void SoftTexture::makeTable() {
    // Recorded steps still need the old colours.
    if (table_ == nullptr || canvas_.pending()) {
        canvas_.freeLater(table_);
        table_ = static_cast<uint16_t *>(malloc(kPaletteMaxColor * sizeof(uint16_t)));
        if (table_ == nullptr) {
            throw std::bad_alloc();
        }
    }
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
    canvas_.flush();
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
    if (table_ == nullptr) {
        modulation_ = color;  // for the table that comes
    } else if (color.r != modulation_.r || color.g != modulation_.g || color.b != modulation_.b) {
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

// One line of a tile, from its spans. The caller clips to [x0, x1).
inline void lineSpans(uint16_t *line, const uint8_t *in, int left, int x0, int x1, const uint16_t *table) {
    for (int spans = *in++; spans > 0; spans--) {
        int x = left + in[0], count = in[1];
        const uint8_t *p = in + 2;
        in = p + count;
        if (x < x0) {
            p += x0 - x;
            count -= x0 - x;
            x = x0;
        }
        count = std::min(count, x1 - x);
        uint16_t *out = line + x;
        for (; count >= 4; count -= 4, p += 4, out += 4) {
            const uint16_t a = table[p[0]], b = table[p[1]], c = table[p[2]], d = table[p[3]];
            out[0] = a;
            out[1] = b;
            out[2] = c;
            out[3] = d;
        }
        for (; count > 0; count--) {
            *out++ = table[*p++];
        }
    }
}

// Line y of a command, into the line of the picture that starts at `line`.
inline void drawLine(const DrawCommand &c, int y, uint16_t *line) {
    const int row = y - c.top;
    switch (c.kind) {
    case DrawCommand::kFill:
        std::fill(line + c.x0, line + c.x1, c.color);
        break;
    case DrawCommand::kTile: {
        const TileSpans *tile = static_cast<const TileSpans *>(c.source);
        lineSpans(line, tile->data + tile->line[row], c.left, c.x0, c.x1, c.table);
        break;
    }
    case DrawCommand::kIndexed:
        lineKeyed(line + c.x0, static_cast<const uint8_t *>(c.source) + row * c.stride + (c.x0 - c.left),
                  c.x1 - c.x0, c.table);
        break;
    case DrawCommand::kIndexedX: {
        const uint8_t *in = static_cast<const uint8_t *>(c.source) + row / c.ratio * c.stride;
        const int column = (c.x0 - c.left) / c.ratio;
        int rest = c.ratio - (c.x0 - c.left) % c.ratio;  // how often this column comes again
        const int step = c.flipped ? -1 : 1;
        const uint8_t *p = in + (c.flipped ? c.width - 1 - column : column);
        for (int x = c.x0; x < c.x1; x++) {
            const uint8_t index = *p;
            if (!c.keyed || index != c.key) {
                line[x] = c.table[index];
            }
            if (--rest == 0) {
                rest = c.ratio;
                p += step;
            }
        }
        break;
    }
    case DrawCommand::kPicture: {
        const uint16_t *in = static_cast<const uint16_t *>(c.source) + row / c.ratio * c.stride;
        if (c.ratio == 1) {
            memcpy(line + c.x0, in + (c.x0 - c.left), static_cast<size_t>(c.x1 - c.x0) * sizeof(uint16_t));
        } else {
            for (int x = c.x0; x < c.x1; x++) {
                line[x] = in[(x - c.left) / c.ratio];
            }
        }
        break;
    }
    }
}

}  // namespace

void Canvas::drawBand(void *arg, int band, int worker) {
    const Canvas &self = *static_cast<const Canvas *>(arg);
    const Surface565 &target = self.target_;
    const int from = band * kBandLines, to = std::min(from + kBandLines, target.height);
    uint16_t *picture = target.pixels + static_cast<size_t>(from) * target.width;
    const size_t bytes = static_cast<size_t>(to - from) * target.width * sizeof(uint16_t);
    uint16_t *work = target.width <= FSP_MAX_W && self.band_[worker] != nullptr ? self.band_[worker] : picture;
    if (self.cleared_) {
        memset(work, 0, bytes);
    } else if (work != picture) {
        memcpy(work, picture, bytes);
    }
    for (const DrawCommand &c : self.commands_) {
        const int y1 = std::min<int>(c.y1, to);
        for (int y = std::max<int>(c.y0, from); y < y1; y++) {
            drawLine(c, y, work + static_cast<size_t>(y - from) * target.width);
        }
    }
    if (work != picture) {
        memcpy(picture, work, bytes);
    }
}

void Canvas::flush() {
    if ((pending() || cleared_) && target_.pixels != nullptr) {
        if (!bandsReady_) {
            bandsReady_ = true;
            for (uint16_t *&b : band_) {
                b = static_cast<uint16_t *>(fsp_alloc_fast(FSP_MAX_W * kBandLines * sizeof(uint16_t)));
            }
        }
        const uint32_t start = fsp_micros();
        fsp_parallel(drawBand, this, (target_.height + kBandLines - 1) / kBandLines);
        rasterUs += fsp_micros() - start;
    }
    commands_.clear();
    cleared_ = false;
    for (void *memory : garbage_) {
        free(memory);
    }
    garbage_.clear();
}

// The spans of a tile, made when the tile is first drawn.
const TileSpans *SoftTexture::spans(int id) {
    if (tiles_ == nullptr) {
        tiles_ = static_cast<TileSpans **>(calloc(256, sizeof(TileSpans *)));
        if (tiles_ == nullptr) {
            return nullptr;
        }
    }
    if (tiles_[id] != nullptr) {
        return tiles_[id];
    }
    // At most 32 spans in a line, of two bytes each.
    std::vector<uint8_t> data;
    data.reserve(48 * 66);
    uint16_t starts[49];
    const uint8_t *in = indexed_ + (id / 16) * 48 * width_ + (id % 16) * 64;
    for (int y = 0; y < 48; y++, in += width_) {
        starts[y] = static_cast<uint16_t>(data.size());
        data.push_back(0);
        for (int x = 0; x < 64;) {
            if (in[x] == 255) {
                x++;
                continue;
            }
            int end = x;
            while (end < 64 && in[end] != 255) {
                end++;
            }
            data[starts[y]]++;
            data.push_back(static_cast<uint8_t>(x));
            data.push_back(static_cast<uint8_t>(end - x));
            data.insert(data.end(), in + x, in + end);
            x = end;
        }
    }
    starts[48] = static_cast<uint16_t>(data.size());
    TileSpans *tile = static_cast<TileSpans *>(malloc(sizeof(TileSpans) + data.size()));
    if (tile != nullptr) {
        memcpy(tile->line, starts, sizeof(starts));
        memcpy(tile->data, data.data(), data.size());
        tiles_[id] = tile;
    }
    return tile;
}

void SoftTexture::blit(Point2D src, Point2D dst, int width, int height, int ratio, bool flipped) {
    const Surface565 &target = canvas_.target();
    if (!loaded_ || target.pixels == nullptr || ratio < 1 || ratio > 255) {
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
    DrawCommand c {};
    c.x0 = static_cast<int16_t>(x0);
    c.y0 = static_cast<int16_t>(y0);
    c.x1 = static_cast<int16_t>(x1);
    c.y1 = static_cast<int16_t>(y1);
    c.left = static_cast<int16_t>(left);
    c.top = static_cast<int16_t>(top);
    c.width = static_cast<int16_t>(width);
    c.ratio = static_cast<uint8_t>(ratio);
    c.flipped = flipped;
    c.keyed = keyed_;
    c.key = key_;
    c.stride = width_;
    c.table = table_;
    const size_t first = static_cast<size_t>(src.y) * width_ + src.x;
    if (picture_ != nullptr) {
        c.kind = DrawCommand::kPicture;
        c.source = picture_ + first;
    } else if (ratio == 1 && !flipped && keyed_ && key_ == 255) {
        c.kind = DrawCommand::kIndexed;
        c.source = indexed_ + first;
        // The tile set: 16 x 16 tiles.
        if (width == 64 && height == 48 && width_ == 1024 && height_ == 768 && src.x % 64 == 0 && src.y % 48 == 0) {
            const TileSpans *tile = spans(src.y / 48 * 16 + src.x / 64);
            if (tile != nullptr) {
                c.kind = DrawCommand::kTile;
                c.source = tile;
            }
        }
    } else {
        c.kind = DrawCommand::kIndexedX;
        c.source = indexed_ + first;
    }
    if (c.kind == DrawCommand::kTile) {
        canvas_.tileCount++;
    } else {
        canvas_.spriteCount++;
    }
    canvas_.add(c);
}

}  // namespace fs_eng
