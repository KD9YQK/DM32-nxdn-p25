/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Experimental single translation unit; replace include with header when integrated. */
#include "waterfall_core.c"

enum { WF_SETTLE_MS = 25, WF_TIMEOUT_MS = 100 };
typedef enum { WF_READ_WAIT, WF_READ_VALID, WF_READ_FAILED } wf_read_t;
typedef struct {
    bool (*tune)(void *ctx, uint32_t hz);
    wf_read_t (*read)(void *ctx, uint32_t hz, int16_t *dbm);
    void *ctx;
} wf_io_t;
typedef struct {
    wf_t data;
    uint32_t tuned_ms;
    bool waiting;
} wf_sweep_t;

/* RF owner must hold the existing scan session and inhibit TX before calling.
 * On pause/exit, owner must restore original channel and audio before releasing.
 * read must confirm PLL lock and sample freshness for hz; no cached home RSSI. */
bool wf_sweep_tick(wf_sweep_t *s, const wf_io_t *io, uint32_t now)
{
    if (!s->data.step_hz) return false;
    uint32_t hz = wf_frequency(&s->data);
    if (!s->waiting) {
        if (!io->tune(io->ctx, hz)) return wf_sample(&s->data, hz, 0, false);
        s->tuned_ms = now;
        s->waiting = true;
        return false;
    }
    uint32_t elapsed = now - s->tuned_ms;
    if (elapsed < WF_SETTLE_MS) return false;
    int16_t dbm = 0;
    wf_read_t r = elapsed >= WF_TIMEOUT_MS ? WF_READ_FAILED : io->read(io->ctx, hz, &dbm);
    if (r == WF_READ_WAIT) return false;
    s->waiting = false;
    return wf_sample(&s->data, hz, dbm, r == WF_READ_VALID && dbm < 0);
}

#ifdef WF_SWEEP_SELFTEST
#include <assert.h>
#include <stdio.h>
typedef struct { uint32_t hz; unsigned tunes, reads; wf_read_t result; bool tune_ok; } fake_t;
static bool tune(void *p, uint32_t hz) { fake_t *f = p; f->hz = hz; ++f->tunes; return f->tune_ok; }
static wf_read_t read_sample(void *p, uint32_t hz, int16_t *dbm) {
    fake_t *f = p; assert(hz == f->hz); ++f->reads; *dbm = -90; return f->result;
}
int main(void)
{
    wf_sweep_t s = {0};
    fake_t f = {0, 0, 0, WF_READ_VALID, true};
    wf_io_t io = {tune, read_sample, &f};
    assert(wf_reset(&s.data, 145000000, 12500));
    uint32_t t = UINT32_MAX - 10u;
    assert(!wf_sweep_tick(&s, &io, t));
    assert(!wf_sweep_tick(&s, &io, t + 24u) && f.reads == 0);
    assert(!wf_sweep_tick(&s, &io, t + 25u) && f.reads == 1 && s.data.bin == 1);
    t += 26u; f.result = WF_READ_WAIT;
    assert(!wf_sweep_tick(&s, &io, t));
    assert(!wf_sweep_tick(&s, &io, t + 25u) && s.waiting);
    assert(!wf_sweep_tick(&s, &io, t + 100u) && !s.waiting && s.data.bin == 2);
    t += 101u; f.tune_ok = false;
    assert(!wf_sweep_tick(&s, &io, t) && s.data.bin == 3);
    f.tune_ok = true; f.result = WF_READ_VALID;
    for (unsigned b = 3; b < WF_BINS; ++b) {
        assert(!wf_sweep_tick(&s, &io, ++t));
        t += WF_SETTLE_MS;
        assert(wf_sweep_tick(&s, &io, t) == (b == WF_BINS - 1u));
    }
    assert(s.data.count == 1 && wf_pixel(&s.data, 0, 0) == 8);
    assert(wf_pixel(&s.data, 0, 1) == 0 && wf_pixel(&s.data, 0, 2) == 0);
    assert(wf_pixel(&s.data, 0, 63) == 8);
    printf("sweep self-test passed; state %zu bytes\n", sizeof s);
    return 0;
}
#endif
