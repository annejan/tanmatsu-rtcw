# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-2.0-or-later
#
# One of the game's two modules (qagame, cgame) as a component. On a PC each is a library of its own; here both are in the app.
# They share names with each other and with the engine, so each is linked into one object (ld -r) in which every name is
# local but the entry points, which get the module's name in front, and the ends of its data (module.ld.in).
# port/ef_modules.c uses those to load the module as dlopen() would, with its variables as at the start.
# After tanmatsu-eliteforce components/engine/module.cmake.
set(EF_ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(RT_CODE ${EF_ROOT}/work/code)
macro(ef_module name sources defines)
    if(CMAKE_BUILD_EARLY_EXPANSION)
        idf_component_register()
        return()
    endif()
    set(E ${EF_ROOT}/components/engine)
    idf_component_register(SRCS ${sources} PRIV_INCLUDE_DIRS ${RT_CODE})
    target_compile_options(${COMPONENT_LIB} PRIVATE -w -Os -std=gnu11 -fsigned-char -fno-strict-aliasing -fno-math-errno -fno-trapping-math
        -fsingle-precision-constant -fno-stack-protector -Wno-incompatible-pointer-types -Wno-int-conversion -Wno-implicit-int
        "SHELL:-include ${E}/port/ef_prefix.h")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE NDEBUG CUT ${defines})
    set(MODULE ${name})
    configure_file(${E}/module.ld.in ${CMAKE_CURRENT_BINARY_DIR}/module.ld @ONLY)
    set(all ${CMAKE_CURRENT_BINARY_DIR}/${name}_all.o)
    set(one ${CMAKE_CURRENT_BINARY_DIR}/${name}.o)
    set(names)
    foreach(n ${ARGN})
        list(APPEND names --redefine-sym ${n}=ef_${name}_${n} --keep-global-symbol=ef_${name}_${n})
    endforeach()
    foreach(n bss_start bss_end)
        list(APPEND names --keep-global-symbol=ef_${name}_${n})
    endforeach()
    # The library archive goes in whole, and comes out as one object.
    add_custom_command(TARGET ${COMPONENT_LIB} POST_BUILD
        COMMAND ${CMAKE_LINKER} -r -T ${CMAKE_CURRENT_BINARY_DIR}/module.ld
                --whole-archive $<TARGET_FILE:${COMPONENT_LIB}> -o ${all}
        COMMAND ${CMAKE_OBJCOPY} ${names} ${all} ${one}
        COMMAND ${CMAKE_COMMAND} -E rm -f $<TARGET_FILE:${COMPONENT_LIB}>
        COMMAND ${CMAKE_AR} rcs $<TARGET_FILE:${COMPONENT_LIB}> ${one}
        COMMENT "Hiding the names of ${name}"
        VERBATIM)
endmacro()
