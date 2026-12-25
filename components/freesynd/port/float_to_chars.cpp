// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// std::to_chars for floating point numbers, with snprintf. std::format needs
// these symbols even when no float is ever printed, and the engine prints
// none: the tables of libstdc++'s own version are 154 KB of the app.

#include <charconv>
#include <cstdio>
#include <cstring>

static std::to_chars_result print(char *first, char *last, double value, std::chars_format fmt, int precision) {
    char form[8] = "%.*g";
    if (fmt == std::chars_format::fixed) {
        form[3] = 'f';
    } else if (fmt == std::chars_format::scientific) {
        form[3] = 'e';
    } else if (fmt == std::chars_format::hex) {
        form[3] = 'a';
    }
    char text[64];
    const int n = snprintf(text, sizeof(text), form, precision, value);
    if (n < 0 || n >= static_cast<int>(sizeof(text)) || n > last - first) {
        return {last, std::errc::value_too_large};
    }
    memcpy(first, text, n);
    return {first + n, std::errc()};
}

namespace std {

#define TO_CHARS(type, digits)                                                        \
    to_chars_result to_chars(char *first, char *last, type v) noexcept {              \
        return print(first, last, static_cast<double>(v), chars_format::general, digits); \
    }                                                                                 \
    to_chars_result to_chars(char *first, char *last, type v, chars_format f) noexcept { \
        return print(first, last, static_cast<double>(v), f, digits);                 \
    }                                                                                 \
    to_chars_result to_chars(char *first, char *last, type v, chars_format f, int p) noexcept { \
        return print(first, last, static_cast<double>(v), f, p);                      \
    }

TO_CHARS(float, 9)
TO_CHARS(double, 17)
TO_CHARS(long double, 17)

}  // namespace std
