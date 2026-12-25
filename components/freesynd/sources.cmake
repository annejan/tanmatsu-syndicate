# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-3.0-or-later
#
# What is built of FreeSynd, for the badge (CMakeLists.txt here) and for the
# PC (host/CMakeLists.txt). freesynd/ is the unchanged upstream, a submodule.
# Left out of engine, kernel, utils and game:
#  - engine/src/system and engine/src/sound/mixer: SDL. port/ has a System
#    and an Audio of its own.
#  - engine/src/sound/audio.cpp: a silent Audio, which does not link by itself.
#  - game/freesynd.cpp: main().
# Sets FS_SRCS, FS_PORT_SRCS, FS_INCS, FS_DEFS; FS_GEN names the folder for
# generated files.

set(FS_BASE ${CMAKE_CURRENT_LIST_DIR})
set(FS_DIR ${FS_BASE}/freesynd)
if(NOT EXISTS ${FS_DIR}/engine/src/base_app.cpp OR NOT EXISTS ${FS_BASE}/utfcpp/source/utf8.h
        OR NOT EXISTS ${FS_BASE}/CRCpp/inc/CRC.h)
    message(FATAL_ERROR "freesynd, utfcpp or CRCpp is missing. Run: git submodule update --init")
endif()

file(GLOB FS_SRCS
    ${FS_DIR}/utils/src/*.cpp
    ${FS_DIR}/engine/src/*.cpp
    ${FS_DIR}/engine/src/gfx/*.cpp
    ${FS_DIR}/engine/src/menus/*.cpp
    ${FS_DIR}/engine/src/sound/*.cpp
    ${FS_DIR}/kernel/src/*/*.cpp
    ${FS_DIR}/game/*.cpp
    ${FS_DIR}/game/core/*.cpp
    ${FS_DIR}/game/menus/*.cpp
)
list(REMOVE_ITEM FS_SRCS ${FS_DIR}/game/freesynd.cpp ${FS_DIR}/engine/src/sound/audio.cpp)

set(FS_PORT_SRCS
    ${FS_BASE}/port/audio_soft.cpp
    ${FS_BASE}/port/gfx_soft.cpp
    ${FS_BASE}/port/system_soft.cpp
)
set(FS_INCS
    ${FS_DIR}/utils/include
    ${FS_DIR}/engine/include
    ${FS_DIR}/kernel/include
    ${FS_DIR}/game
    ${FS_BASE}/utfcpp/source
    ${FS_BASE}/CRCpp/inc
    ${FS_BASE}/shim
    ${FS_BASE}/port
)
# Paths that the command line and freesynd.ini always replace.
set(FS_DEFS "FS_ETC_DIR=\".\"" "FS_DATA_DIR=\".\"" "FS_ORIGINAL_DATA_LABEL=\"Syndicate Plus\"")

# A changed copy of an upstream file. Each change must match exactly once:
# after a submodule update that moves the text, the configure step stops.
# "@SEMI@" stands for a semicolon.
function(fs_patch rel)
    file(READ ${FS_DIR}/${rel} text)
    set(args ${ARGN})
    while(args)
        list(POP_FRONT args old new)
        string(REPLACE "@SEMI@" ";" old "${old}")
        string(REPLACE "@SEMI@" ";" new "${new}")
        string(FIND "${text}" "${old}" first)
        string(FIND "${text}" "${old}" last REVERSE)
        if(first EQUAL -1 OR NOT first EQUAL last)
            message(FATAL_ERROR "${rel}: the text to change is not there exactly once: ${old}")
        endif()
        string(REPLACE "${old}" "${new}" text "${text}")
    endwhile()
    set(out ${FS_GEN}/${rel})
    set(have "")
    if(EXISTS ${out})
        file(READ ${out} have)
    endif()
    if(NOT "${have}" STREQUAL "${text}")
        file(WRITE ${out} "${text}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${FS_DIR}/${rel})
endfunction()

# The files that are built from a changed copy.
set(FS_PATCHED
    game/menus/maprenderer.cpp
    kernel/src/model/mission.cpp
    kernel/src/model/pedpathfinding.cpp
)
foreach(rel ${FS_PATCHED})
    list(REMOVE_ITEM FS_SRCS ${FS_DIR}/${rel})
    list(APPEND FS_SRCS ${FS_GEN}/${rel})
endforeach()

# ESP-IDF puts a copy of all thread-local data on the stack of every task,
# also the system's own small ones. A std::mt19937 is 2500 bytes of it. One
# thread runs the game: one generator is enough.
macro(fs_make_patches)
    fs_patch(kernel/src/model/mission.cpp
        "    thread_local std::mt19937 rng(std::random_device{}())@SEMI@"
        "    static std::mt19937 rng(std::random_device{}())@SEMI@"
        # The grid has a std::vector for each tile of the map, 100000 and more.
        # Every tick gave each of them a new empty one: 15 ms on the badge.
        # Only the cells that the tick before filled need it.
        "void Mission::insertIntoSpatialGrid("
        "static std::vector<int> dynamicCells@SEMI@  // the cells in use of dynamicSpatialGrid_

void Mission::insertIntoSpatialGrid("
        "                grid[tx + ty * mmax_x_ + tz * mmax_m_xy].push_back(obj)@SEMI@"
        "                grid[tx + ty * mmax_x_ + tz * mmax_m_xy].push_back(obj)@SEMI@
                if (&grid == &dynamicSpatialGrid_) {
                    dynamicCells.push_back(tx + ty * mmax_x_ + tz * mmax_m_xy)@SEMI@
                }"
        "    dynamicSpatialGrid_.assign(mmax_x_ * mmax_y_ * mmax_z_, {})@SEMI@"
        "    if (dynamicSpatialGrid_.size() != static_cast<size_t>(mmax_x_ * mmax_y_ * mmax_z_)) {
        dynamicSpatialGrid_.assign(mmax_x_ * mmax_y_ * mmax_z_, {})@SEMI@
    } else {
        for (int cell : dynamicCells) {
            dynamicSpatialGrid_[cell].clear()@SEMI@
        }
    }
    dynamicCells.clear()@SEMI@"
    )
    # One line of tiles has one height on the screen, and goes to the right in
    # steps of a tile. Skip the lines and the ends of lines that the test in
    # the loop would refuse tile by tile.
    fs_patch(game/menus/maprenderer.cpp
        "            for (int tile_x = sw_ext@SEMI@ tile_y >= chky && tile_x < pMap_->maxTx()@SEMI@ ++tile_x) {"
        "            const int line_h = ((pMap_->maxTz() + sw_ext + tile_y) - (tile_z - 1)) * (fs_eng::Tile::kTileHeight / 3)@SEMI@
            if (line_h < viewportOriginPt_.y - fs_eng::Tile::kTileHeight * 2
                || line_h + fs_eng::Tile::kTileHeight * 2 >= cmh) {
                --tile_z@SEMI@
                continue@SEMI@
            }
            const int first_w = (pMap_->maxTx() + (sw_ext - tile_y)) * (fs_eng::Tile::kTileWidth / 2)@SEMI@
            const int min_w = viewportOriginPt_.x - kGameplayPanelWidth - fs_eng::Tile::kTileWidth * 2@SEMI@
            const int skip = first_w < min_w ? (min_w - first_w) / fs_eng::Tile::kTileWidth : 0@SEMI@
            tile_y -= skip@SEMI@
            for (int tile_x = sw_ext + skip@SEMI@ tile_y >= chky && tile_x < pMap_->maxTx()@SEMI@ ++tile_x) {"
        "                int coord_h = ((pMap_->maxTz() + tile_x + tile_y)"
        "                if (screen_w + fs_eng::Tile::kTileWidth * 2 >= cmw) {
                    break@SEMI@
                }
                int coord_h = ((pMap_->maxTz() + tile_x + tile_y)"
    )
    # int32_t is long here: it does not bind to int&.
    fs_patch(kernel/src/model/pedpathfinding.cpp
        "dir_move.modifier_value *= getClosestDirs(dir_move.dir_orig,
                        dir_move.dir_closest, dir_move.dir_closer)@SEMI@@SEMI@"
        "int closest = 0, closer = 0@SEMI@
                    dir_move.modifier_value *= getClosestDirs(dir_move.dir_orig, closest, closer)@SEMI@
                    dir_move.dir_closest = closest@SEMI@
                    dir_move.dir_closer = closer@SEMI@"
    )
endmacro()

# fs_cursors.h, from the picture that upstream loads with SDL_image.
macro(fs_make_cursors python)
    execute_process(
        COMMAND ${python} ${FS_BASE}/../../tools/gen_cursors.py ${FS_DIR}/data/cursors/cursors.png ${FS_GEN}/fs_cursors.h.new
        RESULT_VARIABLE res)
    if(NOT res EQUAL 0)
        message(FATAL_ERROR "tools/gen_cursors.py failed")
    endif()
    file(COPY_FILE ${FS_GEN}/fs_cursors.h.new ${FS_GEN}/fs_cursors.h ONLY_IF_DIFFERENT)
endmacro()
