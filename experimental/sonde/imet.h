/* SPDX-License-Identifier: GPL-3.0-or-later
 * Experimental InterMet iMet-1-RS/iMet-4 Bell 202 telemetry receiver.
 * Packet layout documented in rs1729/RS imet/imet4iq.c. Independent implementation.
 * 8 kHz demodulated FM audio only; no transmitter or AX.25 forwarding.
 */
#ifndef DM32_IMET_H
#define DM32_IMET_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#define IMET_PATHS 8u
#define IMET_MAX_PACKET 30u
typedef struct {
    uint32_t gps_ms, ptu_ms, gps_packets, ptu_packets;
    int32_t lat_e7, lon_e7, altitude_m;
    uint32_t pressure_centi_hpa;
    int16_t temperature_centi_c, ascent_centi_ms;
    uint16_t humidity_centi_pct, frame;
    uint8_t battery_deciv, satellites, hour, minute, second;
    bool gps_valid, ptu_valid, ascent_valid;
} imet_view_t;
typedef struct {
    uint16_t phase;
    uint8_t samples, uart_pos, byte, used, need;
    bool previous;
    int32_t mr, mi, sr, si;
    uint8_t packet[IMET_MAX_PACKET];
} imet_path_t;
typedef struct {
    imet_path_t paths[IMET_PATHS];
    imet_view_t view;
    uint16_t gps_crc, ptu_crc;
} imet_decoder_t;

static inline uint16_t imet_crc(const uint8_t *p, size_t n)
{
    uint16_t c = 0x1d0fu;
    for (size_t i = 0; i < n; ++i) {
        c ^= (uint16_t)p[i] << 8;
        for (unsigned j = 0; j < 8; ++j)
            c = (uint16_t)((c << 1) ^ ((c & 0x8000u) ? 0x1021u : 0u));
    }
    return c;
}
static inline uint16_t imet_u16(const uint8_t *p)
{ return (uint16_t)(p[0] | (uint16_t)p[1] << 8); }
static inline uint32_t imet_u24(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16; }
static inline float imet_float(const uint8_t *p)
{
    uint32_t x = imet_u24(p) | (uint32_t)p[3] << 24;
    float f;
    memcpy(&f, &x, sizeof f);
    return f;
}
// A float in degrees as 1e-7 degree, truncated, in integers: the only other use of double linked its whole library.
// The same value as (int32_t)((double)f * 1e7) for the +-180 the caller has checked (48 bits, exact in a double)
static inline int32_t imet_e7(const uint8_t *p)
{
    uint32_t x = imet_u24(p) | (uint32_t)p[3] << 24;
    unsigned shift = 150u - (x >> 23 & 0xFFu);
    uint64_t v = (uint64_t)((x & 0x7FFFFFu) | 0x800000u) * 10000000u;
    int32_t e7 = shift < 64u ? (int32_t)(v >> shift) : 0;
    return x >> 31 ? -e7 : e7;
}
static inline uint8_t imet_length(uint8_t id)
{
    switch (id) {
    case 1: return 14;
    case 2: return 18;
    case 4: return 20;
    case 5: return 30;
    default: return 0;
    }
}
static inline bool imet_packet(imet_decoder_t *d, const uint8_t *p, size_t n, uint32_t now)
{
    if (!p || n < 4 || p[0] != 1 || n != imet_length(p[1]))
        return false;
    uint16_t crc = imet_crc(p, n - 2);
    if (crc != ((uint16_t)p[n - 2] << 8 | p[n - 1]))
        return false;
    imet_view_t *v = &d->view;
    if (p[1] == 2 || p[1] == 5) {
        float a = imet_float(p + 2), b = imet_float(p + 6);
        unsigned t = p[1] == 5 ? 25u : 13u;
        if (!(a >= -90.0f && a <= 90.0f && b >= -180.0f && b <= 180.0f) ||
            p[t] > 23 || p[t+1] > 59 || p[t+2] > 60)
            return false;
        if (!v->gps_valid || d->gps_crc != crc || now - v->gps_ms >= 500u)
            ++v->gps_packets;
        d->gps_crc = crc;
        v->gps_ms = now; v->gps_valid = true;
        v->lat_e7 = imet_e7(p + 2);
        v->lon_e7 = imet_e7(p + 6);
        v->altitude_m = (int32_t)imet_u16(p + 10) - 5000;
        v->satellites = p[12]; v->hour = p[t]; v->minute = p[t+1]; v->second = p[t+2];
        v->ascent_valid = false;
        if (p[1] == 5) {
            float up = imet_float(p + 21);
            if (up >= -300.0f && up <= 300.0f) {
                v->ascent_centi_ms = (int16_t)(up * 100.0f);
                v->ascent_valid = true;
            }
        }
    } else {
        if (!v->ptu_valid || d->ptu_crc != crc || now - v->ptu_ms >= 500u)
            ++v->ptu_packets;
        d->ptu_crc = crc;
        v->ptu_ms = now; v->ptu_valid = true;
        v->frame = imet_u16(p + 2);
        v->pressure_centi_hpa = imet_u24(p + 4);
        v->temperature_centi_c = (int16_t)imet_u16(p + 7);
        v->humidity_centi_pct = imet_u16(p + 9);
        v->battery_deciv = p[11];
    }
    return true;
}
static inline void imet_init(imet_decoder_t *d)
{
    memset(d, 0, sizeof *d);
    for (unsigned i = 0; i < IMET_PATHS; ++i) {
        d->paths[i].phase = (uint16_t)(i * 1000u);
        d->paths[i].previous = true;
    }
}
static inline void imet_byte(imet_decoder_t *d, imet_path_t *p, uint8_t byte, uint32_t now)
{
    if (!p->used) {
        if (byte == 1) { p->packet[0] = byte; p->used = 1; }
        return;
    }
    if (p->used == 1) {
        p->need = imet_length(byte);
        if (!p->need) { p->used = byte == 1 ? 1 : 0; return; }
    }
    p->packet[p->used++] = byte;
    if (p->used == p->need) {
        bool ok = imet_packet(d, p->packet, p->used, now);
        // Only accept CRC-valid packets. If the last byte might be SOH, resync.
        p->used = !ok && byte == 1 ? 1 : 0;
        p->need = 0;
    }
}
static inline void imet_bit(imet_decoder_t *d, imet_path_t *p, bool bit, uint32_t now)
{
    if (!p->uart_pos) {
        if (p->previous && !bit) { p->uart_pos = 1; p->byte = 0; }
    } else if (p->uart_pos <= 8) {
        if (bit) p->byte |= (uint8_t)(1u << (p->uart_pos - 1));
        ++p->uart_pos;
    } else {
        if (bit) imet_byte(d, p, p->byte, now);
        else { p->used = 0; p->need = 0; }
        p->uart_pos = 0;
    }
    p->previous = bit;
}
static inline void imet_feed(imet_decoder_t *d, const int16_t *pcm, size_t n, uint32_t now)
{
    static const int8_t mc[8] = { 127, 75, -39, -121, -103, 0, 103, 121 }, ms[8] = { 0, 103, 121, 39, -75, -127, -75, 39 };
    static const int8_t sc[8] = { 127, -20, -121, 58, 103, -90, -75, 113 }, ss[8] = { 0, 125, -39, -113, 75, 90, -103, -58 };
    for (size_t k = 0; k < n; ++k) {
        int32_t x = pcm[k] / 256;
        for (unsigned i = 0; i < IMET_PATHS; ++i) {
            imet_path_t *p = &d->paths[i];
            unsigned j = p->samples++;
            if (j < 8) {
                p->mr += x * mc[j]; p->mi += x * ms[j];
                p->sr += x * sc[j]; p->si += x * ss[j];
            }
            p->phase = (uint16_t)(p->phase + 1200u);
            if (p->phase < 8000u) continue;
            p->phase = (uint16_t)(p->phase - 8000u);
            int32_t a = p->mr / 16, b = p->mi / 16, c = p->sr / 16, e = p->si / 16;
            bool bit = a*a + b*b >= c*c + e*e;
            p->mr = p->mi = p->sr = p->si = 0; p->samples = 0;
            imet_bit(d, p, bit, now);
        }
    }
}
#endif
