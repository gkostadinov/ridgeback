// SPDX-License-Identifier: Apache-2.0
// The log lines that wait for app_main to print them (main.c): whole lines, oldest first, in a ring of bytes, each its
// length (two bytes) then its text. No lock of its own: main.c holds its own around each call. Plain C with nothing of
// the board's, so the host check runs it as the board does.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

typedef struct {
    char *buf;        // its bytes (cap of them)
    size_t cap;
    size_t at, used;  // where the oldest line begins, the bytes waiting
    unsigned lost;    // lines there was no room for
} rb_log_ring_t;

// A line made in a buffer of cap bytes, n as vsnprintf gave it: its length, cut to the buffer if it was longer (and
// then still ending its line).
static inline size_t rb_log_line_len(char *line, int n, size_t cap)
{
    if (n <= 0 || cap < 2) {
        return 0;
    }
    if ((size_t)n >= cap) {
        n = (int)cap - 1;
        line[n - 1] = '\n';
    }
    return (size_t)n;
}

static inline void rb_log_ring_in(rb_log_ring_t *r, size_t pos, const void *from, size_t n)
{
    pos %= r->cap;
    const size_t first = n < r->cap - pos ? n : r->cap - pos;  // (up to the end, the rest from the start)
    memcpy(r->buf + pos, from, first);
    memcpy(r->buf, (const char *)from + first, n - first);
}

static inline void rb_log_ring_out(const rb_log_ring_t *r, size_t pos, void *to, size_t n)
{
    pos %= r->cap;
    const size_t first = n < r->cap - pos ? n : r->cap - pos;
    memcpy(to, r->buf + pos, first);
    memcpy((char *)to + first, r->buf, n - first);
}

// A line put after the others, whole (n bytes, under 64 KB), or none of it: false, and counted lost, when there isn't
// room for it all.
static inline bool rb_log_ring_put(rb_log_ring_t *r, const char *line, size_t n)
{
    if (n == 0) {
        return true;
    }
    if (n > 0xFFFF || r->used + 2 + n > r->cap) {
        ++r->lost;
        return false;
    }
    const unsigned char len[2] = {(unsigned char)(n & 0xFF), (unsigned char)(n >> 8)};
    rb_log_ring_in(r, r->at + r->used, len, 2);
    rb_log_ring_in(r, r->at + r->used + 2, line, n);
    r->used += 2 + n;
    return true;
}

// The oldest line taken out into out (cap bytes: a longer one is cut to them): its length; 0, none waits.
static inline size_t rb_log_ring_take(rb_log_ring_t *r, char *out, size_t cap)
{
    if (r->used == 0) {
        return 0;
    }
    unsigned char len[2];
    rb_log_ring_out(r, r->at, len, 2);
    const size_t n = (size_t)len[0] | (size_t)len[1] << 8;
    const size_t keep = n < cap ? n : cap;
    rb_log_ring_out(r, r->at + 2, out, keep);
    r->at = (r->at + 2 + n) % r->cap;
    r->used -= 2 + n;
    return keep;
}
