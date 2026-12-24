// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Deterministic baseband fixtures. No transmitter or hardware access.
#include "data_rx.h"
#include "acars_dm32_audio.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static data_rx_t rx;
static unsigned char stream[8192];
static unsigned size;
static void bit(unsigned b) { assert(size < sizeof stream); stream[size++] = b & 1; }
static void msb(unsigned w) { for (int i = 31; i >= 0; --i) bit(w >> i); }
static void lsb(unsigned w, unsigned n) { while (n--) { bit(w); w >>= 1; } }
static void start(unsigned mode)
{
	memset(&rx, 0, sizeof rx);
	data_reset(&rx, mode);
	size = 0;
}
static void sample(int x)
{
	int16_t s = x;
	data_feed(&rx, &s, 1);
}

static unsigned codeword(unsigned w)
{
	uint32_t data = w << 11;
	uint32_t r = data;
	for (int i = 31; i >= 11; --i)
		if (r & (1u << i))
			r ^= 0xed2u << (i - 11);
	return (data | r) + __builtin_parity(data | r);
}

static uint32_t filter, fixed_rate;
static void page(unsigned rate, int sign, unsigned offset, bool numeric, unsigned flip)
{
	start(DATA_POCSAG);
	rx.d.page.ric_plus_one = filter | (fixed_rate << 22);
	for (unsigned i = 0; i < 576; ++i) bit(i);
	msb(0x7cd215d8);
	for (unsigned i = 0; i < 4; ++i) msb(0x7a89c197);
	msb(codeword((12345 << 2) + (numeric ? 0 : 3)));
	unsigned data = 0;
	const char *msg = numeric ? "27193" : "HELLO";
	for (unsigned i = 0; i < 40; ++i) {
		int width = numeric ? 4 : 7;
		unsigned c = i < 5u * width ? (unsigned)msg[i / width] : 0;
		data = (data << 1) | ((c >> (i % width)) & 1);
		if (i % 20 == 19) {
			msb(codeword(0x100000 | data) ^ flip);
			data = 0;
			if (numeric) break;
		}
	}
	msb(0x7a89c197);
	msb(0x7a89c197);
	for (unsigned k = offset; k / 8000 < size; k += rate)
		sample(sign * (stream[k / 8000] ? 8000 : -8000) + 920);
	if ((fixed_rate && rate != (unsigned[]){0,512,1200,2400}[fixed_rate]) || flip == 7 || (filter && filter != 98763)) {
		assert(!rx.last.sequence);
		return;
	}
	char expected[64];
	snprintf(expected, sizeof expected, "98762/%c %u %s", numeric ? 'A' : 'D', rate, msg);
	if (strcmp(rx.last.s, expected))
		fprintf(stderr,"page %s vs %s\n", rx.last.s, expected);
	assert(!strcmp(rx.last.s, expected));
}

static uint16_t check(uint16_t crc, unsigned c)
{
	for (int i = 0; i < 8; i++, c >>= 1)
		crc = ((crc ^ c) & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1;
	return crc;
}

static int acars(int offset, int phase, int corrupt, bool gap)
{
	start(DATA_ACARS);
	for (int i = 0; i < 128; ++i) bit(1);
	lsb(0x011616, 24);
	const char *msg = "2.N1234A!H1A\002TEST MESSAGE\003";
	unsigned crc = 0;
	while (*msg) {
		unsigned c = *msg++;
		c |= !__builtin_parity(c) << 7;
		lsb(c, 8);
		crc = check(crc, c);
	}
	lsb(crc ^ corrupt, 16);
	lsb(0x7f, 8);
	// Integrate the two instantaneous frequencies with fractional edges.
	unsigned t = 0, prev = 1;
	for (unsigned j = 0; j < size; ++j) {
		for (int k = 0; k < 20; ++k) {
			if (t++ % 6 == (unsigned)offset)
				sample(11500 * sin(phase * 3.141592653589793 / 20) + 380);
			phase = (phase + (prev == stream[j] ? 2 : 1)) % 40;
		}
		if (gap && j == 290) data_reset(&rx, DATA_ACARS);
		prev = stream[j];
	}
	if (gap || corrupt) {
		assert(!rx.last.sequence);
		return 0;
	}
	if (!rx.last.sequence) return 0;
	assert(!strcmp(rx.last.s,".N1234A H1 TEST MESSAGE"));
	return 1;
}

// What the radio's receiver and its audio filters make of a block
static void acars_radio(const int16_t *audio)
{
	start(DATA_ACARS);
	for (unsigned i = 0; i < 10 * 1024; ++i)
		sample(audio[i % 1024]);
	assert(rx.last.sequence >= 8 && !strcmp(rx.last.s, ".EC-TST Q0 "));
}

static void avlc_byte(unsigned char c, unsigned *ones)
{
	for (int k = 0; k < 8; ++k) {
		unsigned b = (c >> k) & 1;
		bit(b);
		*ones = b ? *ones + 1 : 0;
		if (*ones == 5) {
			bit(0);
			*ones = 0;
		}
	}
}

static void vdl(int delay, int sign, int corrupt, unsigned repeat, bool shaped)
{
	start(DATA_VDL2);
	uint8_t frame[] = {0x10,2,3,5,0xfc,0x37,0x35,1,3,'V','D','L','2',' ','T','E','S','T'};
	unsigned crc = 0xffff, ones = 0;
	lsb(0x7e,8);
	for (unsigned j = 0; j < sizeof frame + repeat; ++j) {
		unsigned c = j < sizeof frame ? frame[j] : 'X';
		crc = check(crc, c);
		avlc_byte(c, &ones);
	}
	crc ^= 0xffff ^ corrupt;
	avlc_byte(crc, &ones);
	avlc_byte(crc >> 8, &ones);
	lsb(0x7e,8);
	unsigned n = (size + 7) / 8;
	unsigned char data[500] = {0};
	for (unsigned i = 0; i < size; ++i)
		data[i / 8] |= stream[i] << (i % 8);
	unsigned head = size << 3;
	size = 0;
	lsb(head,20);
	unsigned masks[] = {0xfff00,0xff0fc,0xf0ce3,0xccadb,0xaa796};
	for (int j = 0; j < 5; ++j) bit(__builtin_parity(head & masks[j]));
	for (unsigned i = 0; i < n && i < 249; ++i) {
		lsb(data[i], 8);
		if (i + 249 < n) lsb(data[i + 249], 8);
	}
	lsb(0,24);
	int reg[15] = {1,1,0,1,0,0,1,0,1,0,1,1,0,0,1};
	for (unsigned j = 0; j < size; ++j) {
		int pn = reg[0] ^ reg[14];
		for (int i = 14; i; --i) reg[i] = reg[i-1];
		stream[j] ^= reg[0] = pn;
	}
	int steps[2048] = {0,3,2,-4,0,1,-2,4,1,-1,2,-3,-2,-3,-1,3};
	static const int decode[] = {0,1,3,2,-1,-2,4,-3};
	for (unsigned j = 0; j+2 < size; j += 3)
		steps[16+j/3] = decode[4*stream[j] + 2*stream[j+1] + stream[j+2]];
	if (shaped) {
		// Generate a raised-cosine D8PSK complex envelope and take phase
		// differences across adjacent 32 kHz samples (ideal discriminator).
		const double pi = 3.141592653589793;
		double ii[2048], qq[2048], prev = 0;
		int rot = 0;
		int end = 16 + (int)size / 3;
		for (int j = 0; j < end; j++) {
			rot += steps[j];
			ii[j] = cos(rot * pi / 4);
			qq[j] = sin(rot * pi / 4);
		}
		for (int k = delay; k < end * 64; k += 21) {
			double t = k / 64.0, re = 0, im = 0;
			for (int j = (int)t - 8; j <= (int)t + 8; ++j) {
				if (j < 0 || j >= end) continue;
				double d = t - j;
				double w = d == 0 ? 1 : sin(pi*d)/(pi*d)*cos(0.6*pi*d)/(1 - 1.44*d*d);
				re += w*ii[j];
				im += w*qq[j];
			}
			double now = atan2(im,re);
			double phase = remainder(now - prev, 2*pi);
			if (k != delay)
				sample(sign * 3000 * 64/21 * phase / (pi/4) + 310);
			prev = now;
		}
	} else {
		for (unsigned i = delay; i / 64 < 16 + size / 3; i += 21) {
			int sum = 0;
			for (int k = 0; k < 21; ++k)
				sum += steps[(i+k)/64];
			sample(sign * 3000 * sum / 21 + 310);
		}
	}
	if (corrupt) assert(!rx.last.sequence);
	else {
		if (!rx.last.sequence)
			fprintf(stderr,"VDL delay %d length %d count %d gain %d lock %d\n",
				delay,rx.d.vdl.length,rx.d.vdl.count,rx.d.vdl.gain,rx.d.vdl.lock);
		assert(!strncmp(rx.last.s, "FC373501 VDL2 TEST", 18));
	}
}

int main(void)
{
	printf("Decoder storage %zu bytes\n", sizeof rx);
	assert(codeword(0x7a89c197u >> 11) == 0x7a89c197);
	for (int i = 0; i < 32; ++i)
		for (int j = 0; j < 32; ++j) {
			uint32_t w = 0x7a89c197u ^ ((1u << i) | (1u << j));
			assert(dr_repair(&w) && w == 0x7a89c197u);
		}
	unsigned rates[] = {512,1200,2400};
	for (int j = 0; j < 3; ++j)
		for (int sign = -1; sign <= 1; sign += 2)
			for (unsigned k = 0; k < 8000; k += 1000)
				for (int i = 0; i < 2; ++i)
					page(rates[j],sign,k,i,0x40010);
	page(1200,1,0,false,7);
	for (unsigned j = 0; j < 3; ++j) {
		filter = 98763;
		for (fixed_rate = 1; fixed_rate <= 3; ++fixed_rate)
			page(rates[j], 1, 0, false, 0);
		fixed_rate = 0;
		page(rates[j], 1, 0, false, 0);
		filter = 98762;
		page(rates[j], -1, 0, true, 0);
		filter = 1;
		page(rates[j], 1, 0, false, 0);
	}
	puts("POCSAG OK");
	int hits = 0;
	for (int i = 0; i < 6; ++i)
		for (int j = 0; j < 20; ++j)
			hits += acars(i,j,0,false);
	printf("ACARS %d / 120\n", hits);
	acars(1,3,1,false);
	acars(1,3,0,true);
	acars_radio(dm32_audio);
	acars_radio(dm32_audio_strong);
	puts("ACARS from a DM-32UV OK");
	for (int shaped = 0; shaped < 2; ++shaped) {
		for (int j = 0; j < 21; ++j)
			for (int sign = -1; sign <= 1; sign += 2)
				vdl(j,sign,0,0,shaped);
		vdl(0,1,1,0,shaped);
		vdl(0,1,0,246,shaped);
	}
	puts("VDL2 OK");
	assert(hits == 120);
	return 0;
}
