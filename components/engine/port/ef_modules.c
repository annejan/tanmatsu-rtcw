// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The game's two modules (qagame and cgame), linked into the app, and rt_ui.c for the third. The game counts on a fresh image
// after each load: its variables get their start values. After tanmatsu-eliteforce.
#include <stdbool.h>
#include <string.h>

#include "qcommon/q_shared.h"
#include "qcommon/qcommon.h"
#include "ef_port.h"

typedef intptr_t (*syscall_t)(intptr_t, ...);
#define MODULE(m)                                                   \
    extern char       ef_##m##_bss_start[], ef_##m##_bss_end[];     \
    extern char       ef_data_##m##_area[], _ef_data_##m##_end[];   \
    extern const char ef_data_##m##_image[];                        \
    intptr_t          ef_##m##_vmMain(int command, ...);            \
    void              ef_##m##_dllEntry(syscall_t call);
MODULE(game)
MODULE(cgame)
#define START(m)                                                                             \
    memset(ef_##m##_bss_start, 0, ef_##m##_bss_end - ef_##m##_bss_start);                    \
    memcpy(ef_data_##m##_area, ef_data_##m##_image, _ef_data_##m##_end - ef_data_##m##_area); \
    ef_##m##_dllEntry(call);                                                                 \
    *entry = (vmMainProc)ef_##m##_vmMain

void* QDECL Sys_LoadGameDll(const char* name, vmMainProc* entry, syscall_t call) {
    if (strstr(name, "qagame") != NULL) {
        START(game);
    } else if (strstr(name, "cgame") != NULL) {
        START(cgame);
    } else if (strstr(name, "ui") != NULL) {
        *entry = (vmMainProc)rt_ui_main;
    } else {
        return NULL;
    }
    return (void*)*entry;
}
void Sys_UnloadDll(void* handle) { (void)handle; }
