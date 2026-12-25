# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-3.0-or-later
#
# FreeSynd, the free engine for Syndicate, as an ESP-IDF component. sources.cmake
# lists what is built of the unchanged upstream (freesynd/, a submodule).

set(FS_GEN ${CMAKE_CURRENT_BINARY_DIR}/generated)
include(${CMAKE_CURRENT_LIST_DIR}/sources.cmake)
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    file(MAKE_DIRECTORY ${FS_GEN})  # an include folder must exist
endif()

set(own_srcs
    port/audio_soft.cpp
    port/gfx_soft.cpp
    port/system_soft.cpp
    port/float_to_chars.cpp
    port/fs_input.c
    port/fs_script.cpp
    port/fs_tanmatsu.cpp
    port/usb_mouse.c
)
set(own_files
    freesynd/data/lang/english.lng
    freesynd/data/lang/french.lng
    freesynd/data/lang/german.lng
    freesynd/data/lang/italian.lng
    freesynd/data/ref/research.dat
    freesynd/data/ref/weapons.dat
)

idf_component_register(
    SRCS ${FS_SRCS} ${own_srcs}
    INCLUDE_DIRS port
    PRIV_INCLUDE_DIRS ${FS_INCS} ${FS_GEN}
    PRIV_REQUIRES adlmidi esp_timer esp_pm badge-bsp
                  tpk_display tpk_audio tpk_sdlog tpk_crashlog tpk_badge_hid tpk_profiler
    EMBED_FILES ${own_files}
    LDFRAGMENTS linker.lf
)

# ESP-IDF reads this file twice; the first pass must make nothing.
if(CMAKE_BUILD_EARLY_EXPANSION)
    return()
endif()

idf_build_get_property(python PYTHON)
fs_make_patches()
fs_make_cursors(${python})

# Upstream's code is not ours to fix: no warnings for it. Small code first:
# the app must stay under 50 AppFS pages (3200 KB). -fsigned-char: a plain
# char has no sign on RISC-V, and PedInstance::createPath() counts below zero
# in one: without it an order to walk never ended.
set_property(SOURCE ${FS_SRCS} APPEND PROPERTY COMPILE_OPTIONS
    -w -std=gnu++20 -Os -fsigned-char -include ${CMAKE_CURRENT_LIST_DIR}/port/fs_prefix.h)
set_property(SOURCE ${FS_SRCS} port/fs_tanmatsu.cpp APPEND PROPERTY COMPILE_DEFINITIONS NDEBUG ${FS_DEFS})
foreach(rel ${FS_PATCHED})
    # A copy no longer finds the headers next to the original.
    get_filename_component(dir ${FS_DIR}/${rel} DIRECTORY)
    set_property(SOURCE ${FS_GEN}/${rel} APPEND PROPERTY COMPILE_OPTIONS -iquote ${dir})
endforeach()
set_property(SOURCE port/audio_soft.cpp port/gfx_soft.cpp port/system_soft.cpp port/fs_script.cpp port/fs_tanmatsu.cpp port/float_to_chars.cpp
    APPEND PROPERTY COMPILE_OPTIONS -std=gnu++20)
set_property(SOURCE port/audio_soft.cpp port/gfx_soft.cpp port/system_soft.cpp port/fs_input.c
    APPEND PROPERTY COMPILE_OPTIONS -O2)

# exit() goes back to the launcher (port/fs_tanmatsu.cpp).
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=exit")

if(FS_RELEASE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FS_RELEASE=1)
endif()
