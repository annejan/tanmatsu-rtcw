#define _GNU_SOURCE
#include <linux/perf_event.h>
#include <sys/syscall.h>
#include <unistd.h>
// Starts the mission as the briefing's button does, then drives the player by script, for figures that several levels can share.
// RT_START=<frame after the game is up> (default 100: the soldiers need some time before the level's script may speak to them). Frames are counted from there (ef_frame).
// RT_SPOTS=<most>,<frames a view>[,f]: goes to the places where soldiers and items lie at the start and looks in four directions from each;
// f: the soldiers may fight (god mode), without it they do not see the player. A line [view] for each view: triangles, pixels, soldiers drawn.
#include "qcommon/q_shared.h"
#include "qcommon/qcommon.h"
#include "server/server.h"
#include "softgl.h"
_Bool host_playing(void);  // null.c
void host_start(void);
int ef_frame = 0;
int mds_surfs, mds_verts, mds_bones, mds_ents, mds_tags;  // counted in tr_animation.c
static int spots, num, most, each, fight, up;
static struct { vec3_t at; int ai; } spot[400];
// The places come from the map's own list of entities: all soldiers, also those that a script brings in later, then the items.
static void collect(void) {
    int n = 0;
    for (int pass = 0; pass < 2; pass++) {
        char *p = CM_EntityString(), *t;
        while (t = COM_Parse(&p), t[0] == '{') {
            char key[64], class[64] = "", at[64] = "";
            while (t = COM_Parse(&p), t[0] && t[0] != '}') {
                Q_strncpyz(key, t, sizeof key); t = COM_Parse(&p);
                if (!strcmp(key, "classname")) Q_strncpyz(class, t, sizeof class);
                if (!strcmp(key, "origin")) Q_strncpyz(at, t, sizeof at);
            }
            const int ai = !strncmp(class, "ai_", 3) && strcmp(class, "ai_marker") && strcmp(class, "ai_trigger") && strcmp(class, "ai_effect");
            const int item = !strncmp(class, "item_", 5) || !strncmp(class, "weapon_", 7) || !strncmp(class, "ammo_", 5);
            if ((pass ? !item : !ai) || num == 400) continue;
            if (sscanf(at, "%f %f %f", &spot[num].at[0], &spot[num].at[1], &spot[num].at[2]) == 3) spot[num++].ai = ai, n += ai;
        }
        if (num > most) break;
    }
    printf("[spots] %d soldiers, %d items\n", n, num - n);
    if (num > most) {  // spread over the level
        for (int i = 0; i < most; i++) spot[i] = spot[i * num / most];
        num = most;
    }
}
// Instructions (user, all threads of this process: SGL_THREADS=1) since the last picture.
static double instructions(void) {
    static int fd = -2; static unsigned long long last; unsigned long long now = 0;
    if (fd == -2) {
        struct perf_event_attr a; memset(&a, 0, sizeof a);
        a.size = sizeof a, a.type = PERF_TYPE_HARDWARE, a.config = PERF_COUNT_HW_INSTRUCTIONS, a.exclude_kernel = a.exclude_hv = 1;
        fd = syscall(336, &a, 0, -1, -1, 0);
    }
    if (fd < 0 || read(fd, &now, 8) != 8) return -1;
    const double d = (now - last) / 1e6; last = now; return d;
}
double mds_cost_bones, mds_cost_skin;
double mds_now(void) {  // instructions so far, in thousands
    static int fd = -2; unsigned long long now = 0;
    if (!spots) return 0;
    if (fd == -2) {
        struct perf_event_attr a; memset(&a, 0, sizeof a);
        a.size = sizeof a, a.type = PERF_TYPE_HARDWARE, a.config = PERF_COUNT_HW_INSTRUCTIONS, a.exclude_kernel = a.exclude_hv = 1;
        fd = syscall(336, &a, 0, -1, -1, 0);
    }
    return fd >= 0 && read(fd, &now, 8) == 8 ? now / 1e3 : 0;
}
void spots_frame(void) {
    const double cost = instructions();
    if (!host_playing()) return;
    if (++up < (getenv("RT_START") ? atoi(getenv("RT_START")) : 100)) return;
    if (ef_frame++ == 0) {
        if (!getenv("RT_SPOTS")) Cvar_Set("g_playerstart", "1");  // starts the opening scene, which would hold the camera
        host_start();
        printf("[start]\n");
        const char *s = getenv("RT_SPOTS");
        if (s) { char c = 0; sscanf(s, "%d,%d,%c", &most, &each, &c); fight = c == 'f'; spots = 1; Cbuf_AddText("god\n"); if (!fight) Cbuf_AddText("notarget\n"); }
    }
    if (ef_frame < 40) host_start(), Cvar_Set("cg_norender", "0"), Cbuf_AddText("fade 0 0 0 0 0\n");  // the briefing comes back while the level starts
    if (!spots || ef_frame < 60) return;
    if (ef_frame == 60) collect();
    const int t = ef_frame - 60, v = t / each, k = v / 4;
    if (v && t % each == 0) printf("[view] spot %d dir %d tris %u verts %u states %u pixels %u soldiers %d surfaces %d vertices %d bones %d tags %d instructions %.2f dropped %u tagcost %.1f skincost %.1f\n", (v - 1) / 4, (v - 1) % 4, sgl_stats.tris,
        sgl_stats.verts, sgl_stats.states, sgl_stats.pixels, mds_ents, mds_surfs, mds_verts, mds_bones, mds_tags, cost, sgl_stats.dropped, mds_cost_bones, mds_cost_skin);
    mds_cost_bones = mds_cost_skin = 0;
    mds_surfs = mds_verts = mds_bones = mds_ents = mds_tags = 0;
    if (k >= num) { void ef_stats(const char *); ef_stats("end"); void tables_dump(void); tables_dump(); printf("[quit] spots\n"); fflush(stdout); _exit(0); }
    if (t % each == 0) Cbuf_AddText(va("setviewpos %d %d %d %d\n", (int)spot[k].at[0], (int)spot[k].at[1], (int)spot[k].at[2] + 2, v % 4 * 90 + 45));
}
