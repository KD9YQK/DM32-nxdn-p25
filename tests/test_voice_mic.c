// SPDX-License-Identifier: GPL-3.0-or-later
// DM32 voice input regression test with synthetic PCM.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "voice_mic.h"

enum { N = 160, TRIM = 1019 };

static void check_mode(bool m17)
{
	voice_mic_t a, b;
	int16_t x[N] = {0}, y[N], alias[N], first[N];
	voice_mic_reset(&a, TRIM);
	voice_mic_reset(&b, TRIM);
	voice_mic_block(&a, TRIM, m17, x, y, 0);
	voice_mic_block(&a, TRIM, m17, x, y, N);
	voice_mic_block(&b, TRIM, m17, x, alias, N);
	assert(!memcmp(x, y, sizeof x) && a.agc.q8 == MICAGC_START_Q8);
	for (unsigned j = 0; j < 400; j++) {
		for (unsigned i = 0; i < N; i++) {
			if (j < 150)
				x[i] = (i & 4) ? -80 : 80;
			else if (j < 300)
				x[i] = (i & 1) ? INT16_MIN : INT16_MAX;
			else
				x[i] = (i % 3 == 0) ? -120 : 120;
		}
		memcpy(alias, x, sizeof x);
		voice_mic_block(&a, TRIM, m17, x, y, N);
		voice_mic_block(&b, TRIM, m17, alias, alias, N);
		assert(!memcmp(y, alias, sizeof y));
		for (unsigned i = 0; i < N; i++)
			assert(y[i] <= MICLIMIT_CEILING && y[i] >= -MICLIMIT_CEILING);
		if (j == 0)
			memcpy(first, y, sizeof y);
		if (j == 149)
			assert(a.agc.q8 > MICAGC_START_Q8);
		if (j == 299)
			assert(a.agc.q8 == MICLIMIT_UNITY && a.limiter.limited > 0);
	}
	assert(a.previous == (m17 ? x[N-1] : 0));
	assert(a.agc.q8 > MICLIMIT_UNITY);
	voice_mic_reset(&a, TRIM);
	assert(!a.previous && !a.limiter.limited && a.agc.q8 == MICAGC_START_Q8);
	memset(x, 0, sizeof x);
	voice_mic_block(&a, TRIM, m17, x, y, N);
	for (unsigned i = 0; i < N; i++)
		x[i] = (i & 4) ? -80 : 80;
	voice_mic_block(&a, TRIM, m17, x, y, N);
	assert(!memcmp(first, y, sizeof y));
}

int main(void)
{
	check_mode(false);
	check_mode(true);
	puts("Voice AGC, limiter, aliasing, silence, extreme PCM and reset passed");
	return 0;
}
