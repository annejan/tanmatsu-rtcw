// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: MIT
//
// Repair for picolibc up to 1.8.11 (toolchain esp-15.2.0_20251204 has 1.8.10), picolibc issue 1374:
// a small fwrite() that fills a file's buffer to its last byte leaves it full, and the next fputc(),
// fputs() or fprintf() then stores one byte behind the buffer, in the head of the next heap block.
// This function empties a full buffer before the byte goes in. The linker puts it in the place of
// __bufio_put() with -Wl,--wrap=__bufio_put. The caller holds the file's lock, as for __bufio_put().
#include <stdio-bufio.h>
#include <stdio.h>

#ifndef __STDIO_LOCKING
#error "This repair relies on the lock of the FILE, which the caller of put() holds"
#endif

int __real___bufio_put(char c, FILE *f);
int __wrap___bufio_put(char c, FILE *f);

int __wrap___bufio_put(char c, FILE *f) {
    struct __file_bufio *bf = (struct __file_bufio *)f;
    if (bf->dir == __SWR && bf->len >= bf->size && __bufio_flush_locked(f) < 0)
        return _FDEV_ERR; // as when the last byte's own flush fails: what was in the buffer is lost
    return __real___bufio_put(c, f);
}
