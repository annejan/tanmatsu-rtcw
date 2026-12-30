# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The game: the soldiers, the scripts, the doors. On a PC it is qagame.sp.*.so.
include(${CMAKE_CURRENT_LIST_DIR}/../engine/module.cmake)
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    file(GLOB sources ${RT_CODE}/game/*.c)
    list(FILTER sources EXCLUDE REGEX "ai_team_|g_rankings")
    list(APPEND sources ${RT_CODE}/qcommon/q_math.c ${RT_CODE}/qcommon/q_shared.c)
endif()
ef_module(game "${sources}" "GAMEDLL;QAGAME" vmMain dllEntry)
