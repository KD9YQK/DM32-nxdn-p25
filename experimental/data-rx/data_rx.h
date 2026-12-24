// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Single-owner, integer PCM receiver. Keep the last verified message across
// audio gaps, but never join two fragments across a missed modem interrupt.
#ifndef RADIO_DATA_RX_H
#define RADIO_DATA_RX_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

enum { DATA_ACARS = 1, DATA_VDL2, DATA_POCSAG };

typedef struct {
	char s[241];
	uint8_t len, sequence;
} data_text_t;

static void dr_publish(data_text_t *out, data_text_t *t)
{
	t->sequence = out->sequence + 1;
	*out = *t;
}

static void dr_put(data_text_t *t, unsigned c)
{
	if (t->len < sizeof t->s - 1) {
		t->s[t->len++] = c >= 32 && c < 127 ? (char)c : ' ';
		t->s[t->len] = 0;
	} else {
		t->s[t->len - 1] = '>';
	}
}

static void dr_number(data_text_t *t, uint32_t n)
{
	uint32_t div = 1;
	while (n / div >= 10)
		div *= 10;
	while (div) {
		dr_put(t, '0' + n / div % 10);
		div /= 10;
	}
}

static unsigned dr_parity(uint32_t x)
{
	x ^= x >> 16;
	x ^= x >> 8;
	x ^= x >> 4;
	return (0x6996u >> (x & 15)) & 1;
}

static uint16_t dr_crc(uint16_t v, uint8_t b)
{
	v ^= b;
	for (unsigned i = 0; i < 8; ++i)
		v = (v >> 1) ^ ((v & 1) ? 0x8408 : 0);
	return v;
}

// ITU-R M.584. Track all three baud rates until a batch sync locks one.
// A transition belongs midway between the two samples bracketing it.
typedef struct {
	uint32_t word;
	int phase;
} dr_clock_t;

typedef struct {
	dr_clock_t clocks[3];
	uint32_t ric_plus_one; // bits 0..21 RIC + 1 or 0 for all, bits 22..23 rate index or 0 for auto
	int32_t dc;
	uint8_t lock, slot, bits, value, used, width;
	bool inverted, last, addressed;
} dr_pocsag_t;

static uint16_t dr_bch(uint32_t word)
{
	uint32_t v = word >> 1;
	for (int i = 30; i >= 10; --i)
		if (v & (1u << i))
			v ^= 0x769u << (i - 10);
	return v;
}

// Extended BCH(31,21) has distance six. Correct one or two flipped bits
// including overall parity. Never turn an uncorrectable word into text.
static bool dr_repair(uint32_t *word)
{
	uint16_t syn = dr_bch(*word);
	bool odd = dr_parity(*word);
	if (!syn && !odd)
		return true;
	uint16_t a = 0;
	for (unsigned i = 0; i < 32; ++i) {
		if (odd && syn == a) {
			*word ^= 1u << i;
			return true;
		}
		if (!odd) {
			uint16_t b = 0;
			for (unsigned j = 0; j < i; ++j) {
				if ((a ^ b) == syn) {
					*word ^= (1u << i) | (1u << j);
					return true;
				}
				b = j == 0 ? 1 : (b << 1) ^ ((b & 512) ? 0x769 : 0);
			}
		}
		a = i == 0 ? 1 : (a << 1) ^ ((a & 512) ? 0x769 : 0);
	}
	return false;
}

static void dr_page_word(dr_pocsag_t *p, uint32_t w, unsigned rate, data_text_t *t, data_text_t *out)
{
	if (p->slot == 16) {
		if (dr_repair(&w) && w == 0x7cd215d8u)
			p->slot = 0;
		else
			p->lock = 0;
		return;
	}
	unsigned slot = p->slot++;
	if (!dr_repair(&w)) {
		p->addressed = false;
		return;
	}
	if (!(w >> 31)) {
		if (p->addressed)
			dr_publish(out, t);
		uint32_t ric = (w >> 13) * 8 + slot / 2;
		p->addressed = w != 0x7a89c197u && (!(p->ric_plus_one & 0x3fffffu) || (p->ric_plus_one & 0x3fffffu) == ric + 1);
		if (!p->addressed)
			return;
		unsigned fn = (w >> 11) & 3;
		p->width = fn == 0 ? 4 : 7;
		p->value = p->used = t->len = 0;
		dr_number(t, ric);
		dr_put(t, '/');
		dr_put(t, 'A' + fn);
		dr_put(t, ' ');
		dr_number(t, rate);
		dr_put(t, ' ');
	} else if (p->addressed) {
		for (int i = 30; i >= 11; --i) {
			p->value |= ((w >> i) & 1) << p->used++;
			if (p->used == p->width) {
				if (p->width == 4)
					dr_put(t, "0123456789*U -)("[p->value]);
				else if (p->value && p->value != 4)
					dr_put(t, p->value);
				p->used = p->value = 0;
			}
		}
	}
}

static void dr_page_sample(dr_pocsag_t *p, int x, data_text_t *t, data_text_t *out)
{
	static const uint16_t baud[] = {512, 1200, 2400};
	p->dc += x - (p->dc >> 9);
	bool high = x > (p->dc >> 9);
	for (unsigned i = 0; i < 3; ++i) {
		unsigned fixed = p->ric_plus_one >> 22;
		if (fixed && fixed != i + 1)
			continue;
		dr_clock_t *c = &p->clocks[i];
		int rate = baud[i];
		if (high != p->last) {
			int e = c->phase + rate / 2;
			c->phase -= (e > 4000 ? e - 8000 : e) / 4;
		}
		int before = c->phase;
		c->phase += rate;
		if (c->phase >= 8000)
			c->phase -= 8000;
		if (before >= 4000 || c->phase < 4000)
			continue;
		c->word = c->word * 2 + high;
		if (!p->lock) {
			uint32_t diff = c->word ^ 0x7cd215d8u;
			bool inv = (diff & 7) == 3 || (diff & 7) >= 5;
			if (inv)
				diff = ~diff;
			if (diff & (diff - 1))
				continue;
			p->inverted = inv;
			p->lock = i + 1;
			p->bits = p->slot = 0;
			p->addressed = false;
		} else if (p->lock == i + 1 && ++p->bits == 32) {
			p->bits = 0;
			dr_page_word(p, p->inverted ? ~c->word : c->word, rate, t, out);
		}
	}
	p->last = high;
}

// VHF ACARS. Seven taps of a raised cosine at 1800 Hz give the audio in
// quadrature; a second set is a third of a sample late. Three samples on,
// that one is a whole bit (10/3 samples) behind, where a repeated bit
// (2400 Hz) has turned 360 degrees and a changed one (1200 Hz) 180. The sign
// of the dot product tells them apart. A difference of samples for the
// quadrature leaves too little margin for the receiver's audio filters.
typedef struct {
	uint32_t shift, quality;
	int phase;
} dr_msk_t;

typedef struct {
	dr_msk_t lane[5];
	int16_t x[7], xi[3], xq[3];
	int pos, soft;
	uint16_t crc;
	uint8_t lock, bits, bytes, bcs, at;
} dr_acars_t;

static void dr_acars_byte(dr_acars_t *a, uint8_t b, data_text_t *t, data_text_t *out)
{
	a->crc = dr_crc(a->crc, b);
	if (a->bcs) {
		if (!--a->bcs) {
			if (!a->crc)
				dr_publish(out, t);
			a->lock = 0;
		}
		return;
	}
	unsigned c = b & 127;
	if (!dr_parity(b) || a->bytes >= 234) {
		a->lock = 0;
		return;
	}
	unsigned n = a->bytes++;
	if (n >= 12 && (c == 3 || c == 23)) {
		a->bcs = 2;
	} else if (n == 12 && c != 2) {
		a->lock = 0;
	} else if ((n >= 1 && n <= 7) || n == 9 || n == 10 || n >= 13) {
		dr_put(t, c);
		if (n == 7 || n == 10)
			dr_put(t, ' ');
	}
}

static void dr_acars_sample(dr_acars_t *a, int x, data_text_t *t, data_text_t *out)
{
	static const int16_t tap[4][7] = {
		{ -6, -95, 33, 256, 33, -95, -6 },
		{ 11, -31, -205, 0, 205, 31, -11 },
		{ 0, -63, -54, 223, 137, -97, -28 },
		{ 1, 10, -166, -114, 189, 97, -20 },
	};
	int v[4];
	a->x[a->at] = x;
	for (unsigned f = 0; f < 4; ++f) {
		int32_t sum = 0;
		for (unsigned k = 0; k < 7; ++k)
			sum += a->x[(a->at + 7 - k) % 7] * tap[f][k];
		v[f] = sum >> 12;
	}
	a->at = (a->at + 1) % 7;
	int k = a->pos;
	int dot = (v[0] * a->xi[k] >> 3) + (v[1] * a->xq[k] >> 3);
	a->xi[k] = v[2];
	a->xq[k] = v[3];
	a->pos = (k + 1) % 3;
	for (unsigned i = 0; i < 5; ++i) {
		dr_msk_t *m = &a->lane[i];
		// The five phases are staggered by 2/10 of a bit.
		m->phase += 3;
		if (m->phase < 10)
			continue;
		m->phase -= 10;
		int soft = (3 - m->phase) * dot + m->phase * a->soft;
		m->quality += (unsigned)(soft < 0 ? -soft : soft) - (m->quality >> 4);
		unsigned bit = (m->shift >> 31) ^ (soft < 0);
		m->shift = (m->shift >> 1) | (bit << 31);
		uint32_t sync = m->shift >> 8;
		if (!a->bytes && !a->bits && (sync == 0x011616 || sync == 0xfee9e9) &&
		    (!a->lock || m->quality > a->lane[a->lock - 1].quality)) {
			if (sync != 0x011616)
				m->shift = ~m->shift;
			a->lock = i + 1;
			a->crc = t->len = a->bcs = 0;
		} else if (a->lock == i + 1 && ++a->bits == 8) {
			a->bits = 0;
			dr_acars_byte(a, m->shift >> 24, t, out);
			if (!a->lock)
				a->bytes = 0;
		}
	}
	a->soft = dot;
}

// ICAO Annex 10 Vol III, 6.4.2-3. Integrating instantaneous frequency
// over one symbol gives its differential phase. Search six symbol clocks
// in parallel, fitting gain, polarity and DC on the known phase steps.
typedef struct {
	int16_t hist[15];
	int sum;
	uint8_t pos, phase;
} dr_phase_t;

typedef struct {
	dr_phase_t lane[6];
	int gain, offset, error;
	uint32_t header;
	uint16_t pn, length, count;
	uint8_t lock, hbits;
	// Two 249-octet systematic rows. Parity octets come after all data.
	uint8_t raw[498];
} dr_vdl_t;

static int dr_abs(int x) { return x < 0 ? -x : x; }

static void dr_train(dr_vdl_t *v, dr_phase_t *p, unsigned lane)
{
	// Skip the first reference symbol. The 180-degree step may wrap
	// either way, so exclude it from the least-squares gain estimate.
	static const int8_t steps[15] = {3,2,4,0,1,-2,4,1,-1,2,-3,-2,-3,-1,3};
	int sum = 0, xy = 0;
	for (int i = 0; i < 15; ++i) {
		if (steps[i] == 4)
			continue;
		int x = p->hist[(p->pos + i) % 15];
		sum += x;
		xy += x * steps[i];
	}
	// sum(steps) = 0, sum(steps^2) = 56 (ignoring both half turns).
	int gain = xy / 56, dc = sum / 13, unit = dr_abs(gain);
	if (unit < 12)
		return;
	int error = 0;
	for (int i = 0; i < 15; ++i) {
		int x = p->hist[(p->pos + i) % 15] - dc;
		error += steps[i] == 4 ? dr_abs(dr_abs(x) - 4 * unit) : dr_abs(x - steps[i] * gain);
		if (error > 6 * unit)
			return;
	}
	error = 256 * error / unit;
	if (v->lock && error >= v->error)
		return;
	v->lock = lane + 1;
	v->gain = gain;
	v->offset = dc;
	v->error = error;
	v->header = v->count = v->length = 0;
	v->pn = 0x6959;
}

static bool dr_header(dr_vdl_t *v)
{
	// Syndrome columns in transmission order (P1 in bit zero).
	static const uint8_t columns[] = {12,28,18,10,26,6,14,30,17,25,21,13,3,19,11,27,7,23,15,31,1,2,4,8,16};
	unsigned syn = 0;
	for (unsigned i = 0; i < 25; ++i)
		if ((v->header >> i) & 1)
			syn ^= columns[i];
	if (syn) {
		unsigned i = 0;
		while (i < 25 && columns[i] != syn)
			++i;
		if (i == 25)
			return false;
		v->header ^= 1u << i;
	}
	unsigned length = (v->header >> 3) & 0x1ffff;
	if ((v->header & 7) || length < 104 || length > sizeof v->raw * 8)
		return false;
	v->length = length;
	return true;
}

// Scan flag-delimited AVLC frames after deinterleaving. Delay by one
// flag so flag bits never enter the HDLC destuffer or the running FCS.
static void dr_avlc(dr_vdl_t *v, data_text_t *t, data_text_t *out)
{
	static const char hex[] = "0123456789ABCDEF";
	uint8_t window = 0, byte = 0, ones = 0, bits = 0;
	unsigned bytes = 0, since = 0;
	uint16_t crc = 0xffff;
	bool in = false;
	for (unsigned i = 0; i < v->length; ++i) {
		unsigned bit = (v->raw[i / 8] >> (i % 8)) & 1;
		unsigned old = window & 1;
		window = (window >> 1) | (bit << 7);
		if (in && ++since > 8) {
			if (!old && ones == 5) {
				ones = 0;
			} else {
				ones = old ? ones + 1 : 0;
				if (ones > 5)
					in = false;
				byte = (byte >> 1) | (old << 7);
				if (++bits == 8) {
					bits = 0;
					crc = dr_crc(crc, byte);
					// The four source address octets in wire order,
					// then the information field without its final FCS.
					if (bytes >= 4 && bytes < 8) {
						dr_put(t, hex[byte >> 4]);
						dr_put(t, hex[byte & 15]);
					} else if (bytes == 8) {
						dr_put(t, ' ');
					} else if (bytes > 8) {
						dr_put(t, byte & 127);
					}
					++bytes;
				}
			}
		}
		if (window != 0x7e || i < 7)
			continue;
		if (in && !bits && bytes >= 11 && crc == 0xf0b8) {
			if (bytes <= 240) {
				t->len -= 2;
				t->s[t->len] = 0;
			}
			dr_publish(out, t);
		}
		in = true;
		since = bytes = bits = ones = t->len = 0;
		crc = 0xffff;
	}
}

static void dr_symbol(dr_vdl_t *v, int value, data_text_t *t, data_text_t *out)
{
	int x = value - v->offset;
	if (v->gain < 0)
		x = -x;
	int unit = dr_abs(v->gain);
	int step = (dr_abs(x) + unit / 2) / unit;
	// A deep amplitude null can make a half-turn overshoot its
	// nominal value. No transmitted step exceeds half a revolution.
	if (step > 4)
		step = 4;
	if (x < 0)
		step = -step;
	unsigned index = (unsigned)step & 7;
	unsigned gray = index ^ (index >> 1);
	for (int i = 2; i >= 0; --i) {
		unsigned pn = (v->pn ^ (v->pn >> 14)) & 1;
		v->pn = (v->pn >> 1) | (pn << 14);
		unsigned bit = ((gray >> i) & 1) ^ pn;
		if (v->hbits < 25) {
			v->header |= bit << v->hbits++;
			if (v->hbits == 25 && !dr_header(v))
				break;
			continue;
		}
		unsigned col = v->count / 8, pos = v->count % 8;
		unsigned n = (v->length + 7) / 8;
		if (n > 249) {
			unsigned last = n - 249;
			col = col < 2 * last ? col / 2 + (col % 2) * 249 : col - last;
		}
		if (!pos)
			v->raw[col] = 0;
		v->raw[col] |= bit << pos;
		if (++v->count == n * 8) {
			dr_avlc(v, t, out);
			break;
		}
	}
	if (v->hbits == 25 && (!v->length || v->count == ((v->length + 7) & ~7)))
		v->lock = v->hbits = 0;
}

static void dr_vdl_sample(dr_vdl_t *v, int x, data_text_t *t, data_text_t *out)
{
	for (unsigned i = 0; i < 6; ++i) {
		dr_phase_t *p = &v->lane[i];
		// 10500/32000 = 21/64. Integrate the central part of the
		// discriminator pulse to limit adjacent-symbol leakage.
		int lo = p->phase, hi = lo + 21;
		int weight = (hi < 58 ? hi : 58) - (lo > 6 ? lo : 6);
		if (weight > 0)
			p->sum += weight * x;
		if (hi < 64) {
			p->phase = hi;
			continue;
		}
		int value = p->sum / 52;
		p->phase = hi - 64;
		p->sum = p->phase > 6 ? (p->phase - 6) * x : 0;
		p->hist[p->pos] = value;
		p->pos = (p->pos + 1) % 15;
		if (v->lock == i + 1)
			dr_symbol(v, value, t, out);
		else if (!v->hbits)
			dr_train(v, p, i);
	}
}

typedef struct {
	data_text_t last, work;
	union {
		dr_acars_t acars;
		dr_pocsag_t page;
		dr_vdl_t vdl;
	} d;
	uint8_t mode;
} data_rx_t;

static void data_reset(data_rx_t *r, unsigned mode)
{
	memset(&r->d, 0, sizeof r->d);
	r->work.len = 0;
	r->mode = mode;
	if (mode == DATA_ACARS)
		for (unsigned i = 0; i < 5; ++i)
			r->d.acars.lane[i].phase = 2 * i;
	if (mode == DATA_VDL2)
		for (unsigned i = 0; i < 6; ++i)
			r->d.vdl.lane[i].phase = 10 * i;
}

static void data_feed(data_rx_t *r, const int16_t *pcm, unsigned n)
{
	for (unsigned i = 0; i < n; ++i) {
		if (r->mode == DATA_ACARS)
			dr_acars_sample(&r->d.acars, pcm[i], &r->work, &r->last);
		else if (r->mode == DATA_POCSAG)
			dr_page_sample(&r->d.page, pcm[i], &r->work, &r->last);
		else if (r->mode == DATA_VDL2)
			dr_vdl_sample(&r->d.vdl, pcm[i], &r->work, &r->last);
	}
}
#endif
