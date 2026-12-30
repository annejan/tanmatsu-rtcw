// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The menus, in place of the game's own module: that needs 2.25 MB of tables, which no level leaves free, and its text is made
// for 640x480. These are lists in the 8x16 letters of the console, over the game's own pictures, and need no memory of their
// own. All works with the keys alone, with a gamepad alone (ef_pad.c makes keys of it) and with a mouse.
//
// The texts of the briefing, the notebook and the papers that lie about come from the game's own menu files (rt_ui_text).
#include <stdarg.h>
#include <ctype.h>
#include <stdlib.h>
#include "client/client.h"
#include "ef_port.h"

#define W 400
#define H 240
#define ROW 17
#define ROWS 10                // of a list on the screen
#define TOP 48                 // of the first row
#define COLUMNS 47             // of a text
#define SOLDIERS_FIRST 60      // pictures: the level's script speaks to the soldiers, who must have thought once by then
#define KEYS_VERSION 1
#define FILM "wolfintro.roq"        // in main/video: tools/convert.py, the part "film"

enum { NONE, MAIN, INGAME, SKILL, LOAD, SAVE, CONTROLS, SOUND, SURE_END, SURE_LEAVE, TEXT, START, MESSAGE };
enum { GO, BACK, NEW_GAME, LOAD_SLOT, SAVE_SLOT, SLIDER, BIND, INVERT, DEFAULTS, END_GAME, LEAVE, CONTINUE, NOTEBOOK, LAST_SAVE, FILM_ROW, FOG_ROW };

typedef struct {
    char  label[40], right[28];
    short act, arg;
} item_t;
static item_t items[48];
static int    num_items, screen;
static int    chosen[MESSAGE + 1], first[MESSAGE + 1];
static bool   binding;                            // the next key is for the chosen row
static float  mouse_x = W / 2, mouse_y = H / 2;
static int    mouse_seen;                         // cls.realtime of the last movement
static int    start_count;                        // pictures since the level was ready; 0: no level waits for its start
static char   told[48];                           // the line at the bottom
static int    told_until;
static char  *text;                               // of TEXT and START, wrapped: malloc()
static int    text_lines, text_top;
static char   title[40];
static bool   film;                               // it is on the card
static bool   loads;                              // a saved game: the title if there is an error

static const vec4_t WHITE = {1, 1, 1, 1}, GOLD = {1, .8f, .3f, 1}, GREY = {.62f, .62f, .6f, 1}, DARK = {0, 0, 0, .72f}, BAR = {.55f, .12f, .06f, .85f};

typedef struct { const char *name, *command; } action_t;
static const action_t actions[] = {
    {"Forward", "+forward"}, {"Back", "+back"}, {"Step left", "+moveleft"}, {"Step right", "+moveright"}, {"Turn left", "+left"}, {"Turn right", "+right"},
    {"Look up", "+lookup"}, {"Look down", "+lookdown"}, {"Fire", "+attack"}, {"Other way to fire", "weapalt"}, {"Reload", "+reload"}, {"Aim, telescope", "+zoom"},
    {"Use, open, take", "+activate"}, {"Kick", "+kick"}, {"Jump", "+moveup"}, {"Crouch", "+movedown"}, {"Run", "+sprint"}, {"Lean left", "+leanleft"},
    {"Lean right", "+leanright"}, {"Next weapon", "weapnext"}, {"Last weapon", "weapprev"}, {"Use the thing", "+useitem"}, {"Next thing", "itemnext"},
    {"Last thing", "itemprev"}, {"Notebook", "notebook"}, {"Quick save", "savegame quick"}, {"Quick load", "loadgame quick"}};
#define ACTIONS ((int)(sizeof actions / sizeof actions[0]))

// The game's own keys where the badge has them; the arrows look around, as there may be no mouse.
static const char default_keys[] =
    "unbindall\nbind w +forward\nbind s +back\nbind a +moveleft\nbind d +moveright\nbind UPARROW +lookup\nbind DOWNARROW +lookdown\nbind LEFTARROW +left\nbind RIGHTARROW +right\n"
    "bind SPACE +moveup\nbind c +movedown\nbind SHIFT +sprint\nbind CTRL +attack\nbind ENTER +attack\nbind ALT weapalt\nbind z weapalt\nbind r +reload\nbind b +zoom\n"
    "bind f +activate\nbind x +kick\nbind g +kick\nbind q +leanleft\nbind e +leanright\nbind [ weapprev\nbind ] weapnext\nbind TAB weapnext\n"
    "bind ' +useitem\nbind , itemprev\nbind . itemnext\nbind n notebook\nbind v centerview\nbind F2 \"savegame quick\"\nbind F3 \"loadgame quick\"\nbind F5 \"savegame quick\"\nbind F9 \"loadgame quick\"\n"
    "bind MOUSE1 +attack\nbind MOUSE2 +activate\nbind MOUSE3 weapalt\nbind MWHEELUP weapprev\nbind MWHEELDOWN weapnext\n";
static const char default_pad[] =
    "bind PAD0_RIGHTTRIGGER +attack\nbind PAD0_LEFTTRIGGER +zoom\nbind PAD0_LEFTSHOULDER weapprev\nbind PAD0_RIGHTSHOULDER weapnext\nbind PAD0_A +moveup\nbind PAD0_B +movedown\n"
    "bind PAD0_X +activate\nbind PAD0_Y +reload\nbind PAD0_BACK notebook\nbind PAD0_LEFTSTICK_CLICK +sprint\nbind PAD0_RIGHTSTICK_CLICK +kick\nbind PAD0_DPAD_UP weapalt\n"
    "bind PAD0_DPAD_DOWN +useitem\nbind PAD0_DPAD_LEFT itemprev\nbind PAD0_DPAD_RIGHT itemnext\n"
    "seta cl_run 1\nseta cl_yawspeed 160\nseta cl_pitchspeed 100\nseta sensitivity 5\nseta m_pitch 0.022\nseta cl_freelook 1\n"
    "seta j_yaw -0.0075\nseta j_pitch 0.0045\nseta j_forward -0.0045\nseta j_side 0.0045\nseta cg_autoswitch 2\n";

static void set_default_keys(void) {
    for (int i = 0; i <= 9; i++) Cbuf_AddText(i ? va("bind %d \"weaponbank %d\"\n", i, i) : default_keys);
    Cbuf_AddText("bind 0 \"weaponbank 10\"\n");
    Cbuf_AddText(default_pad);
    Cbuf_AddText(va("seta rt_keys %d\n", KEYS_VERSION));
}

// --- drawing ---------------------------------------------------------------------------------------------------------------

static void put(float x, float y, float w, float h, const char* s, const vec4_t color) {
    re.SetColor(color);
    for (; *s; s++, x += w) {
        const int c = (unsigned char)*s;
        if (c > ' ') re.DrawStretchPic(x, y, w, h, (c & 15) / 16.f, (c >> 4) / 16.f, ((c & 15) + 1) / 16.f, ((c >> 4) + 1) / 16.f, cls.charSetShader);
    }
}
static void box(float x, float y, float w, float h, const vec4_t color) {
    re.SetColor(color);
    re.DrawStretchPic(x, y, w, h, 0, 0, 0, 0, cls.whiteShader);
}
static void picture(const char* name, float x, float y, float w, float h, float light) {
    const vec4_t    c = {light, light, light, 1};
    const qhandle_t s = re.RegisterShaderNoMip(name);
    if (!s) return;
    re.SetColor(c);
    re.DrawStretchPic(x, y, w, h, 0, 0, 1, 1, s);
}

// --- texts from the game's menu files --------------------------------------------------------------------------------------

static void add_text(char** to, const char* s) {
    const size_t had = *to ? strlen(*to) : 0;
    char*        n   = realloc(*to, had + strlen(s) + 3);
    if (!n) return;
    *to = n;
    strcpy(n + had, s), strcat(n + had, "\n");
}
// All texts of the items of a menu file whose block has this word (a level, a paper). An item stands in some files twice.
static char* menu_texts(const char* file, const char* word) {
    char *buf = NULL, *all = NULL, last[MAX_QPATH] = "";
    if (FS_ReadFile(file, (void**)&buf) <= 0 || !buf) return NULL;
    for (char* p = strstr(buf, "itemDef"); p;) {
        char* next = strstr(p + 7, "itemDef");
        if (next) *next = '\0';
        for (char* c = p; (c = strstr(c, "//"));) while (*c && *c != '\n') *c++ = ' ';
        const char* found = word[0] ? strstr(p, word) : p;
        // A whole word: escape1 is not escape10.
        if (found && (!word[0] || !(isalnum((unsigned char)found[strlen(word)]) || found[strlen(word)] == '_'))) {
            char* f = strstr(p, "textfile");
            if (f && (f = strchr(f, '"'))) {
                char name[MAX_QPATH], *file_text = NULL;
                Q_strncpyz(name, f + 1, sizeof name);
                name[strcspn(name, "\"")] = '\0';
                if (Q_stricmp(name, last) && FS_ReadFile(name, (void**)&file_text) > 0) add_text(&all, file_text);
                if (file_text) FS_FreeFile(file_text);
                Q_strncpyz(last, name, sizeof last);
            }
        }
        if (next) *next = 'i';
        p = next;
    }
    FS_FreeFile(buf);
    return all;
}

// Without colours, with lines of at most COLUMNS letters, and at most one empty line in a row.
static void wrap(char* from) {
    free(text);
    text = NULL, text_lines = text_top = 0;
    if (!from) return;
    char* to = malloc(2 * strlen(from) + 2);
    if (to) {
        char *o = to, *line = to;
        for (const char* p = from; *p;) {
            if (*p == '\r') { p++; continue; }
            if (*p == '^' && p[1]) { p += 2; continue; }
            if (*p == '\t') { *o++ = ' ', p++; continue; }
            if (*p == '\n' || *p == '\\') {
                p += *p == '\\' && p[1] ? 2 : 1;
                while (o > line && o[-1] == ' ') o--;
                if (o == line && (line == to || (line - to > 1 && line[-2] == '\n'))) continue;
                *o++ = '\n', line = o;
                while (*p == ' ') p++;
                continue;
            }
            if (*p == ' ' && (o == line || o[-1] == ' ')) { p++; continue; }
            *o++ = *p++;
            if (o - line > COLUMNS) {
                char* cut = o - 1;
                while (cut > line && *cut != ' ') cut--;
                if (cut > line) *cut = '\n', line = cut + 1;
                else { const char c = o[-1]; o[-1] = '\n', *o++ = c, line = o - 1; }
            }
        }
        *o = '\0';
        for (o = to; *o; o++) text_lines += *o == '\n';
        text = to;
    }
    free(from);
}

static void draw_text(int top, int rows) {
    const char* p = text ? text : "";
    for (int i = 0; i < text_top && *p; i++) p = strchr(p, '\n') + 1;
    for (int i = 0; i < rows && *p; i++) {
        char line[COLUMNS + 4];
        int  n = strcspn(p, "\n");
        Q_strncpyz(line, p, MIN(n + 1, (int)sizeof line));
        put(12, top + i * 16, 8, 16, line, WHITE);
        p += n + (p[n] == '\n');
    }
    if (text_top > 0) put(W - 12, top, 8, 16, "^", GOLD);
    if (text_top + rows < text_lines) put(W - 12, top + (rows - 1) * 16, 8, 16, "v", GOLD);
}

// --- the saved games -------------------------------------------------------------------------------------------------------

#define SLOTS 10  // "quick", then 1 to 9
static struct { bool there; char map[20], info[20]; } slots[SLOTS];
static bool can_continue;  // the game's own last save is there and whole
static const char* slot_file(int i) { return i ? va("slot%d", i) : "quick"; }

static bool save_head(const char* name, char* map, int map_size, char* info, int info_size) {
    struct { int version; char map[MAX_QPATH]; int time, played, episode, length; } h;  // G_SaveGame()
    char         s[256] = "";
    fileHandle_t f;
    const long   size = FS_FOpenFileRead(va("save/%s.svg", name), &f, qtrue);
    map[0] = 0;
    if (!f) return false;
    Q_strncpyz(map, "(damaged)", map_size);
    const bool ok = size > (long)sizeof h && FS_Read(&h, sizeof h, f) == sizeof h && h.version == SAVE_VERSION && h.length > 0 && h.length < (int)sizeof s &&
                    FS_Read(s, h.length, f) == h.length;
    FS_FCloseFile(f);
    if (!ok) return false;
    h.map[MAX_QPATH - 1] = '\0';
    const char* health = strrchr(s, ' ');
    Com_sprintf(info, info_size, "%d:%02d:%02d  %s%%", h.played / 3600000, h.played / 60000 % 60, h.played / 1000 % 60, health ? health + 1 : "?");
    if (!FS_SaveIsWhole(va("save/%s.svg", name))) return false;
    Q_strncpyz(map, h.map, map_size);
    return true;
}
static void read_slots(void) {
    for (int i = 0; i < SLOTS; i++) slots[i].there = save_head(slot_file(i), slots[i].map, sizeof slots[i].map, slots[i].info, sizeof slots[i].info);
}

// --- the lists -------------------------------------------------------------------------------------------------------------

typedef struct { const char *name, *cvar; float from, to; } slider_t;
static const slider_t sliders[] = {
    {"Speaker", NULL, 0, 100}, {"Effects and voices", "s_volume", 0, 1}, {"Music", "s_musicvolume", 0, 1}, {"Mouse speed", "sensitivity", 1, 15}, {"Pad: turning", "j_yaw", 0, -.015f}, {"Keys: turning", "cl_yawspeed", 60, 300}};
#define STEPS 20

static float slider_at(int i) {  // 0 to 1
    const slider_t* s = &sliders[i];
    const float     v = s->cvar ? Cvar_VariableValue(s->cvar) : ef_volume(-1);
    const float     k = (v - s->from) / (s->to - s->from);
    return k < 0 ? 0 : k > 1 ? 1 : k;
}
static void slider_set(int i, float k) {
    const slider_t* s = &sliders[i];
    k                 = k < 0 ? 0 : k > 1 ? 1 : k;
    if (!s->cvar) {
        ef_volume((int)(k * 100 + .5f));
        return;
    }
    Cvar_Set(s->cvar, va("%f", s->from + k * (s->to - s->from)));
    if (!strcmp(s->cvar, "j_yaw")) Cvar_Set("j_pitch", va("%f", (Cvar_VariableValue("j_pitch") < 0 ? -1 : 1) * k * .009f));
}

static item_t* add(const char* label, int act, int arg) {
    item_t* t = &items[num_items++];
    Q_strncpyz(t->label, label, sizeof t->label);
    t->right[0] = '\0', t->act = act, t->arg = arg;
    return t;
}
static void add_slider(int i) { add(sliders[i].name, SLIDER, i); }

static void build(void) {
    num_items = 0;
    title[0]  = '\0';
    switch (screen) {
        case MAIN:
            if (can_continue) add("Continue", LAST_SAVE, 0);
            add("New game", GO, SKILL), add("Load", GO, LOAD), add("Controls", GO, CONTROLS), add("Sound and picture", GO, SOUND);
            if (film) add("Film", FILM_ROW, 0);
            add("Leave", GO, SURE_LEAVE);
            break;
        case INGAME:
            strcpy(title, "Paused");
            add("Back to the game", CONTINUE, 0), add("Notebook", NOTEBOOK, 0), add("Save", GO, SAVE), add("Load", GO, LOAD), add("Controls", GO, CONTROLS), add("Sound and picture", GO, SOUND);
            add("End this game", GO, SURE_END), add("Leave Wolfenstein", GO, SURE_LEAVE);
            break;
        case SKILL:
            strcpy(title, "How hard?");
            add("Can I play, Daddy?", NEW_GAME, 0), add("Don't hurt me.", NEW_GAME, 1), add("Bring 'em on!", NEW_GAME, 2), add("I am Death incarnate!", NEW_GAME, 3);
            break;
        case LOAD:
        case SAVE:
            strcpy(title, screen == LOAD ? "Load" : "Save");
            for (int i = screen == LOAD ? 0 : 1; i < SLOTS; i++) {
                const char* what = slots[i].map[0] ? slots[i].map : "-";
                item_t*     t    = add(i ? va("%d  %s", i, what) : va("Quick  %s", what), screen == LOAD ? LOAD_SLOT : SAVE_SLOT, i);
                if (slots[i].there) Q_strncpyz(t->right, slots[i].info, sizeof t->right);
            }
            break;
        case CONTROLS:
            strcpy(title, "Controls");
            add_slider(3), add_slider(4), add_slider(5);
            strcpy(add("Look up and down the other way", INVERT, 0)->right, Cvar_VariableValue("m_pitch") < 0 ? "yes" : "no");
            for (int i = 0; i < ACTIONS; i++) {
                item_t* t = add(actions[i].name, BIND, i);
                for (int k = 0; k < MAX_KEYS; k++) {
                    const char* b = Key_GetBinding(k);
                    if (!b || Q_stricmp(b, actions[i].command)) continue;
                    const char* n = Key_KeynumToString(k, qtrue);
                    if (!strncmp(n, "PAD0_", 5)) n = va("P:%s", n + 5);
                    if (strlen(t->right) + strlen(n) + 2 < sizeof t->right) {
                        if (t->right[0]) strcat(t->right, " ");
                        strcat(t->right, n);
                    }
                }
            }
            add("Default controls", DEFAULTS, 0);
            break;
        case SOUND:
            strcpy(title, "Sound and picture");
            add_slider(0), add_slider(1), add_slider(2);
            strcpy(add("Fog", FOG_ROW, 0)->right, Cvar_VariableIntegerValue("r_wolffog") ? "yes" : "no");
            break;
        case SURE_END:
            strcpy(title, "End this game?");
            add("No", BACK, 0), add("Yes, to the first menu", END_GAME, 0);
            break;
        case SURE_LEAVE:
            strcpy(title, "Leave Wolfenstein?");
            add("No", BACK, 0), add("Yes", LEAVE, 0);
            break;
        default: break;
    }
    if (screen != MAIN && screen != INGAME && screen != SURE_END && screen != SURE_LEAVE) add("Back", BACK, 0);
    if (chosen[screen] >= num_items) chosen[screen] = num_items - 1;
    if (chosen[screen] < 0) chosen[screen] = 0;
}

static bool in_level(void) { return clc.state == CA_ACTIVE; }

static void show(int to) {
    if (to == LOAD || to == SAVE) read_slots();
    if ((to == INGAME || to == MAIN) && screen == NONE) chosen[to] = 0;
    if (to == MAIN && screen != MAIN) {
        char map[20], info[20];
        can_continue = save_head("current", map, sizeof map, info, sizeof info);
    }
    if (to == NONE && start_count > 0 && in_level()) to = START;  // the level still waits
    if (to == SURE_END || to == SURE_LEAVE || to == SKILL) chosen[to] = to == SKILL ? 2 : 0;
    screen = to, binding = false;
    Cvar_Set("ui_bindGrab", "0");
    if (to == NONE) {
        Key_SetCatcher(Key_GetCatcher() & ~KEYCATCH_UI);
        Cvar_Set("cl_paused", "0");
        Key_ClearStates();
    } else {
        Key_SetCatcher(KEYCATCH_UI);
        if (in_level()) Cvar_Set("cl_paused", "1");
    }
}
static void back(void) {
    if (screen == MAIN || screen == START) return;
    if (screen == INGAME || screen == TEXT || screen == MESSAGE) show(in_level() ? NONE : MAIN);
    else show(in_level() ? INGAME : MAIN);
}

void rt_ui_say(const char* s) {
    Q_strncpyz(told, s, sizeof told);
    told_until = cls.realtime + 4000;
}

static void show_text(int as, const char* name, char* from) {
    if (!from && as != START) return;
    wrap(from);
    show(as);
    Q_strncpyz(title, name, sizeof title);
}

static void begin_level(void) {
    start_count = 0;
    Cvar_Set("cl_paused", "0");
    Cvar_Set("g_playerstart", "1");  // the level's script begins, with its opening scene
    Cvar_Set("cg_norender", "0");
    Cbuf_AddText("fade 0 0 0 0 0\n");  // the screen went black when the level was ready
    show(NONE);
}

static void play_film(void) {
    Cvar_Set("rt_film_seen", "1");
    show(NONE);
    Cbuf_AddText("cinematic " FILM " 3\n");
}

static void act(item_t* t) {
    switch (t->act) {
        case GO: show(t->arg); break;
        case BACK: back(); break;
        case CONTINUE: show(NONE); break;
        case NOTEBOOK: rt_ui_main(UI_SET_ACTIVE_MENU, UIMENU_NOTEBOOK); break;
        case NEW_GAME:
            show(NONE);
            Cbuf_AddText(va("set g_gameskill %d\nset g_reloading 0\nspmap cutscene1\n", t->arg));
            break;
        case LAST_SAVE:
            show(NONE);
            loads = true;
            Cbuf_AddText("set g_reloading 0\nloadgame current\n");
            break;
        case LOAD_SLOT:
            if (!slots[t->arg].there) break;
            show(NONE);
            loads = true;
            Cbuf_AddText(va("set g_reloading 0\nloadgame %s\n", slot_file(t->arg)));
            break;
        case SAVE_SLOT:
            show(NONE);
            Cbuf_AddText(va("savegame %s\n", slot_file(t->arg)));
            break;
        case FILM_ROW: play_film(); break;
        case FOG_ROW: Cvar_Set("r_wolffog", Cvar_VariableIntegerValue("r_wolffog") ? "0" : "1"); break;
        case BIND: binding = true; Cvar_Set("ui_bindGrab", "1"); break;
        case INVERT:
            Cvar_Set("m_pitch", va("%f", -Cvar_VariableValue("m_pitch")));
            Cvar_Set("j_pitch", va("%f", -Cvar_VariableValue("j_pitch")));
            break;
        case DEFAULTS: set_default_keys(); break;
        case END_GAME: show(NONE); Cbuf_AddText("disconnect\n"); break;
        case LEAVE: Cbuf_AddText("quit\n"); break;
        default: break;
    }
}

static void move(int by) {
    int* c = &chosen[screen];
    *c     = *c + by;
    if (by == 1 || by == -1) *c = (*c + num_items) % num_items;
    *c = *c < 0 ? 0 : *c >= num_items ? num_items - 1 : *c;
}
static int row_at_mouse(void) {
    const int r = (int)(mouse_y - TOP + 1) / ROW;
    return mouse_y < TOP || r >= ROWS || first[screen] + r >= num_items ? -1 : first[screen] + r;
}

static void key(int k) {
    if (screen == START) {
        if (k == K_DOWNARROW || k == K_MWHEELDOWN || k == K_PGDN) text_top += text_top + 11 < text_lines;
        else if (k == K_UPARROW || k == K_MWHEELUP || k == K_PGUP) text_top -= text_top > 0;
        else if (start_count >= SOLDIERS_FIRST) begin_level();
        return;
    }
    if (screen == TEXT) {
        const int page = k == K_PGDN || k == K_PGUP || k == K_SPACE ? 10 : 1;
        if (k == K_DOWNARROW || k == K_MWHEELDOWN || k == K_PGDN || k == K_SPACE) text_top = MAX(0, MIN(text_top + page, text_lines - 11));
        else if (k == K_UPARROW || k == K_MWHEELUP || k == K_PGUP) text_top = MAX(0, text_top - page);
        else back();
        return;
    }
    build();
    if (!num_items) return;
    item_t* t = &items[chosen[screen]];
    if (binding) {
        binding = false;
        Cvar_Set("ui_bindGrab", "0");
        if (k == K_ESCAPE) return;
        Key_SetBinding(k, actions[t->arg].command);
        return;
    }
    switch (k) {
        case K_UPARROW: case K_KP_UPARROW: case K_MWHEELUP: move(-1); break;
        case K_DOWNARROW: case K_KP_DOWNARROW: case K_MWHEELDOWN: case K_TAB: move(1); break;
        case K_PGUP: move(-ROWS + 1); break;
        case K_PGDN: move(ROWS - 1); break;
        case K_HOME: move(-num_items); break;
        case K_END: move(num_items); break;
        case K_LEFTARROW: case K_RIGHTARROW: case '-': case '=':
            if (t->act == SLIDER) slider_set(t->arg, slider_at(t->arg) + (k == K_LEFTARROW || k == '-' ? -1.f : 1.f) / STEPS);
            break;
        case K_MOUSE1: {
            const int r = row_at_mouse();
            if (r < 0) break;
            chosen[screen] = r, t = &items[r];
            if (t->act == SLIDER) slider_set(t->arg, (mouse_x - 236) / 130);
            else act(t);
            break;
        }
        case K_ENTER: case K_KP_ENTER: case K_SPACE:
            if (t->act == SLIDER) slider_set(t->arg, slider_at(t->arg) + 1.f / STEPS);
            else act(t);
            break;
        case K_BACKSPACE: case K_DEL:
            if (t->act == BIND) {
                for (int i = 0; i < MAX_KEYS; i++) {
                    const char* b = Key_GetBinding(i);
                    if (b && !Q_stricmp(b, actions[t->arg].command)) Key_SetBinding(i, "");
                }
                break;
            }
            back();
            break;
        case K_ESCAPE: case K_MOUSE2: back(); break;
        default: break;
    }
}

static void draw_loading(bool ready) {
    char map[MAX_QPATH];
    Cvar_VariableStringBuffer("rt_map", map, sizeof map);
    box(0, 0, W, H, (const vec4_t){0, 0, 0, 1});
    if (strncmp(map, "cutscene", 8)) picture(va("levelshots/%s", map), 0, 0, W, H, .3f);
    if (screen == START) draw_text(14, 11);
    if (ready) {
        put(92, H - 24, 8, 16, "ENTER, A or click to begin", cls.realtime & 512 ? GOLD : WHITE);
    } else {
        put(12, H - 26, 8, 16, "Loading", GREY);
        box(80, H - 20, W - 92, 5, (const vec4_t){.25f, .25f, .25f, 1});
        box(80, H - 20, (W - 92) * MIN(1.f, ef_load_step / 10.f), 5, GOLD);
    }
}

static void draw(void) {
    re.SetColor(NULL);
    if (screen == START) {
        draw_loading(start_count >= SOLDIERS_FIRST);
        return;
    }
    if (in_level()) box(0, 0, W, H, DARK);
    else {
        picture("ui/assets/backimage2", 0, 0, W, H, screen == MAIN ? 1.f : .5f);
        if (screen == MAIN) picture("ui/assets/wolfflamelogo", 190, 20, 200, 130, 1.f);
    }
    if (screen == TEXT) {
        put(12, 4, 16, 32, title, GOLD);
        draw_text(TOP - 8, 11);
        put(12, H - 20, 8, 16, "ESC or B: back", GREY);
        return;
    }
    build();
    put(20, 10, 16, 32, title, GOLD);
    int* f = &first[screen];
    if (chosen[screen] < *f) *f = chosen[screen];
    if (chosen[screen] >= *f + ROWS) *f = chosen[screen] - ROWS + 1;
    if (*f > MAX(0, num_items - ROWS)) *f = MAX(0, num_items - ROWS);
    for (int i = *f; i < num_items && i < *f + ROWS; i++) {
        const float   y  = TOP + (i - *f) * ROW;
        const item_t* t  = &items[i];
        const bool    on = i == chosen[screen];
        if (on) box(14, y - 1, screen == MAIN ? 170 : W - 28, ROW, BAR);
        put(20, y, 8, 16, t->label, on ? WHITE : t->act == LOAD_SLOT && !slots[t->arg].there ? GREY : GOLD);
        if (t->act == SLIDER) {
            box(236, y + 6, 130, 4, GREY);
            box(236 + slider_at(t->arg) * 126, y + 1, 5, 14, WHITE);
        } else if (on && binding) {
            put(172, y, 8, 16, "press a key", WHITE);
        } else if (t->right[0]) {
            put(W - 20 - 8 * strlen(t->right), y, 8, 16, t->right, on ? WHITE : GREY);
        }
    }
    if (*f > 0) put(W - 12, TOP, 8, 16, "^", GOLD);
    if (*f + ROWS < num_items) put(W - 12, TOP + (ROWS - 1) * ROW, 8, 16, "v", GOLD);
    const item_t* t = &items[chosen[screen]];
    put(20, H - 20, 8, 16, cls.realtime < told_until ? told : binding ? "ESC: leave it as it is" : t->act == BIND ? "ENTER: one more key   BACKSPACE: none" : t->act == SLIDER ? "LEFT, RIGHT" : "", GREY);
    if (mouse_seen && cls.realtime - mouse_seen < 5000) {
        re.SetColor(NULL);
        picture("ui/assets/3_cursor3", mouse_x - 13, mouse_y - 9, 32, 32, 1.f);
    }
}

// --- what the engine calls -------------------------------------------------------------------------------------------------

bool rt_ui_playing(void) { return in_level() && !start_count && screen == NONE && !Cvar_VariableIntegerValue("cg_norender") && !Cvar_VariableIntegerValue("savegame_loading"); }

intptr_t QDECL rt_ui_main(int command, ...) {
    va_list a;
    int     v[2];
    char    map[MAX_QPATH];
    va_start(a, command);
    v[0] = va_arg(a, int), v[1] = va_arg(a, int);
    va_end(a);
    Cvar_VariableStringBuffer("mapname", map, sizeof map);
    switch (command) {
        case UI_GETAPIVERSION: return UI_API_VERSION;
        case UI_INIT: screen = NONE, start_count = 0; return 0;
        case UI_IS_FULLSCREEN: return screen != NONE && clc.state == CA_DISCONNECTED;
        case UI_GET_ACTIVE_MENU: return UIMENU_NONE;
        case UI_REFRESH:
            if (screen != NONE && (Key_GetCatcher() & KEYCATCH_UI)) draw();
            return 0;
        case UI_DRAW_CONNECT_SCREEN: draw_loading(false); return 0;
        case UI_KEY_EVENT:
            if (v[1] && !(v[0] & K_CHAR_FLAG) && screen != NONE) key(v[0]);
            return 0;
        case UI_MOUSE_EVENT: {
            mouse_x += v[0] * .5f, mouse_y += v[1] * .5f, mouse_seen = cls.realtime;
            mouse_x = mouse_x < 0 ? 0 : mouse_x > W - 1 ? W - 1 : mouse_x, mouse_y = mouse_y < 0 ? 0 : mouse_y > H - 1 ? H - 1 : mouse_y;
            if (screen != NONE && screen != START && screen != TEXT && !binding && (v[0] || v[1])) {
                build();
                const int r = row_at_mouse();
                if (r >= 0) chosen[screen] = r;
            }
            return 0;
        }
        case UI_SET_ACTIVE_MENU:
            switch (v[0]) {
                case UIMENU_NONE: if (screen != NONE) show(NONE); break;
                case UIMENU_MAIN:
                    if (screen == NONE || in_level()) {
                        char error[400];
                        start_count = 0;
                        Cvar_VariableStringBuffer("com_errorMessage", error, sizeof error);
                        show(MAIN);
                        if (error[0] && strcmp(error, "Disconnected from server")) show_text(TEXT, loads ? "Saved game does not load" : "It went wrong", strdup(error));
                        Cvar_Set("com_errorMessage", ""), loads = false;
                    }
                    break;
                case UIMENU_INGAME: loads = false, show(INGAME); break;
                case UIMENU_PREGAME:  // the level is there and waits
                    start_count = 1;
                    if (Cvar_VariableIntegerValue("rt_auto") || !strncmp(map, "cutscene", 8)) break;
                    show_text(START, "", menu_texts("ui/briefing.menu", map));
                    Cvar_Set("cl_paused", "0");
                    break;
                case UIMENU_NOTEBOOK: show_text(TEXT, "Notebook", menu_texts("ui/notebook.menu", va("\"%s\"", map))); break;
                case UIMENU_CLIPBOARD: {
                    char name[MAX_QPATH];
                    Cvar_VariableStringBuffer("cg_clipboardName", name, sizeof name);
                    show_text(TEXT, "A paper", menu_texts("ui/clipboard.menu", name));
                    break;
                }
                case UIMENU_BOOK1: show_text(TEXT, "A book", menu_texts("ui/bookv.menu", "")); break;
                case UIMENU_BOOK2: show_text(TEXT, "A book", menu_texts("ui/bookp.menu", "")); break;
                case UIMENU_BOOK3: show_text(TEXT, "A book", menu_texts("ui/bookz.menu", "")); break;
                case UIMENU_ENDGAME: show_text(TEXT, "The end", menu_texts("ui/credit.menu", "")); break;
                default: break;  // UIMENU_BRIEFING: the loading screen shows by itself
            }
            return 0;
        default: return 0;
    }
}

void rt_ui_frame(void) {  // once a picture
    static bool asked;
    if (!asked && cls.uiStarted) {
        asked = true;
        FS_RestoreSaves();
        Cvar_Get("rt_saves", "1", 0);  // g_save.c
        if (Cvar_VariableIntegerValue("rt_keys") != KEYS_VERSION) set_default_keys();
        // The original plays its film at every start, before the menu; here at the first one, and then from the menu
        film = FS_ReadFile("video/" FILM, NULL) > 0;
        Cvar_Get("rt_film_seen", "0", CVAR_ARCHIVE);
        if (film && !ef_tour_on() && clc.state == CA_DISCONNECTED && !Cvar_VariableIntegerValue("rt_film_seen")) play_film();
    }
    if (clc.state != CA_ACTIVE) {
        start_count = 0;
        return;
    }
    if (start_count > 0 && start_count < SOLDIERS_FIRST + 2 && (screen == NONE || screen == START)) {
        start_count++;
        if (start_count == SOLDIERS_FIRST && screen != START) begin_level();
        else if (start_count == SOLDIERS_FIRST) Cvar_Set("cl_paused", "1");
    }
}

// The power button: the menu, from wherever the player is.
void rt_ui_power(void) {
    if (clc.state == CA_CINEMATIC) Com_QueueEvent(0, SE_KEY, K_ESCAPE, qtrue, 0, NULL), Com_QueueEvent(0, SE_KEY, K_ESCAPE, qfalse, 0, NULL);
    else if (in_level() && screen == NONE) show(INGAME);
    else if (screen != MAIN && screen != START && screen != NONE) back();
}

// Over the picture of a scene that a key can end.
void rt_ui_overlay(void) {
    static int from, last;
    const bool scene = cl.cameraMode || clc.state == CA_CINEMATIC;
    if (!scene || cls.realtime - last > 1000) from = 0;  // a film ends in the menu, where nothing calls this
    last = cls.realtime;
    if (screen != NONE) return;
    if (scene && from == 0) from = cls.realtime;
    if (scene && cls.realtime - from < 6000) put(W - 8 * 24, H - 18, 8, 16, "Skip: SPACE, A or click", WHITE);
    else if (cls.realtime < told_until) put(20, H - 18, 8, 16, told, WHITE);
    re.SetColor(NULL);
}

// For a test: the name of the screen and the chosen row.
const char* rt_ui_state(void) {
    static const char* const names[] = {"none", "main", "ingame", "skill", "load", "save", "controls", "sound", "sure_end", "sure_leave", "text", "start", "message"};
    if (screen == NONE || screen == TEXT || screen == START) return names[screen];
    build();
    return va("%s: %s", names[screen], items[chosen[screen]].label);
}
// Also for a test: to the row with this name, wherever it is. The first menu has "Continue" on top when there is a saved game.
bool rt_ui_choose(const char* label) {
    if (screen == NONE || screen == TEXT || screen == START) return false;
    build();
    for (int i = 0; i < num_items; i++) {
        if (!strcmp(items[i].label, label)) return chosen[screen] = i, true;
    }
    return false;
}
// For a test with the mouse: moves the pointer to a row, from 0, as a hand would. The click is a key of its own.
bool rt_ui_point(int row) {
    if (screen == NONE || screen == TEXT || screen == START) return false;
    build();
    if (row >= num_items || row < first[screen] || row >= first[screen] + ROWS) return false;
    const float dx = 100 - mouse_x, dy = TOP + (row - first[screen]) * ROW + ROW / 2 - mouse_y;
    Com_QueueEvent(0, SE_MOUSE, dx * 2, dy * 2, 0, NULL);
    return true;
}
bool rt_ui_waits(void) { return screen == START && start_count >= SOLDIERS_FIRST; }
