/* SPDX-License-Identifier: GPL-3.0-or-later */
/* BPSK31/63/125 Varicode bitstream encoder for hal_afsk_t->tx_start.
 * Zero heap, zero float. Packs LSB-first bits (0 = phase flip, 1 = hold). */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

static void psk_tx_bit(uint8_t *out, uint16_t *nbits, uint16_t max_bits, bool one)
{
    uint16_t idx = *nbits;
    if (idx >= max_bits) return;
    if (one) out[idx >> 3] |= (uint8_t)(1u << (idx & 7u));
    *nbits = (uint16_t)(idx + 1u);
}

uint16_t psk_tx_encode(const char *text, const uint16_t vc_table[128], uint8_t *out, uint16_t max_bytes)
{
    uint16_t max_bits = (uint16_t)(max_bytes * 8u);
    uint16_t nbits = 0;
    for (uint16_t i = 0; i < max_bytes; ++i) out[i] = 0;
    /* 40-bit reversal preamble (0000...) for clean RX timing + AFC lock. */
    for (unsigned i = 0; i < 40u; ++i) psk_tx_bit(out, &nbits, max_bits, false);
    for (size_t i = 0; text && text[i]; ++i) {
        unsigned ch = (unsigned char)text[i];
        if (ch >= 128u) continue;
        uint16_t code = vc_table[ch];
        unsigned mask = 512u;
        while (mask && !(code & mask)) mask >>= 1;
        if (!mask) continue;
        for (; mask; mask >>= 1)
            psk_tx_bit(out, &nbits, max_bits, (code & mask) != 0u);
        psk_tx_bit(out, &nbits, max_bits, false);
        psk_tx_bit(out, &nbits, max_bits, false);
    }
    /* Trailing carrier hold (1111...). */
    for (unsigned i = 0; i < 8u; ++i) psk_tx_bit(out, &nbits, max_bits, true);
    return nbits;
}

#ifdef PSK_TX_SELFTEST
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "psk31_rx.c"
int main(void)
{
    uint8_t bits[128];
    uint16_t n = psk_tx_encode("CQ DE W1AW 73", vc, bits, sizeof bits);
    psk_t rx; psk_set_preset(&rx, 0);
    double ph = 0.2; int sign = 1;
    char got[64] = {0}; unsigned ng = 0;
    for (uint16_t b = 0; b < n; ++b) {
        bool one = (bits[b >> 3] >> (b & 7u)) & 1u;
        if (!one) sign = -sign;
        for (unsigned s = 0; s < 256u; ++s) {
            ph += 6.283185307179586 * 1000.0 / 8000.0;
            double env = sin(3.141592653589793 * (s + 0.5) / 256.0);
            int c = psk31_feed(&rx, (int16_t)(sign * 450.0 * env * sin(ph)));
            if (c >= 0 && ng < sizeof got - 1u) got[ng++] = (char)c;
        }
    }
    assert(strcmp(got, "CQ DE W1AW 73") == 0);
    printf("PSK31 TX loopback PASSED: %u bits -> \"%s\"\n", n, got);
    return 0;
}
#endif
