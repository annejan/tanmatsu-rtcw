# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
#
# The engine for the Tanmatsu: iortcw's client, server, bot library and GL1 renderer, which draws through components/softgl.
# The game code is in components/game and components/cgame.
# The sources are in work/code, which git leaves out: tools/getengine.sh makes them.
set(EF_CODE_KB 456)         # room for the functions that run from PSRAM (psram/functions.txt)
set(EF_DATA_GAME_KB 40)     # and for the start values of the two modules' variables
set(EF_DATA_CGAME_KB 24)
set(requires badge-bsp esp_lcd esp_timer esp_hw_support esp_mm freertos fatfs sdmmc softgl game cgame
    tpk_audio tpk_badge_hid tpk_sdlog tpk_crashlog tpk_display tpk_profiler)
if(CMAKE_BUILD_EARLY_EXPANSION)
    idf_component_register(INCLUDE_DIRS port PRIV_REQUIRES ${requires})
    return()
endif()
get_filename_component(E ${CMAKE_CURRENT_LIST_DIR}/../../work/code ABSOLUTE)
if(NOT EXISTS ${E}/qcommon/ef_card.c)
    message(FATAL_ERROR "The sources of the engine are not in work/code: run tools/getengine.sh")
endif()

set(client cl_cgame cl_cin cl_console cl_input cl_keys cl_main cl_net_chan cl_parse cl_scrn cl_ui snd_adpcm snd_dma
    snd_mem snd_mix snd_main snd_codec snd_codec_wav)
list(TRANSFORM client PREPEND ${E}/client/)
set(common ef_card cm_load cm_patch cm_polylib cm_test cm_trace cmd common cvar files md4 md5 msg net_chan huffman
    q_math q_shared puff vm vm_interpreted)
list(TRANSFORM common PREPEND ${E}/qcommon/)
set(engine ${client} ${common})
list(TRANSFORM engine APPEND .c)
file(GLOB more ${E}/server/*.c ${E}/botlib/*.c ${E}/renderer/*.c ${E}/zlib-1.2.11/*.c ${E}/jpeg-8c/j*.c)
list(FILTER more EXCLUDE REGEX "tr_subs|tr_bloom|tr_altivec|jpegtran|/gz|jmemdos|jmemmac|jmemname|jmemansi")
list(APPEND engine ${more})
set(splines math_angles math_matrix math_quaternion math_vector q_parse splines util_str)
list(TRANSFORM splines PREPEND ${E}/splines/)
list(TRANSFORM splines APPEND .cpp)
file(GLOB port ${CMAKE_CURRENT_LIST_DIR}/port/*.c)

idf_component_register(SRCS ${engine} ${splines} ${port}
    INCLUDE_DIRS port
    PRIV_INCLUDE_DIRS shim ${E} ${E}/zlib-1.2.11 ${E}/jpeg-8c ../softgl/shim ../softgl/sdl ../softgl
    PRIV_REQUIRES ${requires}
    LDFRAGMENTS linker.lf)

target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -fsigned-char -fno-strict-aliasing -fsingle-precision-constant -fno-stack-protector)
# Someone else's code: no warnings.
set(defines -D_GNU_SOURCE -DBOTLIB -DNO_VM_COMPILED -DNO_WINDOW -DCUT "-DPRODUCT_VERSION=\"1.51d\"" -DUSE_INTERNAL_JPEG
    -DUSE_LOCAL_HEADERS -DUSE_FILE32API "-DDEFAULT_BASEDIR=\"\"")
set(prefix "-include;${CMAKE_CURRENT_LIST_DIR}/port/ef_prefix.h")
set_source_files_properties(${engine} PROPERTIES COMPILE_OPTIONS "-w;-std=gnu11;-ffast-math;-Wno-incompatible-pointer-types;-Wno-int-conversion;-Wno-implicit-int;-Werror=implicit-function-declaration;${defines};${prefix}")
set_source_files_properties(${splines} PROPERTIES COMPILE_OPTIONS "-w;-std=gnu++98;-fpermissive;-fno-exceptions;-fno-rtti;-ffast-math;${defines};${prefix}")
set(use_engine port/ef_modules.c port/rt_ui.c port/ef_small.c port/rt_none.c port/ef_sys.c port/ef_net.c port/ef_snd.c port/ef_input.c port/ef_pad.c port/ef_glimp.c port/ef_tour.c)
set_source_files_properties(${use_engine} PROPERTIES COMPILE_OPTIONS "-Wno-error;${defines};${prefix}")
target_compile_definitions(${COMPONENT_LIB} PRIVATE NDEBUG EF_CODE_KB=${EF_CODE_KB} EF_DATA_GAME_KB=${EF_DATA_GAME_KB}
    EF_DATA_CGAME_KB=${EF_DATA_CGAME_KB})
# Reads from the card: port/ef_fastread.c. The panel's refreshes: port/ef_refresh.c.
target_link_libraries(${COMPONENT_LIB} INTERFACE
    "-Wl,--wrap=read,--wrap=sdmmc_read_sectors,--wrap=sdmmc_write_sectors,--wrap=sdmmc_erase_sectors"
    "-Wl,--wrap=dw_gdma_channel_enable_ctrl")

# psram/functions.txt as input sections of psram/psram.ld.in. The project's CMakeLists.txt adds the script to the app's link,
# ahead of ESP-IDF's own, and runs psram/fill_image.py after it.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/psram/functions.txt)
file(STRINGS psram/functions.txt lines REGEX "^[a-z]")
set(EF_CODE_INPUT "")
foreach(line ${lines})
    string(REGEX REPLACE "^.* " "" name "${line}")
    string(REGEX REPLACE " .*$" "" from "${line}")
    if(from STREQUAL "maths")
        set(from "*libc.a:libm_*")
    else()
        set(from "*lib${from}.a:*")
    endif()
    # With the compiler's copies of it (.isra.0, .constprop.0, .part.0)
    string(APPEND EF_CODE_INPUT
        "        ${from}(.text.${name} .text.${name}.isra.* .text.${name}.constprop.* .text.${name}.part.* .rodata.${name})\n")
endforeach()
configure_file(psram/psram.ld.in ${CMAKE_CURRENT_BINARY_DIR}/psram.ld @ONLY)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,-u,ef_code_load" "-Wl,-u,ef_code_image")
set_property(GLOBAL PROPERTY EF_PSRAM_SCRIPT ${CMAKE_CURRENT_BINARY_DIR}/psram.ld)
set_property(GLOBAL PROPERTY EF_PSRAM_FILL ${CMAKE_CURRENT_LIST_DIR}/psram/fill_image.py)
