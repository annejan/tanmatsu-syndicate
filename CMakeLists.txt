# SPDX-FileCopyrightText: 2024 Nicolai Electronics
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: CC0-1.0
cmake_minimum_required(VERSION 3.10)
# The port kit's components, from the submodule at port-kit/.
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/port-kit/components)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Only the instruments that Syndicate uses (components/adlmidi): bank 19 is
# "AIL (Syndicate)", the game's SAMPLE.AD.
idf_build_set_property(ADLMIDI_BANKS "19")
project(application)
