// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 M17Forge contributors
// The microphone's AGC for a software vocoder's encoder (M17's Codec 2, D-STAR's MBE): the boards' microphone
// reaches the encoder at about -47 dBFS RMS of speech at a normal distance (Mic gain step 5), far under what the
// encoders model well; a hardware vocoder (DMR's) has its own. With the AGC on, the gain follows the speech toward
// MICAGC_TARGET: down fast, up slowly, held through pauses (a block under MICAGC_GATE at the user's gain), within
// unity..MICAGC_MAX_Q8, starting at MICAGC_START_Q8 at key-up. Off: a fixed MICAGC_MAKEUP_Q8. The result is the gain
// for miclimit_block (miclimit.h), which caps the peaks either way.
//
// Header only and allocation free: an audio callback runs it on its own blocks.
#ifndef MICAGC_H
#define MICAGC_H

#include <stdbool.h>
#include <stdint.h>

#define MICAGC_TARGET		3300u	// speech RMS the AGC aims at, about -20 dBFS
#define MICAGC_GATE		60u	// a block quieter than this (at the user's gain, about -55 dBFS) holds the gain
#define MICAGC_START_Q8		1024u	// +12 dB at key-up
#define MICAGC_MAX_Q8		4096u	// +24 dB
#define MICAGC_FALL_Q8		228u	// -1 dB a block at most
#define MICAGC_RISE_Q8		262u	// +0.2 dB a block at most (5 dB a second)
#define MICAGC_MAKEUP_Q8	1024u	// +12 dB with the AGC off

typedef struct {
	uint32_t q8;	// the AGC's gain, Q8
} micagc_t;

static inline uint32_t micagc_isqrt(uint32_t v)
{
	uint32_t r = 0, b = 1u << 30;

	while (b > v)
		b >>= 2;
	while (b != 0) {
		if (v >= r + b) {
			v -= r + b;
			r = (r >> 1) + b;
		} else {
			r >>= 1;
		}
		b >>= 2;
	}
	return r;
}

// At key-up
static inline void micagc_reset(micagc_t *a)
{
	a->q8 = MICAGC_START_Q8;
}

// The gain for this block (n samples), Q8, the user's set_q8 included
static inline uint16_t micagc_gain(micagc_t *a, bool on, const int16_t *blk, unsigned n, uint16_t set_q8)
{
	uint64_t sum = 0;
	uint32_t rms, want;

	if (!on) {
		want = (uint32_t)set_q8 * MICAGC_MAKEUP_Q8 / 256u;
		return (uint16_t)(want > 0xFFFFu ? 0xFFFFu : want);
	}
	for (unsigned i = 0; i < n; i++)
		sum += (uint64_t)((int32_t)blk[i] * blk[i]);
	rms = micagc_isqrt((uint32_t)(sum / n)) * set_q8 / 256u;	// at the user's gain
	if (rms >= MICAGC_GATE) {
		want = MICAGC_TARGET * 256u / rms;
		if (want < a->q8) {
			uint32_t floor = a->q8 * MICAGC_FALL_Q8 / 256u;

			a->q8 = want > floor ? want : floor;
		} else {
			uint32_t up = a->q8 * MICAGC_RISE_Q8 / 256u;

			if (up == a->q8)
				up++;
			a->q8 = want < up ? want : up;
		}
		if (a->q8 < 256u)
			a->q8 = 256u;
		if (a->q8 > MICAGC_MAX_Q8)
			a->q8 = MICAGC_MAX_Q8;
	}
	want = (uint32_t)set_q8 * a->q8 / 256u;
	return (uint16_t)(want > 0xFFFFu ? 0xFFFFu : want);
}

#endif
