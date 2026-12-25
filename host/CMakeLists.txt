# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The port on a PC, without a window: the same engine and port layer as on
# the badge, with a script for the input, pictures and a sound file for the
# output (host_platform.cpp). For tests.
#   cmake -S host -B build/host -G Ninja && ninja -C build/host
#   build/host/fshost <data folder> <script> <output folder> [FreeSynd's options]

cmake_minimum_required(VERSION 3.24)
project(fshost C CXX)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
option(SANITIZE "Address and undefined behaviour sanitizers" ON)

set(FS_GEN ${CMAKE_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${FS_GEN})
include(${CMAKE_CURRENT_LIST_DIR}/../components/freesynd/sources.cmake)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
fs_make_patches()
fs_make_cursors(${Python3_EXECUTABLE})

set(A ${CMAKE_CURRENT_LIST_DIR}/../components/adlmidi/libADLMIDI)
file(GLOB adl_srcs ${A}/src/adlmidi*.cpp ${A}/src/wopl/wopl_file.c ${A}/src/models/*.c
    ${A}/src/chips/dosbox_opl2.cpp ${A}/src/chips/dosbox_opl3.cpp ${A}/src/chips/dosbox/dbopl.cpp ${A}/src/inst_db.cpp)
add_library(adlmidi STATIC ${adl_srcs})
target_include_directories(adlmidi PUBLIC ${A}/include PRIVATE ${A}/src)
target_compile_definitions(adlmidi PUBLIC ADLMIDI_DISABLE_NUKED_EMULATOR ADLMIDI_DISABLE_OPAL_EMULATOR
    ADLMIDI_DISABLE_JAVA_EMULATOR ADLMIDI_DISABLE_ESFMU_EMULATOR ADLMIDI_DISABLE_MAME_OPL2_EMULATOR
    ADLMIDI_DISABLE_YMFM_EMULATOR)
target_compile_options(adlmidi PRIVATE -w)

add_executable(fshost ${FS_SRCS} ${FS_PORT_SRCS} ${FS_BASE}/port/fs_script.cpp host_platform.cpp)
target_include_directories(fshost PRIVATE ${FS_INCS} ${FS_GEN})
target_compile_definitions(fshost PRIVATE ${FS_DEFS} FS_HOST_DATA="${FS_DIR}/data")
target_compile_features(fshost PRIVATE cxx_std_20)
set_property(SOURCE ${FS_SRCS} APPEND PROPERTY COMPILE_OPTIONS -w -include ${FS_BASE}/port/fs_prefix.h)
foreach(rel ${FS_PATCHED})
    get_filename_component(dir ${FS_DIR}/${rel} DIRECTORY)
    set_property(SOURCE ${FS_GEN}/${rel} APPEND PROPERTY COMPILE_OPTIONS -iquote ${dir})
endforeach()
set_property(SOURCE ${FS_PORT_SRCS} host_platform.cpp APPEND PROPERTY COMPILE_OPTIONS -Wall -Wextra)
target_link_libraries(fshost PRIVATE adlmidi)
if(SANITIZE)
    # Not vptr: events/event.h casts between two templates of the same layout.
    target_compile_options(fshost PRIVATE -fsanitize=address,undefined -fno-sanitize=vptr)
    target_link_options(fshost PRIVATE -fsanitize=address,undefined)
endif()
