// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// RT_VIEWS="x y z yaw;x y z yaw;...": pictures from given places, and the end. RT_VIEWS_CMD: console commands before the first one. The same file,
// with VIEWS_REF, can go into cl_main.c of the original engine on a PC, so that both draw the same views. No script of the level runs, and the
// soldiers stand still.
#include "client/client.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef VIEWS_REF
static void shot(const char *n) { Cbuf_AddText(va("screenshot %s\n", n)); }
#else
void ef_host_shot(const char *name);
static void shot(const char *n) { ef_host_shot(n); }
#endif
_Bool views_frame(void) {
    static const char *at; static int asked, n, up;
    if (!asked) asked = 1, at = getenv("RT_VIEWS");
    if (!at) return 0;
    if (clc.state != CA_ACTIVE) return 1;
    if (++up < 60) {
        VM_Call(uivm, UI_SET_ACTIVE_MENU, UIMENU_NONE); Key_SetCatcher(0); Cvar_Set("cg_norender", "0"); Cbuf_AddText("fade 0 0 0 0 0\n");
        if (up == 20) Cbuf_AddText("god\nnotarget\nnoclip\ncg_draw2D 0\ncg_drawGun 0\n"), Cbuf_AddText(getenv("RT_VIEWS_CMD") ? getenv("RT_VIEWS_CMD") : ""), Cbuf_AddText("\n");
        return 1;
    }
    const int t = up - 60;
    if (t % 20 == 0) {
        float p[4] = {0};
        if (!at[0] || sscanf(at, "%f %f %f %f", p, p + 1, p + 2, p + 3) != 4) { Cbuf_AddText("quit\n"); at = ""; up = 1000001; return 1; }
        Cbuf_AddText(va("setviewpos %d %d %d %d\n", (int)p[0], (int)p[1], (int)p[2], (int)p[3]));
        at = strchr(at, ';') ? strchr(at, ';') + 1 : "";
    }
#ifdef SGL_PATHS
    extern const char *sgl_dump_next;
    static char name[64];
    if (t % 20 == 14) snprintf(name, sizeof name, "%s_%d", getenv("RT_VIEWS_NAME") ? getenv("RT_VIEWS_NAME") : "view", n), sgl_dump_next = name;
#endif
    if (t % 20 == 15) shot(va("%s_%d", getenv("RT_VIEWS_NAME") ? getenv("RT_VIEWS_NAME") : "view", n++));
    return 1;
}
