// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// In place of libpng. FreeSynd reads a PNG only for a sprite that replaces
// one of the game's (Sprite::loadSpriteFromPNG(), for which it ships no
// files). Here no file is a PNG: png_sig_cmp() says so, and the function
// stops there.

#pragma once

#include <cstddef>
#include <cstdio>

typedef unsigned char png_byte;
typedef png_byte *png_bytep;
typedef unsigned int png_uint_32;
typedef struct png_struct_none *png_structp;
typedef struct png_info_none *png_infop;
#define PNG_LIBPNG_VER_STRING "none"
#define PNG_TRANSFORM_IDENTITY 0

inline int png_sig_cmp(const png_byte *, size_t, size_t) { return 1; }
inline png_structp png_create_read_struct(const char *, void *, void *, void *) { return nullptr; }
inline png_infop png_create_info_struct(png_structp) { return nullptr; }
template <typename A, typename B> inline void png_destroy_read_struct(png_structp *, A, B) {}
inline void png_init_io(png_structp, FILE *) {}
inline void png_set_sig_bytes(png_structp, int) {}
inline void png_read_png(png_structp, png_infop, int, void *) {}
inline png_bytep *png_get_rows(png_structp, png_infop) { return nullptr; }
inline void png_get_IHDR(png_structp, png_infop, png_uint_32 *, png_uint_32 *, int *, int *, int *, int *, int *) {}
