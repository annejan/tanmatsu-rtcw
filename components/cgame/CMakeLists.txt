# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
#
# What the client draws and predicts. On a PC it is cgame.sp.*.so.
include(${CMAKE_CURRENT_LIST_DIR}/../engine/module.cmake)
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    file(GLOB sources ${RT_CODE}/cgame/*.c)
    foreach(f bg_animation bg_misc bg_pmove bg_slidemove bg_lib)
        list(APPEND sources ${RT_CODE}/game/${f}.c)
    endforeach()
    list(APPEND sources ${RT_CODE}/ui/ui_shared.c ${RT_CODE}/qcommon/q_math.c ${RT_CODE}/qcommon/q_shared.c)
endif()
ef_module(cgame "${sources}" "CGAMEDLL;CGAME" vmMain dllEntry)
