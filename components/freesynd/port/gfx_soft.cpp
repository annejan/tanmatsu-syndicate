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
}

void Canvas::setTarget(const Surface565 &target) {
    flush();
    if (target.width > FSP_MAX_W) {
        throw InitializationFailedException("A picture is wider than the screen");
    }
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
    // Black until the first update: the engine can draw it before that.
    loadedPalette_ = Palette {};
    makeTable();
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
    indexed_ = static_cast<uint8_t *>(malloc(bytes));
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

constexpr int kWords = FSP_MAX_W / 32;

// A line of the picture while it is drawn from front to back.
struct Line {
    uint16_t *pixels;
    uint8_t *full;          // of the band: how many lines have all of a word done
    uint32_t done[kWords];  // a bit for each pixel
    int left;               // pixels that are not done
};

// Marks the pixels from x to x + count as done, and calls put(from, n) for
// each run of them that was not: `from` counts from x.
template <class Put>
inline void paint(Line &line, int x, int count, Put put) {
    int from = 0;
    int start = -1;  // of a run that may go on in the next word
    auto close = [&](int end) {
        if (start >= 0) {
            put(start, end - start);
            line.left -= end - start;
            start = -1;
        }
    };
    while (from < count) {
        const int bit = (x + from) & 31, n = std::min(32 - bit, count - from), w = (x + from) >> 5;
        const uint32_t before = line.done[w];
        const uint32_t mask = (n == 32 ? ~0u : (1u << n) - 1) << bit;
        uint32_t open = mask & ~before;
        if (open == 0) {
            close(from);
            from += n;
            continue;
        }
        line.done[w] = before | mask;
        if ((before | mask) == ~0u) {
            line.full[w]++;
        }
        if (open == mask) {
            if (start < 0) {
                start = from;
            }
        } else {
            open >>= bit;
            if ((open & 1) == 0) {
                close(from);
            }
            int at = from;
            do {
                const int skip = __builtin_ctz(open);
                at += skip;
                open >>= skip;
                const int run = __builtin_ctz(~open);  // open is never all ones here
                if (start < 0) {
                    start = at;
                }
                at += run;
                open >>= run;
                if (at < from + n) {
                    close(at);
                }
            } while (open != 0);
        }
        from += n;
    }
    close(count);
}

inline void putIndexed(uint16_t *out, const uint8_t *p, int count, const uint16_t *table) {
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

inline void paintIndexed(Line &line, int x, int count, const uint8_t *p, const uint16_t *table) {
    uint16_t *out = line.pixels + x;
    paint(line, x, count, [=](int from, int n) { putIndexed(out + from, p + from, n, table); });
}

inline void paintPicture(Line &line, int x, int count, const uint16_t *p) {
    uint16_t *out = line.pixels + x;
    paint(line, x, count, [=](int from, int n) { memcpy(out + from, p + from, static_cast<size_t>(n) * 2); });
}

inline void paintColor(Line &line, int x, int count, uint16_t color) {
    uint16_t *out = line.pixels + x;
    paint(line, x, count, [=](int from, int n) { std::fill_n(out + from, n, color); });
}

// 8-bit pixels, 1:1, of which 255 is transparent. Four at a time where they
// are all transparent or all solid.
inline void paintKeyed(Line &line, int x, const uint8_t *in, int count, const uint16_t *table) {
    int i = 0;
    while (i < count) {
        while (i < count && in[i] == 255) {
            i++;
            while ((reinterpret_cast<uintptr_t>(in + i) & 3) == 0 && i + 4 <= count &&
                   *reinterpret_cast<const uint32_t *>(in + i) == 0xFFFFFFFFu) {
                i += 4;
            }
        }
        const int start = i;
        while (i < count && in[i] != 255) {
            i++;
        }
        if (i > start) {
            paintIndexed(line, x + start, i - start, in + start, table);
        }
    }
}

// A line of a tile, from its spans.
inline void paintSpans(Line &line, const TileSpans &tile, int row, int left, int x0, int x1, const uint16_t *table) {
    const uint8_t *pixels = tile.pixels();
    for (int i = tile.line[row]; i < tile.line[row + 1]; i++) {
        const TileSpans::Run run = tile.runs[i];
        const int x = left + run.x, from = std::max(x, x0), to = std::min(x + run.count, x1);
        if (from < to) {
            paintIndexed(line, from, to - from, pixels + run.pixels + (from - x), table);
        }
    }
}

// Scaled, flipped, opaque or with another key.
void paintIndexedX(Line &line, const DrawCommand &c, int row) {
    uint16_t colors[FSP_MAX_W];
    const int column = (c.x0 - c.left) / c.ratio;
    int rest = c.ratio - (c.x0 - c.left) % c.ratio;  // how often this column comes again
    const int step = c.flipped ? -1 : 1;
    const uint8_t *p = static_cast<const uint8_t *>(c.source) + row / c.ratio * c.stride +
                       (c.flipped ? c.width - 1 - column : column);
    int start = c.x0;  // of the solid pixels that are not painted yet
    for (int x = c.x0; x < c.x1; x++) {
        const uint8_t index = *p;
        if (c.keyed && index == c.key) {
            if (x > start) {
                paintPicture(line, start, x - start, colors + start);
            }
            start = x + 1;
        } else {
            colors[x] = c.table[index];
        }
        if (--rest == 0) {
            rest = c.ratio;
            p += step;
        }
    }
    if (c.x1 > start) {
        paintPicture(line, start, c.x1 - start, colors + start);
    }
}

// The part of a command that is on line y.
inline void paintLine(const DrawCommand &c, int y, Line &line) {
    const int row = y - c.top;
    switch (c.kind) {
    case DrawCommand::kFill:
        paintColor(line, c.x0, c.x1 - c.x0, c.color);
        break;
    case DrawCommand::kTile:
        paintSpans(line, *static_cast<const TileSpans *>(c.source), row, c.left, c.x0, c.x1, c.table);
        break;
    case DrawCommand::kIndexed:
        paintKeyed(line, c.x0, static_cast<const uint8_t *>(c.source) + row * c.stride + (c.x0 - c.left),
                   c.x1 - c.x0, c.table);
        break;
    case DrawCommand::kIndexedX:
        paintIndexedX(line, c, row);
        break;
    case DrawCommand::kPicture: {
        const uint16_t *in = static_cast<const uint16_t *>(c.source) + row / c.ratio * c.stride;
        if (c.ratio == 1) {
            paintPicture(line, c.x0, c.x1 - c.x0, in + (c.x0 - c.left));
        } else {
            for (int x = c.x0; x < c.x1; x++) {
                paintColor(line, x, 1, in[(x - c.left) / c.ratio]);
            }
        }
        break;
    }
    }
}

}  // namespace

void Canvas::drawBand(void *arg, int band, [[maybe_unused]] int worker) {
    const Canvas &self = *static_cast<const Canvas *>(arg);
    const Surface565 &target = self.target_;
    const int from = band * kBandLines, to = std::min(from + kBandLines, target.height);
    Line lines[kBandLines];
    uint8_t full[kWords] {};
    for (int y = from; y < to; y++) {
        Line &line = lines[y - from];
        line.pixels = target.pixels + static_cast<size_t>(y) * target.width;
        line.full = full;
        line.left = target.width;
        memset(line.done, 0, sizeof(line.done));
    }
    for (auto c = self.commands_.rbegin(); c != self.commands_.rend(); ++c) {
        const int y1 = std::min<int>(c->y1, to);
        if (c->y0 >= to || y1 <= from) {
            continue;
        }
        // Most tiles of a high building are behind others.
        int w = c->x0 >> 5;
        const int last = (c->x1 - 1) >> 5;
        while (w <= last && full[w] == to - from) {
            w++;
        }
        if (w > last) {
            continue;
        }
        for (int y = std::max<int>(c->y0, from); y < y1; y++) {
            if (lines[y - from].left > 0) {
                paintLine(*c, y, lines[y - from]);
            }
        }
    }
    if (self.cleared_) {
        for (int y = from; y < to; y++) {
            if (lines[y - from].left > 0) {
                paintColor(lines[y - from], 0, target.width, 0);
            }
        }
    }
}

void Canvas::flush() {
    if ((pending() || cleared_) && target_.pixels != nullptr) {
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
    std::vector<TileSpans::Run> runs;
    std::vector<uint8_t> pixels;
    uint16_t starts[49];
    const uint8_t *in = indexed_ + (id / 16) * 48 * width_ + (id % 16) * 64;
    for (int y = 0; y < 48; y++, in += width_) {
        starts[y] = static_cast<uint16_t>(runs.size());
        for (int x = 0; x < 64;) {
            if (in[x] == 255) {
                x++;
                continue;
            }
            int end = x;
            while (end < 64 && in[end] != 255) {
                end++;
            }
            runs.push_back({static_cast<uint8_t>(x), static_cast<uint8_t>(end - x), static_cast<uint16_t>(pixels.size())});
            pixels.insert(pixels.end(), in + x, in + end);
            x = end;
        }
    }
    starts[48] = static_cast<uint16_t>(runs.size());
    const size_t runBytes = runs.size() * sizeof(TileSpans::Run);
    TileSpans *tile = static_cast<TileSpans *>(malloc(sizeof(TileSpans) + runBytes + pixels.size()));
    if (tile != nullptr) {
        memcpy(tile->line, starts, sizeof(starts));
        std::copy(runs.begin(), runs.end(), tile->runs);
        std::copy(pixels.begin(), pixels.end(), reinterpret_cast<uint8_t *>(tile->runs) + runBytes);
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
