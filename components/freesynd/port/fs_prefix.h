// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Included first in every file of the engine. The engine prints its messages
// with printf() (utils/include/fs-utils/log/log.h); this sends them to the
// log, which is on the SD card. The standard headers come first: <cstdio>
// removes such a macro.

#pragma once

#include <stdio.h>
#ifdef __cplusplus
#include <cstdio>
#include <format>
#include <iostream>
#include <string>
#endif

#include "fs_platform.h"

#define printf fsp_printf
