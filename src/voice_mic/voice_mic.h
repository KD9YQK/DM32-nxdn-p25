// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
// Uses the MIT microphone AGC and peak limiter by RadioFoundry and M17Forge.
// See LICENSES/M17Forge. The callback owns this state, reset at the start of every PTT.
#ifndef VOICE_MIC_H
#define VOICE_MIC_H
#include "micagc.h"
#include "miclimit.h"

typedef struct {
	micagc_t agc;
	miclimit_t limiter;
	int16_t previous;
} voice_mic_t;

static inline void voice_mic_reset(voice_mic_t *v, uint16_t base_q8)
{
	micagc_reset(&v->agc);
	miclimit_reset(&v->limiter, base_q8);
	v->previous = 0;
}

// One 20 ms block. D-STAR keeps the selected TX EQ before this stage.
// M17 applies pre-emphasis with the previous input sample across block boundaries.
static inline void voice_mic_block(voice_mic_t *v, uint16_t base_q8, bool m17,
				   const int16_t *in, int16_t *out, uint16_t samples)
{
	if (!samples)
		return;
	if (m17) {
		int32_t prev = v->previous;
		for (unsigned i = 0; i < samples; i++) {
			int32_t x = in[i];
			// Reserve one bit for emphasis. Restore it with the gain before peak limiting.
			out[i] = (int16_t)((4 * x - 3 * prev) / 8);
			prev = x;
		}
		v->previous = (int16_t)prev;
		in = out;
		base_q8 = base_q8 > UINT16_MAX / 2u ? UINT16_MAX : (uint16_t)(2u * base_q8);
	}
	uint16_t gain = micagc_gain(&v->agc, true, in, samples, base_q8);
	miclimit_block(&v->limiter, gain, in, out, samples);
}
#endif
