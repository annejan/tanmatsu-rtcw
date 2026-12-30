# SPDX-FileCopyrightText: 2024 Nicolai Electronics
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: CC0-1.0
cmake_minimum_required(VERSION 3.16)
# tanmatsu-port-kit's components (the submodule port-kit/)
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/port-kit/components)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(application)

# The busiest functions and the game's variables live in PSRAM (components/engine/psram/). Their bytes
# go into the app's read-only data right after the link, before the image.
get_property(ef_psram_script GLOBAL PROPERTY EF_PSRAM_SCRIPT)
get_property(ef_psram_fill GLOBAL PROPERTY EF_PSRAM_FILL)
idf_build_get_property(exe EXECUTABLE)
idf_build_get_property(python PYTHON)
target_link_options(${exe} PRIVATE "-T" "${ef_psram_script}")
set_property(TARGET ${exe} APPEND PROPERTY LINK_DEPENDS ${ef_psram_script} ${ef_psram_fill})
add_custom_command(TARGET ${exe} POST_BUILD COMMAND ${python} ${ef_psram_fill} $<TARGET_FILE:${exe}> VERBATIM)
