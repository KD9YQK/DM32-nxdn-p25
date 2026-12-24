/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ITA2 RTTY bitstream encoder for hal_afsk_t->tx_start.
 * Zero heap, zero float. Packs LSB-first tone bits (1 = mark, 0 = space). */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

static uint8_t rtty_tx_lut(char c, bool *is_fig)
{
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    switch (c) {
    case '\n': *is_fig = false; return 2;
    case ' ':  *is_fig = false; return 4;
    case '\r': *is_fig = false; return 8;
    case 'E': *is_fig = false; return 1;  case 'A': *is_fig = false; return 3;
    case 'S': *is_fig = false; return 5;  case 'I': *is_fig = false; return 6;
    case 'U': *is_fig = false; return 7;  case 'D': *is_fig = false; return 9;
    case 'R': *is_fig = false; return 10; case 'J': *is_fig = false; return 11;
    case 'N': *is_fig = false; return 12; case 'F': *is_fig = false; return 13;
    case 'C': *is_fig = false; return 14; case 'K': *is_fig = false; return 15;
    case 'T': *is_fig = false; return 16; case 'Z': *is_fig = false; return 17;
    case 'L': *is_fig = false; return 18; case 'W': *is_fig = false; return 19;
    case 'H': *is_fig = false; return 20; case 'Y': *is_fig = false; return 21;
    case 'P': *is_fig = false; return 22; case 'Q': *is_fig = false; return 23;
    case 'O': *is_fig = false; return 24; case 'B': *is_fig = false; return 25;
    case 'G': *is_fig = false; return 26; case 'M': *is_fig = false; return 28;
    case 'X': *is_fig = false; return 29; case 'V': *is_fig = false; return 30;
    case '3': *is_fig = true; return 1;   case '-': *is_fig = true; return 3;
    case '8': *is_fig = true; return 6;   case '7': *is_fig = true; return 7;
    case '$': *is_fig = true; return 9;   case '4': *is_fig = true; return 10;
    case '\'': *is_fig = true; return 11; case ',': *is_fig = true; return 12;
    case '!': *is_fig = true; return 13;  case ':': *is_fig = true; return 14;
    case '(': *is_fig = true; return 15;  case '5': *is_fig = true; return 16;
    case '"': *is_fig = true; return 17;  case ')': *is_fig = true; return 18;
    case '2': *is_fig = true; return 19;  case '#': *is_fig = true; return 20;
    case '6': *is_fig = true; return 21;  case '0': *is_fig = true; return 22;
    case '1': *is_fig = true; return 23;  case '9': *is_fig = true; return 24;
    case '?': *is_fig = true; return 25;  case '&': *is_fig = true; return 26;
    case '.': *is_fig = true; return 28;  case '/': *is_fig = true; return 29;
    case ';': *is_fig = true; return 30;
    default: return 0;
    }
}

static void rtty_tx_bit(uint8_t *out, uint16_t *nbits, uint16_t max_bits, bool mark)
{
    uint16_t idx = *nbits;
    if (idx >= max_bits) return;
    if (mark) out[idx >> 3] |= (uint8_t)(1u << (idx & 7u));
    *nbits = (uint16_t)(idx + 1u);
}

static void rtty_tx_code(uint8_t *out, uint16_t *nbits, uint16_t max_bits, uint8_t code)
{
    if (*nbits + 8u > max_bits) return;
    rtty_tx_bit(out, nbits, max_bits, false); /* start */
    for (unsigned b = 0; b < 5u; ++b)
        rtty_tx_bit(out, nbits, max_bits, ((code >> b) & 1u) != 0u);
    rtty_tx_bit(out, nbits, max_bits, true);  /* stop 1 */
    rtty_tx_bit(out, nbits, max_bits, true);  /* stop 2 */
}

uint16_t rtty_tx_encode(const char *text, uint8_t *out, uint16_t max_bytes)
{
    uint16_t max_bits = (uint16_t)(max_bytes * 8u);
    uint16_t nbits = 0;
    for (uint16_t i = 0; i < max_bytes; ++i) out[i] = 0;
    /* Leading mark preamble for clean RX sync. */
    for (unsigned i = 0; i < 8u; ++i) rtty_tx_bit(out, &nbits, max_bits, true);
    bool fig = false;
    rtty_tx_code(out, &nbits, max_bits, 31u); /* LTRS */
    for (size_t i = 0; text && text[i]; ++i) {
        if (text[i] == ' ') { rtty_tx_code(out, &nbits, max_bits, 4u); continue; }
        bool need_fig = fig;
        uint8_t code = rtty_tx_lut(text[i], &need_fig);
        if (!code) continue;
        if (need_fig != fig) {
            rtty_tx_code(out, &nbits, max_bits, need_fig ? 27u : 31u);
            fig = need_fig;
        }
        rtty_tx_code(out, &nbits, max_bits, code);
    }
    for (unsigned i = 0; i < 4u; ++i) rtty_tx_bit(out, &nbits, max_bits, true);
    return nbits;
}

#ifdef RTTY_TX_SELFTEST
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "rtty_rx.c"
int main(void)
{
    uint8_t tones[128];
    uint16_t n = rtty_tx_encode("CQ DE W1AW 73", tones, sizeof tones);
    rt_t rx; rt_set_preset(&rx, 0);
    double ph = 0.0; char got[64] = {0}; unsigned ng = 0;
    for (uint16_t b = 0; b < n; ++b) {
        bool mark = (tones[b >> 3] >> (b & 7u)) & 1u;
        double hz = mark ? 2125.0 : 2295.0;
        for (unsigned s = 0; s < 176u; ++s) {
            ph += 6.283185307179586 * hz / 8000.0;
            char c = rt_feed(&rx, (int16_t)(450.0 * sin(ph)));
            if (c && ng < sizeof got - 1u) got[ng++] = c;
        }
    }
    assert(strcmp(got, "CQ DE W1AW 73") == 0);
    printf("RTTY TX loopback PASSED: %u bits -> \"%s\"\n", n, got);
    return 0;
}
#endif
