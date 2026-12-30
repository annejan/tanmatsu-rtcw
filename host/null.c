// From tanmatsu-eliteforce, host/null.c (99c8a7b).
// The platform for the scout's PC build: no window, no input, sound mixed and thrown away.
#include <dirent.h>
#include <sys/resource.h>
#include <dlfcn.h>
#include <unistd.h>
#include <execinfo.h>
#include "qcommon/q_shared.h"
#include "qcommon/qcommon.h"
#include "client/client.h"
#include "client/snd_local.h"
#include <signal.h>
#include "ef_port.h"
#define dlopen dlopen
static char bin[MAX_OSPATH] = ".";
char *Sys_BinaryPath(void) { return bin; }
char *Sys_DefaultInstallPath(void) { return bin; }
char *Sys_DefaultAppPath(void) { return bin; }
char *Sys_ConsoleInput(void) { return NULL; }
char *Sys_GetClipboardData(void) { return NULL; }
void  Sys_InitPIDFile(const char *g) {}
void  Sys_RemovePIDFile(const char *g) {}
int   Sys_FileTime(char *p) { return 0; }
void  Sys_PlatformQuitToLauncher(void) {}
cpuFeatures_t Sys_GetProcessorFeatures(void) { return 0; }
void  Sys_Init(void) { Cvar_Set("arch", "null"); Cvar_Set("username", "player"); }
void  Sys_Print(const char *m) {
    for (; *m; m++) if (Q_IsColorString(m)) m++; else putchar(*m);
}
void  Sys_Quit(void) { printf("Sys_Quit\n"); fflush(stdout); _exit(0); }
void  Sys_Error(const char *f, ...) {
    va_list a; va_start(a, f); printf("Sys_Error: "); vprintf(f, a); va_end(a);
    printf("\n"); fflush(stdout); _exit(3);
}
void Sys_SigHandler(int s) {
    void *b[40]; int n = backtrace(b, 40);
    printf("SIGNAL %d\n", s); fflush(stdout);
    backtrace_symbols_fd(b, n, 1); _exit(4);
}
void *Sys_LoadDll(const char *n, qboolean u) { char p[MAX_OSPATH]; snprintf(p, sizeof p, "%s/%s", bin, n); return dlopen(p, RTLD_NOW); }
void  Sys_UnloadDll(void *h) { if (h && h != (void *)rt_ui_main) dlclose(h); }
void *Sys_LoadGameDll(const char *n, vmMainProc *e, intptr_t (*s)(intptr_t, ...)) {
    if ((getenv("EF_TOUR") || getenv("RT_UI")) && strstr(n, "ui.sp")) return *e = (vmMainProc)rt_ui_main, (void *)rt_ui_main;
    void *h = dlopen(n, RTLD_NOW);
    if (!h) { printf("[dll] %s\n", dlerror()); return NULL; }
    void (*entry)(intptr_t (*)(intptr_t, ...)) = dlsym(h, "dllEntry");
    *e = dlsym(h, "vmMain");
    printf("[dll] %s\n", n);
    entry(s);
    return h;
}
qboolean S_AL_Init(soundInterface_t *si) { return qfalse; }
void IN_Init(void *w) {}
void IN_Shutdown(void) {}
void IN_Restart(void) {}
// EF_KEYS="300 DOWNARROW,330 ENTER": presses these keys at these frames. EF_CMD="400 cmd args;500 cmd".
void ef_frame_hook(int frame);
void ef_host_quit(void) { fflush(stdout); _exit(0); }
#include "sample.h"
// CG=1,2,<file>: a load instead of pictures. ef_load_phase() asks here; the count is in thousands of instructions.
int rt_load_count(int part) {
    static int on = -1;
    if (on < 0) on = getenv("CG") && !strncmp(getenv("CG"), "1,2,", 4);
    if (!on) return 0;
    if (part == 0 && count_fd < 0) sample_frame(1);
    if (part == 1 && !game_to) {
        FILE *mf = fopen("/proc/self/maps", "r"); char ml[600];
        while (mf && fgets(ml, sizeof ml, mf)) if (strstr(ml, "cgame") && strstr(ml, "r-xp")) sscanf(ml, "%x-%x", &game_from, &game_to);
        if (mf) fclose(mf);
    }
    if (part == 1 && num_hits < 400000) hits[num_hits++] = 1;  // a mark between the phases
    if (part == 2) sample_frame(2);
    return (int)(count_now() / 1000);
}
void pose_frame(void);
void lines_frame(int frame);
extern int ef_frame;  // spots.c: from the start of play
void spots_frame(void);
int  ef_volume(int percent) { static int v = 50; if (percent >= 0) v = percent; return v; }
_Bool views_frame(void);  // views.c
_Bool host_playing(void) { return clc.state == CA_ACTIVE; }
void host_start(void) { VM_Call(uivm, UI_SET_ACTIVE_MENU, UIMENU_NONE); Key_SetCatcher(0); }
extern int r_shotLightsDrawn;  // tr_scene.c
void IN_Frame(void) {
    static int frame, held;
    static const char *next, *cmd;
    static int tour = -1;  // EF_TOUR=<file>: the badge's run by itself, with its empty menus
    if (tour < 0) tour = ef_tour_read();
    if (tour) rt_ui_frame(), ef_tour_frame(), ef_pad_frame();
    else if (getenv("RT_UI")) rt_ui_frame();  // our menus as a player starts them, without a script
    else if (!views_frame()) spots_frame();
    pose_frame();
    frame = ef_frame - 1;
    if (++frame == 1) next = getenv("EF_KEYS"), cmd = getenv("EF_CMD");
    if (held) Com_QueueEvent(0, SE_KEY, held, 0, 0, NULL);
    held = 0;
    int at; char name[32], line[256];
    if (next && *next && sscanf(next, "%d %31[^,]", &at, name) == 2 && frame >= at) {
        held = Key_StringToKeynum(name);
        printf("[key] %d %s\n", frame, name);
        Com_QueueEvent(0, SE_KEY, held, 1, 0, NULL);
        next = strchr(next, ','); if (next) next++;
    }
    while (cmd && *cmd && sscanf(cmd, "%d %255[^;]", &at, line) == 2 && frame >= at) {
        printf("[cmd] %d %s\n", frame, line);
        Cbuf_AddText(line); Cbuf_AddText("\n");
        cmd = strchr(cmd, ';'); if (cmd) cmd++;
    }
    if (getenv("RT_SLOW")) {  // RT_SLOW=<ms>,<ms>: a picture takes so long, and so much more with lights
        static int ms, more; if (!ms) sscanf(getenv("RT_SLOW"), "%d,%d", &ms, &more);
        usleep(1000 * (ms + (r_shotLightsDrawn ? more : 0)));
    }
    ef_frame_hook(frame);
    sample_frame(frame);
    lines_frame(frame);
#ifdef EF_CALLS
    void calls_frame(int frame);
    calls_frame(tour ? cls.framecount : frame);  // ef_frame stands still in a tour
#endif
}
// sound: 22050 Hz stereo, taken at real time's pace and thrown away
static byte ring[16384 * 2];
long ef_host_heard;  // samples written to RT_PCM
qboolean SNDDMA_Init(void) {
    dma.channels = 2, dma.samples = 16384, dma.submission_chunk = 1, dma.samplebits = 16, dma.speed = 22050;
    dma.fullsamples = dma.samples / dma.channels;
    dma.buffer = ring;
    return !getenv("EF_NOSOUND");
}
// RT_SOUND=<ms>: a picture takes this long, as on the badge, and each second of that a line tells what the sounds read from the card.
int  SNDDMA_GetDMAPos(void) {
    static int ms = -1, last, most_reads, most_loops, sum_loops, pictures, reads, bytes, seconds;
    if (ms < 0) ms = getenv("RT_SOUND") ? atoi(getenv("RT_SOUND")) : 0;
    if (!ms) {
        const int   pos = (int)((int64_t)Sys_Milliseconds() * 22050 / 1000 * 2) & 16382;
        static int  was;
        static FILE *out;  // RT_PCM=<file>: what is heard, 22050 Hz, 16 bits, stereo
        if (getenv("RT_PCM") && (out || (out = fopen(getenv("RT_PCM"), "wb"))))
            for (; was != pos; was = (was + 1) & 16383) fwrite(ring + was * 2, 2, 1, out), ef_host_heard++;
        return pos;
    }
    if (cls.framecount != last && clc.state == CA_ACTIVE) {
        static int r0;
        int loops = 0;
        for (int i = 0; i < numLoopChannels; i++) loops += loop_channels[i].leftvol || loop_channels[i].rightvol;
        last = cls.framecount, pictures++, sum_loops += loops;
        if (loops > most_loops) most_loops = loops;
        if (s_cacheStats.reads - r0 > most_reads && seconds) most_reads = s_cacheStats.reads - r0;
        r0 = s_cacheStats.reads;
        if (pictures * ms >= 1000) {
            printf("[sound] second %d: %d loops (most %d), %d reads, %d KB, most reads in a picture %d\n", ++seconds, sum_loops / pictures, most_loops, s_cacheStats.reads - reads,
                   (s_cacheStats.bytes - bytes) / 1024, most_reads);
            reads = s_cacheStats.reads, bytes = s_cacheStats.bytes, pictures = sum_loops = most_loops = most_reads = 0;
        }
    }
    return (int)((int64_t)cls.framecount * ms * 22050 / 1000 * 2) & 16383;
}
void SNDDMA_Shutdown(void) {}
void SNDDMA_BeginPainting(void) {}
void SNDDMA_Submit(void) {}
void SNDDMA_StartCapture(void) {}
int  SNDDMA_AvailableCaptureSamples(void) { return 0; }
void SNDDMA_Capture(int s, byte *d) {}
void SNDDMA_StopCapture(void) {}
void SNDDMA_MasterGain(float v) {}
// The figures of the badge's sound (ef_snd.c): the PC has only the longest look after it.
extern uint32_t ef_sound_longest_us;
static int speaker = 100;
void ef_sound_start(void) { ef_sound_longest_us = 0; }
void ef_sound_report(const char *part) { printf("AUTORUN %s: sound: the longest look after it %.1f ms\n", part, ef_sound_longest_us / 1000.); }
int  ef_sound_volume(int percent) { return percent < 0 ? speaker : (speaker = percent); }
// The badge's limit for open files (main.c mounts the card with 32, and the log has one of them), with the PC's two sockets on top
static void open_files(void) {
    int n = 0; DIR *d = opendir("/proc/self/fd");
    while (d && readdir(d)) n++;
    if (d) closedir(d), n -= 3;  // ".", ".." and the folder itself
    const struct rlimit most = {n + 31 + 2, n + 31 + 2};
    setrlimit(RLIMIT_NOFILE, &most);
}
int main(int argc, char **argv) {
    open_files();
    static char line[MAX_STRING_CHARS];
    Q_strncpyz(bin, Sys_Dirname(strdup(argv[0])), sizeof bin);
    for (int n = 1; n < argc; n++) {
        const char *q = strchr(argv[n], ' ') ? "\"" : "";
        Q_strcat(line, sizeof line, q); Q_strcat(line, sizeof line, argv[n]); Q_strcat(line, sizeof line, q); Q_strcat(line, sizeof line, " ");
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    Com_Init(line);
    NET_Init();
    signal(SIGSEGV, Sys_SigHandler); signal(SIGFPE, Sys_SigHandler); signal(SIGABRT, Sys_SigHandler); signal(SIGILL, Sys_SigHandler);
    signal(SIGALRM, Sys_SigHandler); if (getenv("RT_ALARM")) alarm(atoi(getenv("RT_ALARM")));  // says where it hangs
    for (;;) Com_Frame();
}
