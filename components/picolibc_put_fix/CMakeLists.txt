# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: MIT
#
# A repair for picolibc's stdio, put in at link time for every file that the
# app writes: see picolibc_put_fix.c. Nothing calls it by name, so -u keeps
# it in the link. Remove this component when ESP-IDF's toolchain has picolibc
# pull request 1375. To check a build: fdopen() in the disassembly of
# application.elf names __wrap___bufio_put.
idf_component_register(SRCS "picolibc_put_fix.c")
if(CONFIG_LIBC_PICOLIBC)
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=__bufio_put" "-u __wrap___bufio_put")
endif()
