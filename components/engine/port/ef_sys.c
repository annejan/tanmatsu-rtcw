// SPDX-FileCopyrightText: 2005 id Software, Inc.
// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The system layer, in place of code/sys/sys_main.c, sys_unix.c and con_*.c.
// After tanmatsu-eliteforce port/ef_sys.c. The game code: ef_modules.c.

#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>

#include "qcommon/q_shared.h"
#include "qcommon/qcommon.h"
#include "sys/sys_local.h"

#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ef_port.h"
#include "tpk_crashlog.h"
#include "tpk_start.h"
#include "tpk_sdlog.h"

#define install_path EF_BASE

void  Sys_SetBinaryPath(const char* path) { (void)path; }
char* Sys_BinaryPath(void) { return install_path; }
char* Sys_BinaryPathRelative(const char* r) { (void)r; return install_path; }
char* Sys_DefaultHomePath(void) { return install_path; }
void  Sys_SetDefaultInstallPath(const char* path) { (void)path; }
char* Sys_DefaultBasePath(void) { return install_path; }
char* Sys_DefaultInstallPath(void) { return install_path; }
char* Sys_DefaultAppPath(void) { return install_path; }
char* Sys_SteamPath(void) { return ""; }
char* Sys_GogPath(void) { return ""; }
char* Sys_Cwd(void) { return install_path; }
char* Sys_GetCurrentUser(void) { return "player"; }
char* Sys_GetClipboardData(void) { return NULL; }
char* Sys_ConsoleInput(void) { return NULL; }
void  Sys_RemovePIDFile(const char* g) { (void)g; }
void  Sys_InitPIDFile(const char* g) { (void)g; }
void  Sys_SetEnv(const char* n, const char* v) { (void)n, (void)v; }
void  Sys_GLimpSafeInit(void) {}
void  Sys_GLimpInit(void) {}
void  Sys_DisplaySystemConsole(qboolean show) { (void)show; }
void  Sys_SetErrorText(const char* t) { (void)t; }
FILE* Sys_Mkfifo(const char* p) { (void)p; return NULL; }
qboolean Sys_LowPhysicalMemory(void) { return qfalse; }  // qtrue: smaller textures than picmip says
cpuFeatures_t Sys_GetProcessorFeatures(void) { return 0; }
void  Sys_StartProcess(char* c, qboolean e) { (void)c, (void)e; }
void  Sys_OpenURL(char* u, qboolean e) { (void)u, (void)e; }
int   Sys_GetHighQualityCPU(void) { return 0; }  // 1: larger pictures in the menus
dialogResult_t Sys_Dialog(dialogType_t type, const char* message, const char* title) {
    (void)type;
    tpk_sdlog_printf("%s: %s\n", title, message);
    return DR_OK;
}
unsigned int CON_LogSize(void) { return 0; }
unsigned int CON_LogWrite(const char* in) { (void)in; return 0; }
unsigned int CON_LogRead(char* out, unsigned int size) { (void)out, (void)size; return 0; }

int Sys_Milliseconds(void) { return (int)(esp_timer_get_time() / 1000); }
void Sys_Sleep(int msec) {
    if (msec > 0) vTaskDelay(pdMS_TO_TICKS(msec) ? pdMS_TO_TICKS(msec) : 1);
}
qboolean Sys_RandomBytes(byte* string, int len) {
    esp_fill_random(string, len);
    return qtrue;
}

void Sys_Print(const char* msg) {
    // Without the colours (^1).
    char   line[512];
    size_t n = 0;
    for (; *msg && n < sizeof line - 1; msg++) {
        if (Q_IsColorString(msg)) msg++;
        else line[n++] = *msg;
    }
    line[n] = '\0';
    tpk_sdlog_printf("%s", line);
    tpk_crashlog_progress();  // a map that loads prints as it goes
}

void Sys_Init(void) {
    Cmd_AddCommand("in_restart", IN_Restart);
    Cvar_Set("arch", OS_STRING " " ARCH_STRING);
    Cvar_Set("username", Sys_GetCurrentUser());
}

void Sys_Quit(void) {
    tpk_sdlog_printf("Sys_Quit\n");
    ef_leave();
    for (;;) vTaskDelay(portMAX_DELAY);
}

void Sys_Error(const char* error, ...) {
    static char text[1024];
    va_list     ap;
    va_start(ap, error);
    Q_vsnprintf(text, sizeof text, error, ap);
    va_end(ap);
    tpk_sdlog_printf("Sys_Error: %s\n", text);
    ef_fatal(text);
    for (;;) vTaskDelay(portMAX_DELAY);
}

// --- files ------------------------------------------------------------------

const char* Sys_Basename(char* path) {
    const char* s = strrchr(path, '/');
    return s ? s + 1 : path;
}
const char* Sys_Dirname(char* path) {
    static char dir[MAX_OSPATH];
    Q_strncpyz(dir, path, sizeof dir);
    char* s = strrchr(dir, '/');
    if (s) *s = '\0';
    return dir;
}
FILE* Sys_FOpen(const char* path, const char* mode) {
    struct stat st;
    if (!stat(path, &st) && S_ISDIR(st.st_mode)) return NULL;
    return fopen(path, mode);
}
qboolean Sys_Mkdir(const char* path) { return mkdir(path, 0777) == 0 || errno == EEXIST; }

#define MAX_FOUND_FILES 0x1000

static void add(char** list, int* n, const char* name) {
    if (*n < MAX_FOUND_FILES - 1) list[(*n)++] = CopyString(name);
}

static void list_filtered(const char* base, const char* sub, char* filter, char** list, int* n) {
    char path[MAX_OSPATH], name[MAX_OSPATH];
    Com_sprintf(path, sizeof path, *sub ? "%s/%s" : "%s", base, sub);
    DIR* d = opendir(path);
    if (!d) return;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        Com_sprintf(name, sizeof name, *sub ? "%s/%s" : "%s%s", *sub ? sub : "", e->d_name);
        if (e->d_type == DT_DIR && strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) {
            list_filtered(base, name, filter, list, n);
        }
        if (Com_FilterPath(filter, name, qfalse)) add(list, n, name);
    }
    closedir(d);
}

static int by_name(const void* a, const void* b) { return Q_stricmp(*(char* const*)a, *(char* const*)b); }

char** Sys_ListFiles(const char* directory, const char* extension, char* filter, int* numfiles, qboolean wantsubs) {
    static char* found[MAX_FOUND_FILES];
    int          n = 0;
    *numfiles = 0;
    if (filter) {
        list_filtered(directory, "", filter, found, &n);
    } else {
        if (!extension) extension = "";
        if (extension[0] == '/' && extension[1] == 0) extension = "", wantsubs = qtrue;
        const size_t el  = strlen(extension);
        DIR*         dir = opendir(directory);
        if (!dir) return NULL;
        struct dirent* e;
        while ((e = readdir(dir)) != NULL) {
            const bool sub = e->d_type == DT_DIR;
            if ((wantsubs != qfalse) != sub || !strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            const size_t l = strlen(e->d_name);
            if (el && (l < el || Q_stricmp(e->d_name + l - el, extension))) continue;
            add(found, &n, e->d_name);
        }
        closedir(dir);
    }
    if (!n) return NULL;
    qsort(found, n, sizeof found[0], by_name);
    char** out = Z_Malloc((n + 1) * sizeof *out);
    memcpy(out, found, n * sizeof *out);
    out[n]    = NULL;
    *numfiles = n;
    return out;
}
void Sys_FreeFileList(char** list) {
    if (!list) return;
    for (int i = 0; list[i]; i++) Z_Free(list[i]);
    Z_Free(list);
}

// Com_WriteCDKey() calls it; FAT has no permissions.
mode_t umask(mode_t mask) { return mask; }

// --- the main loop ----------------------------------------------------------


// What the engine has for other platforms, and the badge does not
char* Sys_GetDLLName(const char* name) {  // vm.c does not use it: the modules are in the app
    static char file[64];
    Com_sprintf(file, sizeof file, "%s" DLL_EXT, name);
    return file;
}
qboolean Sys_DllExtension(const char* name) {
    const char* dot = strrchr(name, '.');
    return dot != NULL && !Q_stricmp(dot, DLL_EXT);
}
// The counts of host/stats.c
void ef_hunk(int size, void* who) { (void)size, (void)who; }
void ef_hunk_clear(void) {}
void ef_pool(long size) { (void)size; }
void ef_zone(int size, void* who) { (void)size, (void)who; }
void ef_hunk_total(int total) { (void)total; }
void rt_heap_figures(unsigned* left, unsigned* largest, unsigned* least) {
    ef_heap_figures(left, largest, least);
}
void rt_heap_map(const char* why) {
#ifndef EF_RELEASE  // the walk has the interrupts off
    if (!strcmp(why, "the last level")) ef_heap_tell(why);
#else
    (void)why;
#endif
}
void* ef_zmalloc(int size, void* who) { return (void)who, malloc(size); }
void ef_zfree(void* p) {
    if (p && !ef_small_free(p)) free(p);
}
// For softgl's plat_tanmatsu.c, which keeps memory free for what a level still loads after its textures: that is not known here,
// and the most of each level is counted on the PC.
int Hunk_HeapNeed(void) { return 0; }
void ef_run(const char* command_line) {
    static char line[MAX_STRING_CHARS];  // Com_ParseCommandLine() writes in it
    Q_strncpyz(line, command_line, sizeof line);
    Com_Init(line);
    NET_Init();
    tpk_start_step_limit("first picture", 45);  // the menu, the film, or a level from args.txt; a level took up to 14.1 s on the badge
    for (;;) {
        tpk_crashlog_progress();
        Com_Frame();
    }
}
