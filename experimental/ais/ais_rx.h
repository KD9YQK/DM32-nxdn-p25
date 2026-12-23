// SPDX-License-Identifier: GPL-3.0-or-later
// AIS reception (ITU-R M.1371): 9600 bit/s GMSK from the FM discriminator at 32 kHz, NRZI, HDLC frames with their FCS,
// and the fields of the messages that say who and where a station is. Integers only, no state outside ais_rx_t.
#ifndef AIS_RX_H
#define AIS_RX_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define AIS_RATE	32000u
#define AIS_LANES	5u	// sampling instants tried, a fifth of a bit apart
#define AIS_SYNC	16u	// bits matched: the last 8 of the training sequence and the start flag
#define AIS_BYTES	56u	// the longest message read (type 5: 53 bytes) with its FCS

typedef struct {
	int16_t hist[AIS_SYNC];	// the last bits' soft values, a ring
	uint8_t pos;
	int8_t phase;		// thirds of a sample to the next bit (10 a bit)
} ais_lane_t;

typedef struct {
	ais_lane_t lane[AIS_LANES];
	int prev, older;	// the last two samples
	int mean;		// the locked lane's decision level
	uint32_t peak;		// and how strong its match was
	uint16_t nbits;		// bits of the frame so far, stuffing taken out
	uint8_t lock;		// lane + 1, 0: looking for a start
	uint8_t settle;		// bits another lane may still take the lock in
	uint8_t ones, level;
	uint8_t data[AIS_BYTES];
	uint8_t len;		// the last good frame's bytes without the FCS, in frame[]
	uint8_t frame[AIS_BYTES];
	uint16_t good, bad;	// frames with a right and a wrong FCS
} ais_rx_t;

static inline void ais_reset(ais_rx_t *r)
{
	uint16_t good = r->good, bad = r->bad;
	memset(r, 0, sizeof *r);
	r->good = good;
	r->bad = bad;
	for (unsigned i = 0; i < AIS_LANES; i++)
		r->lane[i].phase = (int8_t)(2 * i);
}

static inline uint16_t ais_fcs(const uint8_t *p, unsigned n)
{
	uint16_t crc = 0xffff;
	while (n--) {
		crc ^= *p++;
		for (unsigned i = 0; i < 8; i++)
			crc = crc & 1u ? (crc >> 1) ^ 0x8408u : crc >> 1;
	}
	return crc;	// 0xf0b8 over a message and its FCS
}

// How well the lane's last 16 bits are the training's end and the flag, whatever the level, the sign and the offset:
// the levels are --++--++-------+ (a change for each 0). 0: not them
static inline uint32_t ais_match(const ais_lane_t *l, int *mean)
{
	static const uint16_t up = 0x80cc;	// bit i: the i-th level is up
	int32_t c = 0, s = 0;
	uint32_t e = 0;
	for (unsigned i = 0; i < AIS_SYNC; i++) {
		int v = l->hist[(l->pos + i) % AIS_SYNC];
		c += (up >> i) & 1u ? v : -v;
		s += v;
		e += (uint32_t)(v * v);
	}
	int32_t n = 16 * c + 6 * s;	// 220 times the amplitude of the best fit
	uint32_t var = 16u * e - (uint32_t)((int64_t)s * s);
	uint32_t mag = (uint32_t)(n < 0 ? -n : n);
	if (mag < 220u || (uint64_t)mag * mag < (uint64_t)var * 176u)	// 80 % of the power
		return 0;
	*mean = s / 16 + n * 6 / (220 * 16);
	return mag;
}

// One bit of the frame. True: a good message is in frame[] and len
static inline bool ais_bit(ais_rx_t *r, bool bit)
{
	if (bit) {
		if (++r->ones >= 7u)	// nothing sends seven: lost
			r->lock = 0;
	} else {
		uint8_t ones = r->ones;
		r->ones = 0;
		if (ones == 5u)
			return false;	// a stuffed 0
		if (ones == 6u) {	// the end flag, its first 7 bits already in data[]
			unsigned n = r->nbits - 7u;
			r->lock = 0;
			if (r->nbits < 7u + 16u + 40u || n % 8u != 0)
				return false;
			if (ais_fcs(r->data, n / 8u) != 0xf0b8u) {
				r->bad++;
				return false;
			}
			r->good++;
			r->len = (uint8_t)(n / 8u - 2u);
			memcpy(r->frame, r->data, r->len);
			return true;
		}
	}
	if (r->nbits >= AIS_BYTES * 8u) {
		r->lock = 0;
		return false;
	}
	uint8_t *b = &r->data[r->nbits / 8u];
	*b = (uint8_t)(*b >> 1 | (bit ? 0x80u : 0));
	if (++r->nbits == 8u && (*b >> 2 == 0 || *b >> 2 > 27u))
		r->lock = 0;	// no such message: it was noise
	return false;
}

// One discriminator sample. True: a message came through
static inline bool ais_sample(ais_rx_t *r, int x)
{
	bool got = false;
	x >>= 4;	// 12 bits: the sums of squares fit
	for (unsigned i = 0; i < AIS_LANES; i++) {
		ais_lane_t *l = &r->lane[i];
		l->phase -= 3;
		if (l->phase >= 0)
			continue;
		int f = -l->phase;	// 1..3: thirds before this sample that the bit's middle was, one sample late
		l->phase += 10;
		int a = r->older, b = r->prev;
		int v = (f * a + (3 - f) * b) / 3;
		l->hist[l->pos] = (int16_t)v;
		l->pos = (uint8_t)((l->pos + 1u) % AIS_SYNC);
		if (r->lock == i + 1u) {
			uint8_t level = v > r->mean;
			bool bit = level == r->level;
			r->level = level;
			if (r->settle)
				r->settle--;
			got |= ais_bit(r, bit);
		}
		if (r->lock && !r->settle)
			continue;
		int mean;
		uint32_t mag = ais_match(l, &mean);
		if (mag != 0 && (!r->lock || mag > r->peak)) {
			r->lock = (uint8_t)(i + 1u);
			r->settle = 2;
			r->peak = mag;
			r->mean = mean;
			r->level = v > mean;
			r->nbits = r->ones = 0;
		}
	}
	r->older = r->prev;
	r->prev = x;
	return got;
}

// --- the messages ---
#define AIS_NAME	20u
#define AIS_NO_POS	INT32_MIN
#define AIS_NO_SPEED	1023u
#define AIS_NO_COURSE	3600u

enum { AIS_SHIP_A = 1, AIS_SHIP_B, AIS_BASE, AIS_MARK };	// ais_station_t.kind

// What is known of a station, from all its messages so far
typedef struct {
	uint32_t mmsi;		// 0: free
	uint32_t ms;		// when it was last heard
	int32_t lat_e7, lon_e7;	// AIS_NO_POS: not known
	uint16_t speed;		// 0.1 knots
	uint16_t course;	// 0.1 degrees
	uint8_t kind, type;	// type: of ship, 0 not known
	uint8_t status;		// 0-15, 15 not known
	char name[AIS_NAME + 1], call[8], dest[AIS_NAME + 1];
} ais_station_t;

static inline uint32_t ais_bits(const uint8_t *f, unsigned at, unsigned n)
{
	uint32_t v = 0;
	for (; n; n--, at++)
		v = v << 1 | (uint32_t)(f[at / 8u] >> (7u - at % 8u) & 1u);
	return v;
}

// Six-bit text, the fill (@) and the blanks at its end left out
static inline void ais_text(const uint8_t *f, unsigned at, unsigned n, char *out)
{
	unsigned len = 0;
	for (unsigned i = 0; i < n; i++) {
		uint32_t c = ais_bits(f, at + 6u * i, 6);
		if (c == 0)
			break;
		out[i] = (char)(c < 32u ? c + 64u : c);
		if (out[i] != ' ')
			len = i + 1u;
	}
	out[len] = 0;
}

// Minutes / 10000, n bits with sign, to degrees * 1e7; past the limit: not known
static inline int32_t ais_angle(const uint8_t *f, unsigned at, unsigned n, int32_t limit)
{
	int32_t v = (int32_t)(ais_bits(f, at, n) << (32u - n)) >> (32u - n);
	return v > limit * 600000 || v < -limit * 600000 ? AIS_NO_POS : v * 16 + v * 2 / 3;
}

static inline void ais_position(const uint8_t *f, unsigned lon, ais_station_t *s)
{
	int32_t x = ais_angle(f, lon, 28, 180), y = ais_angle(f, lon + 28u, 27, 90);
	if (x == AIS_NO_POS || y == AIS_NO_POS)
		return;
	s->lon_e7 = x;
	s->lat_e7 = y;
}

static inline uint32_t ais_mmsi(const uint8_t *f) { return ais_bits(f, 8, 30); }

static inline void ais_new(ais_station_t *s, uint32_t mmsi)
{
	memset(s, 0, sizeof *s);
	s->mmsi = mmsi;
	s->lat_e7 = s->lon_e7 = AIS_NO_POS;
	s->speed = AIS_NO_SPEED;
	s->course = AIS_NO_COURSE;
	s->status = 15;
}

// Take a frame's fields into its station. False: a message that says nothing of the one that sent it
static inline bool ais_take(const uint8_t *f, unsigned len, ais_station_t *s)
{
	unsigned type = ais_bits(f, 0, 6), bits = len * 8u;
	switch (type) {
	case 1: case 2: case 3:
		if (bits < 168u)
			return false;
		s->kind = AIS_SHIP_A;
		s->status = (uint8_t)ais_bits(f, 38, 4);
		s->speed = (uint16_t)ais_bits(f, 50, 10);
		ais_position(f, 61, s);
		s->course = (uint16_t)ais_bits(f, 116, 12);
		return true;
	case 4:
		if (bits < 168u)
			return false;
		s->kind = AIS_BASE;
		ais_position(f, 79, s);
		return true;
	case 5:
		if (bits < 422u)
			return false;
		s->kind = AIS_SHIP_A;
		ais_text(f, 70, 7, s->call);
		ais_text(f, 112, AIS_NAME, s->name);
		s->type = (uint8_t)ais_bits(f, 232, 8);
		ais_text(f, 302, AIS_NAME, s->dest);
		return true;
	case 18: case 19:
		if (bits < (type == 18u ? 168u : 312u))
			return false;
		s->kind = AIS_SHIP_B;
		s->speed = (uint16_t)ais_bits(f, 46, 10);
		ais_position(f, 57, s);
		s->course = (uint16_t)ais_bits(f, 112, 12);
		if (type == 19u) {
			ais_text(f, 143, AIS_NAME, s->name);
			s->type = (uint8_t)ais_bits(f, 263, 8);
		}
		return true;
	case 21:
		if (bits < 272u)
			return false;
		s->kind = AIS_MARK;
		ais_text(f, 43, AIS_NAME, s->name);
		ais_position(f, 164, s);
		return true;
	case 24:
		if (bits < 160u)
			return false;
		s->kind = AIS_SHIP_B;
		if (ais_bits(f, 38, 2) == 0) {
			ais_text(f, 40, AIS_NAME, s->name);
		} else if (ais_bits(f, 38, 2) == 1u) {
			s->type = (uint8_t)ais_bits(f, 40, 8);
			ais_text(f, 90, 7, s->call);
		}
		return true;
	default:
		return false;
	}
}

#endif
