/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Experimental host-testable waterfall history; no RF or UI ownership. */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

enum { WF_BINS = 64, WF_ROWS = 32, WF_ROW_BYTES = WF_BINS / 2 };
typedef struct {
    uint32_t first_hz, step_hz;
    uint8_t history[WF_ROWS][WF_ROW_BYTES];
    uint8_t pending[WF_ROW_BYTES];
    uint8_t next, count, bin;
} wf_t;

/* Caller must validate the entire raster against the radio's RX bands. */
bool wf_reset(wf_t *w, uint32_t first, uint32_t step)
{
    if (!w || !first || !step || step > (UINT32_MAX - first) / (WF_BINS - 1u))
        return false;
    __builtin_memset(w, 0, sizeof *w);
    w->first_hz = first;
    w->step_hz = step;
    return true;
}

uint32_t wf_frequency(const wf_t *w)
{
    return w->first_hz + (uint32_t)w->bin * w->step_hz;
}

/* Zero means unavailable; 1..15 span -150..-30 dBm. */
static uint8_t level(int16_t dbm)
{
    if (dbm <= -150) return 1;
    if (dbm >= -30) return 15;
    return (uint8_t)(1 + ((dbm + 150) * 14 + 60) / 120);
}

/* Caller supplies a fresh, settled sample for the requested frequency only.
 * Failed or unsupported bins advance with valid=false. Returns true on a full row.
 * A mismatched frequency is ignored and does not advance the sweep. */
bool wf_sample(wf_t *w, uint32_t hz, int16_t dbm, bool valid)
{
    if (!w->step_hz || hz != wf_frequency(w)) return false;
    unsigned shift = (w->bin & 1u) * 4u;
    uint8_t *p = &w->pending[w->bin / 2u];
    *p = (uint8_t)((*p & ~(15u << shift)) | ((valid ? level(dbm) : 0u) << shift));
    if (++w->bin != WF_BINS) return false;
    __builtin_memcpy(w->history[w->next], w->pending, WF_ROW_BYTES);
    w->next = (uint8_t)((w->next + 1u) % WF_ROWS);
    if (w->count < WF_ROWS) ++w->count;
    w->bin = 0;
    return true;
}

/* Age zero is the latest complete row, not a partially updated sweep. */
uint8_t wf_pixel(const wf_t *w, unsigned age, unsigned bin)
{
    if (age >= w->count || bin >= WF_BINS) return 0;
    unsigned row = (w->next + WF_ROWS - 1u - age) % WF_ROWS;
    return (uint8_t)((w->history[row][bin / 2u] >> ((bin & 1u) * 4u)) & 15u);
}

#ifdef WF_SELFTEST
#include <assert.h>
#include <stdio.h>
int main(void)
{
    wf_t w;
    assert(!wf_reset(&w, UINT32_MAX - 1u, 1));
    assert(!wf_reset(&w, 100, 0));
    assert(wf_reset(&w, 145000000u, 12500u));
    assert(!wf_sample(&w, 1, -30, true) && w.bin == 0);
    for (unsigned row = 0; row < WF_ROWS + 2u; ++row) {
        for (unsigned b = 0; b < WF_BINS; ++b) {
            assert(wf_frequency(&w) == 145000000u + b * 12500u);
            bool complete = wf_sample(&w, wf_frequency(&w), b == 0 ? -150 : b == 1 ? -30 : -90, b != 2 && (b != 3 || row % 2u));
            assert(complete == (b == WF_BINS - 1u));
        }
    }
    assert(w.count == WF_ROWS && w.next == 2);
    assert(wf_pixel(&w, 0, 0) == 1 && wf_pixel(&w, 0, 1) == 15);
    assert(wf_pixel(&w, 0, 2) == 0 && wf_pixel(&w, 0, 3) == 8);
    assert(wf_pixel(&w, 1, 3) == 0 && wf_pixel(&w, 31, 3) == 0);
    assert(wf_pixel(&w, 32, 0) == 0 && wf_pixel(&w, 0, 64) == 0);
    assert(wf_reset(&w, 446000000u, 6250u));
    assert(wf_pixel(&w, 0, 0) == 0);
    printf("waterfall self-test passed; state %zu bytes; raster %u x %u\n", sizeof w, WF_BINS, WF_ROWS);
    return 0;
}
#endif
