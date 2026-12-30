// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// No network, in place of qcommon/net_ip.c: the game is for one player, and its client and server talk in memory
// (net_chan.c, NA_LOOPBACK).
#include "qcommon/q_shared.h"
#include "qcommon/qcommon.h"

void     NET_Init(void) {}
void     NET_Shutdown(void) {}
void     NET_Restart_f(void) {}
void     NET_Config(qboolean on) { (void)on; }
void     NET_JoinMulticast6(void) {}
void     NET_LeaveMulticast6(void) {}
void     Sys_ShowIP(void) {}
void     Sys_SendPacket(int length, const void* data, netadr_t to) { (void)length, (void)data, (void)to; }
qboolean Sys_StringToAdr(const char* s, netadr_t* a, netadrtype_t family) { return (void)s, (void)a, (void)family, qfalse; }
qboolean Sys_IsLANAddress(netadr_t a) { return a.type == NA_LOOPBACK; }
qboolean NET_IsLocalAddress(netadr_t a) { return a.type == NA_LOOPBACK; }
qboolean NET_CompareBaseAdrMask(netadr_t a, netadr_t b, int mask) { return (void)mask, a.type == b.type; }
qboolean NET_CompareBaseAdr(netadr_t a, netadr_t b) { return a.type == b.type; }
qboolean NET_CompareAdr(netadr_t a, netadr_t b) { return a.type == b.type; }
const char* NET_AdrToString(netadr_t a) { return a.type == NA_LOOPBACK ? "loopback" : a.type == NA_BOT ? "bot" : "none"; }
const char* NET_AdrToStringwPort(netadr_t a) { return NET_AdrToString(a); }
void        NET_Sleep(int msec) {
    if (msec > 0) Sys_Sleep(msec);
}
