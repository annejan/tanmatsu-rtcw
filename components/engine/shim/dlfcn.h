// SPDX-License-Identifier: CC0-1.0
// sp_integration.c wants names for a crash report; the badge has tpk_crashlog.
#pragma once
typedef struct { const char *dli_fname, *dli_sname; void *dli_fbase, *dli_saddr; } Dl_info;
static inline int dladdr(const void* at, Dl_info* info) { return (void)at, (void)info, 0; }
