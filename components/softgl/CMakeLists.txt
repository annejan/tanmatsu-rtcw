# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
idf_component_register(SRCS raster.c softgl.c pack4.c plat_tanmatsu.c vec_test.c
    INCLUDE_DIRS .
    PRIV_INCLUDE_DIRS shim sdl
    LDFRAGMENTS linker.lf
    PRIV_REQUIRES tpk_display tpk_crashlog esp_timer freertos)
# Not -O3: that made 49 KB of the triangle loop, three times the instruction cache.
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -ffast-math -fno-math-errno -fno-strict-aliasing
    -fno-stack-protector -Wno-cast-function-type "SHELL:-include ${CMAKE_CURRENT_LIST_DIR}/../engine/port/ef_heap.h")
# idf.py -DSGL_VEC_TEST=1: check the vector code against the same in C at each start.
if(SGL_VEC_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SGL_VEC_TEST)
endif()
