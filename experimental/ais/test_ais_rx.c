// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic AIS bursts, through a modulator, a noisy channel and an FM discriminator written for this test alone.
//   cc -O2 -Wall -Wextra -Werror experimental/ais/test_ais_rx.c -lm -o build/test_ais && build/test_ais [-v]
#include "ais_rx.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define OS	30		// modulator steps a bit: 288 kHz, 9 for each receiver sample
static uint8_t bits[2048], levels[2048];
static unsigned nbits;
static void put(unsigned b) { assert(nbits < sizeof bits); bits[nbits++] = b & 1u; }

static void field(uint8_t *f, unsigned at, unsigned n, int32_t v)
{
	for (unsigned i = 0; i < n; i++)
		if ((uint32_t)v >> (n - 1u - i) & 1u)
			f[(at + i) / 8u] |= (uint8_t)(0x80u >> (at + i) % 8u);
}
static void text(uint8_t *f, unsigned at, unsigned n, const char *s)
{
	for (unsigned i = 0; i < n; i++)
		field(f, at + 6u * i, 6, *s ? *s++ & 63 : 0);
}

static void burst(const uint8_t *msg, unsigned len, unsigned damage)
{
	uint8_t d[64];
	memcpy(d, msg, len);
	uint16_t fcs = (uint16_t)~ais_fcs(msg, len);
	d[len] = (uint8_t)fcs;
	d[len + 1] = (uint8_t)(fcs >> 8);
	if (damage)
		d[5] ^= (uint8_t)damage;
	nbits = 0;
	for (unsigned i = 0; i < 24; i++) put(i);
	for (unsigned i = 0; i < 8; i++) put(0x7eu >> i);
	unsigned ones = 0;
	for (unsigned i = 0; i < 8u * (len + 2u); i++) {
		unsigned b = d[i / 8u] >> i % 8u & 1u;
		put(b);
		ones = b ? ones + 1u : 0;
		if (ones == 5u) {
			put(0);
			ones = 0;
		}
	}
	for (unsigned i = 0; i < 8; i++) put(0x7eu >> i);
	for (unsigned i = 0; i < 4; i++) put(0);
	unsigned l = 0;
	for (unsigned i = 0; i < nbits; i++)
		levels[i] = (uint8_t)(l ^= !bits[i]);
}

static double gauss(void)
{
	double u = (rand() + 1.0) / (RAND_MAX + 2.0), v = rand() / (double)RAND_MAX;
	return sqrt(-2 * log(u)) * cos(2 * M_PI * v);
}

// The burst after and before noise alone. cn: carrier to noise in 25 kHz, dB; offset in Hz; sign: the discriminator's
static bool receive(ais_rx_t *r, double cn, double offset, int sign, unsigned shift)
{
	enum { TAPS = 91 };
	static double g[OS * 3 + 1], h[TAPS], ring[TAPS][2];
	static bool made;
	if (!made) {
		double sum = 0, s = sqrt(log(2)) / (2 * M_PI * 0.4);
		for (int i = 0; i <= OS * 3; i++) {
			double t = (i - OS * 1.5) / OS;
			sum += g[i] = exp(-t * t / (2 * s * s));
		}
		for (int i = 0; i <= OS * 3; i++) g[i] /= sum;
		sum = 0;
		for (int i = 0; i < TAPS; i++) {	// the channel filter: 8.5 kHz each side
			double t = i - (TAPS - 1) / 2.0, w = 2 * 8500.0 / (9600 * OS);
			sum += h[i] = (t == 0 ? w : sin(M_PI * w * t) / (M_PI * t)) * (0.54 + 0.46 * cos(2 * M_PI * t / (TAPS - 1)));
		}
		for (int i = 0; i < TAPS; i++) h[i] /= sum;
		made = true;
	}
	double noise = sqrt(0.5 * pow(10, -cn / 10) * (9600.0 * OS / 25000.0)), phase = 0, li = 1, lq = 0;
	int lead = 60 * OS + (int)shift, total = lead + (int)(nbits + 60u) * OS;
	bool got = false;
	for (int t = 0; t < total; t++) {
		int k = t - lead;
		bool on = k >= 0 && k < (int)nbits * OS;
		double f = 0;
		if (on)
			for (int i = 0; i <= OS * 3; i++) {
				int b = (k - i + OS * 3 / 2);
				b = b < 0 ? 0 : b / OS;
				f += g[i] * (levels[b < (int)nbits ? b : (int)nbits - 1] ? 1 : -1);
			}
		phase += 2 * M_PI * (2400 * f + offset) / (9600.0 * OS);
		ring[t % TAPS][0] = (on ? cos(phase) : 0) + noise * gauss();
		ring[t % TAPS][1] = (on ? sin(phase) : 0) + noise * gauss();
		if (t % (OS * 3 / 10))
			continue;
		double i0 = 0, q0 = 0;
		for (int i = 0; i < TAPS; i++) {
			const double *z = ring[((t - i) % TAPS + TAPS) % TAPS];
			i0 += h[i] * z[0];
			q0 += h[i] * z[1];
		}
		double d = atan2(q0 * li - i0 * lq, i0 * li + q0 * lq) * AIS_RATE / (2 * M_PI);	// Hz
		li = i0; lq = q0;
		double pcm = sign * d * 1.6;
		got |= ais_sample(r, (int)(pcm > 32767 ? 32767 : pcm < -32768 ? -32768 : pcm));
	}
	return got;
}

int main(int argc, char **argv)
{
	(void)argv;
	ais_rx_t r;
	ais_station_t s;
	memset(&r, 0, sizeof r);
	ais_reset(&r);

	uint8_t pos[21] = {0}, stat[53] = {0}, part[21] = {0}, b18[21] = {0};
	field(pos, 0, 6, 1); field(pos, 8, 30, 224123450); field(pos, 38, 4, 7); field(pos, 50, 10, 114);
	field(pos, 61, 28, -5232420); field(pos, 89, 27, 25344360); field(pos, 116, 12, 2451); field(pos, 128, 9, 511);
	field(stat, 0, 6, 5); field(stat, 8, 30, 224123450); text(stat, 70, 7, "EA1234"); text(stat, 112, 20, "MAR DE VIGO");
	field(stat, 232, 8, 30); text(stat, 302, 20, "VIGO"); 
	field(b18, 0, 6, 18); field(b18, 8, 30, 224999001); field(b18, 46, 10, 1023); field(b18, 57, 28, 181 * 600000);
	field(b18, 85, 27, 91 * 600000); field(b18, 112, 12, 3600);
	field(part, 0, 6, 24); field(part, 8, 30, 224999001); field(part, 38, 2, 0); text(part, 40, 20, "BREAMO 2");

	ais_new(&s, 224123450);
	for (int sign = -1; sign <= 1; sign += 2)	// either way up, off frequency, at any instant
		for (int off = -900; off <= 900; off += 900)
			for (unsigned shift = 0; shift < 30; shift += 7) {
				burst(pos, sizeof pos, 0);
				assert(receive(&r, 40, off, sign, shift) && r.len == sizeof pos && !memcmp(r.frame, pos, sizeof pos));
				burst(stat, sizeof stat, 0);
				assert(receive(&r, 40, off, sign, shift) && r.len == sizeof stat);
			}
	assert(r.bad == 0);
	assert(ais_take(pos, sizeof pos, &s) && s.status == 7 && s.speed == 114 && s.course == 2451);
	assert(abs(s.lat_e7 - 422406000) < 2 && abs(s.lon_e7 + 87207000) < 2);
	assert(ais_take(stat, sizeof stat, &s) && !strcmp(s.name, "MAR DE VIGO") && !strcmp(s.call, "EA1234"));
	assert(!strcmp(s.dest, "VIGO") && s.type == 30 && s.speed == 114 && ais_mmsi(pos) == 224123450);
	ais_new(&s, 224999001);
	assert(ais_take(b18, sizeof b18, &s) && s.lat_e7 == AIS_NO_POS && s.speed == AIS_NO_SPEED && s.kind == AIS_SHIP_B);
	assert(ais_take(part, sizeof part, &s) && !strcmp(s.name, "BREAMO 2"));
	assert(!ais_take(pos, 10, &s));

	uint16_t good = r.good;
	burst(pos, sizeof pos, 0x10);	// damaged: counted, not given
	assert(!receive(&r, 40, 0, 1, 0) && r.bad == 1 && r.good == good);

	srand(1);
	for (int cn = 6; cn <= 16; cn += 2) {
		unsigned ok = 0, okl = 0;
		for (unsigned i = 0; i < 100; i++) {
			burst(pos, sizeof pos, 0);
			ok += receive(&r, cn, 300, 1, (unsigned)rand() % 30u);
			burst(stat, sizeof stat, 0);
			okl += receive(&r, cn, 300, 1, (unsigned)rand() % 30u);
		}
		if (argc > 1)
			printf("C/N %2d dB: position %3u %%, static %3u %%\n", cn, ok, okl);
		assert(cn < 16 || (ok >= 97 && okl >= 95));
	}
	r.good = r.bad = 0;
	for (unsigned i = 0; i < 32000u * 120u; i++) {	// two minutes of noise: no message comes out of it
		int x = (int)(9000 * gauss());
		assert(!ais_sample(&r, x > 32767 ? 32767 : x < -32768 ? -32768 : x));
	}
	printf("AIS: passed (state %zu bytes, %u false frames in 2 min of noise)\n", sizeof r, r.bad);
	return 0;
}
