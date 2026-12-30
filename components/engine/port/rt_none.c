// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Recording the game as a film, in place of client/cl_avi.c: not on the badge.
#include "client/client.h"

qboolean CL_OpenAVIForWriting(const char* name) { return (void)name, qfalse; }
void     CL_TakeVideoFrame(void) {}
void     CL_WriteAVIVideoFrame(const byte* image, int size) { (void)image, (void)size; }
void     CL_WriteAVIAudioFrame(const byte* pcm, int size) { (void)pcm, (void)size; }
qboolean CL_CloseAVI(void) { return qfalse; }
qboolean CL_VideoRecording(void) { return qfalse; }
