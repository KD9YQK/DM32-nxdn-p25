// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 lyra XE1POC
#include "ambe_wire.h"
#include "dv_stream.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const dstar_header_t simplex = {
	.rpt2 = "DIRECT  ", .rpt1 = "DIRECT  ", .ur = "CQCQCQ  ",
	.my = "XE1ARS  ", .suffix = "TEST",
};

static const uint8_t voice_a[DSTAR_VOICE_BYTES] = { 0x37, 0xad, 0x7c, 0x4e, 0, 0x53, 0xdc, 0xee, 0xe9 };
static const uint8_t voice_b[DSTAR_VOICE_BYTES] = { 0x49, 0xac, 0x05, 0x11, 0x82, 0x34, 0xde, 0xe2, 0x31 };

struct trace {
	unsigned starts, late, voices, ends, messages, lines, line_length;
	char message[DSTAR_MESSAGE_CHARS + 1];
	uint8_t line[DSTAR_SLOW_LINE_BYTES];
	dstar_header_t header;
	uint8_t voice[DSTAR_VOICE_BYTES];
};

static void start(const dstar_header_t *header, void *ctx)
{
	struct trace *trace = ctx;
	trace->starts++;
	if (header)
		trace->header = *header;
	else
		trace->late++;
}

static void voice(const uint8_t *frame, void *ctx)
{
	struct trace *trace = ctx;
	trace->voices++;
	memcpy(trace->voice, frame, sizeof trace->voice);
}

static void end(void *ctx)
{
	struct trace *trace = ctx;
	trace->ends++;
}

static void message(const char *text, void *ctx)
{
	struct trace *trace = ctx;
	trace->messages++;
	strcpy(trace->message, text);
}

static void data(const uint8_t *line, unsigned length, void *ctx)
{
	struct trace *trace = ctx;
	assert(length <= sizeof trace->line);
	trace->lines++;
	trace->line_length = length;
	memcpy(trace->line, line, length);
}

static const dstar_stream_ops_t hooks = {
	.start = start, .voice = voice, .end = end, .message = message, .data = data,
};

static void feed(dstar_stream_t *r, const uint8_t *data, unsigned count, bool invert)
{
	for (unsigned i = 0; i < count; i++)
		dstar_stream_bit(r, ((data[i / 8] >> (i % 8)) & 1u) ^ invert);
}

static void opening(dstar_stream_t *r, const dstar_header_t *header, bool invert, bool has_error)
{
	uint8_t air[DSTAR_OPEN_BYTES];
	dstar_open_bits(header, air);
	static const uint8_t sync[] = { 0x37, 0x05 }; // 111011001010000 in transmission order
	for (unsigned i = 0; i < DSTAR_PREAMBLE_BITS / 8; i++)
		assert(air[i] == 0x55);
	for (unsigned i = 0; i < DSTAR_FRAME_SYNC_BITS; i++) {
		unsigned at = DSTAR_PREAMBLE_BITS + i;
		assert(((air[at / 8] >> (at % 8)) & 1u) == ((sync[i / 8] >> (i % 8)) & 1u));
	}
	if (has_error) {
		air[DSTAR_PREAMBLE_BITS / 8] ^= 1u << 3; // one error in the 15-bit opening sync
		air[60] ^= 1u << 4; // one error in the convolution-coded header
	}
	feed(r, air, DSTAR_OPEN_BITS, invert);
}

static void frame(dstar_stream_t *r, const uint8_t *data, uint8_t seq, bool invert)
{
	uint8_t air[DSTAR_FRAME_BYTES];
	static const uint8_t idle[DSTAR_SLOW_DATA_BYTES] = {0x66, 0x66, 0x66};
	dstar_frame_encode(air, data, idle, seq);
	feed(r, air, DSTAR_FRAME_BITS, invert);
}

static void test_metadata(void)
{
	static const char expected[] = "$$CRC7A44,XE1POC>APRS,DSTAR*:!1929.00N/09852.00W[\r";
	dstar_tx_data_t data = { .message = "DM32 / XE1POC       " };
	data.dprs_len = dstar_dprs_packet(data.dprs, (const uint8_t *)"XE1POC  ", "!1929.00N/09852.00W[");
	assert(data.dprs_len == sizeof expected - 1 && !memcmp(data.dprs, expected, data.dprs_len));

	uint8_t header[DSTAR_HEADER_WITH_FCS], got[DSTAR_DPRS_BYTES];
	unsigned n = 0;
	dstar_header_pack(&simplex, header);
	dstar_stream_t rx;
	struct trace t = {0};
	dstar_stream_init(&rx, &hooks, &t);
	opening(&rx, &simplex, true, false);
	for (unsigned cycle = 0; cycle < 3; cycle++) {
		uint8_t block[6];
		for (uint8_t seq = 0; seq < DSTAR_SUPERFRAME_FRAMES; seq++) {
			uint8_t slow[3], air[DSTAR_FRAME_BYTES];
			dstar_slow_tx(header, &data, seq, cycle, slow);
			dstar_frame_encode(air, voice_a, slow, seq);
			feed(&rx, air, DSTAR_FRAME_BITS, true);
			if (seq == 0)
				continue;
			memcpy(block + ((seq & 1u) ? 0u : 3u), slow, 3);
			if (seq & 1u)
				continue;
			if (cycle < 2 && block[0] >= 0x31 && block[0] <= 0x35) {
				unsigned count = block[0] & 15u;
				assert(n + count <= sizeof got);
				memcpy(got + n, block + 1, count);
				n += count;
			}
			if (cycle == 0 && seq <= 8)
				assert(block[0] == 0x40u + (seq / 2u - 1u));
			if (cycle == 2 && seq == 2)
				assert(block[0] == 0x55 && !memcmp(block + 1, header, 5));
		}
	}
	assert(n == data.dprs_len && !memcmp(got, expected, n));
	assert(t.messages == 2 && !strcmp(t.message, "DM32 / XE1POC"));
	assert(t.lines == 1 && t.line_length == sizeof expected - 1 && !memcmp(t.line, expected, t.line_length));
	assert(t.voices == 3 * DSTAR_SUPERFRAME_FRAMES);

	feed(&rx, dstar_end, DSTAR_END_BITS, true);
	opening(&rx, &simplex, false, false);
	for (uint8_t seq = 0; seq < 9; seq++) {
		uint8_t slow[3], air[DSTAR_FRAME_BYTES];
		dstar_slow_tx(header, &data, seq, 0, slow);
		if (seq == 3)
			slow[0] = 0x66; // missing second fragment must not reuse the previous call's text
		dstar_frame_encode(air, voice_b, slow, seq);
		feed(&rx, air, DSTAR_FRAME_BITS, false);
	}
	assert(t.messages == 2);
}

static void slow_bytes(dstar_stream_t *r, const uint8_t *bytes, size_t length, unsigned *seq)
{
	while (length) {
		uint8_t block[6] = {0x35, 0x66, 0x66, 0x66, 0x66, 0x66};
		unsigned n = length < 5 ? (unsigned)length : 5u;
		block[0] = (uint8_t)(0x30u | n);
		memcpy(block + 1, bytes, n);
		if (!(*seq % DSTAR_SUPERFRAME_FRAMES)) {
			frame(r, voice_a, 0, false);
			(*seq)++;
		}
		for (unsigned half = 0; half < 2; half++) {
			uint8_t air[DSTAR_FRAME_BYTES];
			dstar_frame_encode(air, voice_a, block + half * 3u, (uint8_t)(*seq % DSTAR_SUPERFRAME_FRAMES));
			feed(r, air, DSTAR_FRAME_BITS, false);
			(*seq)++;
		}
		bytes += n;
		length -= n;
	}
}

static void test_data_boundaries(void)
{
	dstar_stream_t r;
	struct trace t = {0};
	dstar_stream_ops_t only_data = hooks;
	only_data.message = NULL;
	dstar_stream_init(&r, &only_data, &t);
	opening(&r, &simplex, false, false);
	unsigned seq = 0;
	static const uint8_t long_nmea[] =
		"$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A\r";
	slow_bytes(&r, long_nmea, sizeof long_nmea - 1u, &seq);
	assert(t.lines == 1 && t.line_length == sizeof long_nmea - 1u &&
	       !memcmp(t.line, long_nmea, t.line_length));

	// A new sentence recovers from a truncated previous line, including $$CRC.
	slow_bytes(&r, (const uint8_t *)"$GPRMC,partial", 14, &seq);
	slow_bytes(&r, (const uint8_t *)"$$CRC1234,TEST\r", 15, &seq);
	assert(t.lines == 2 && t.line_length == 15 && !memcmp(t.line, "$$CRC1234,TEST\r", 15));

	// Oversized and control-byte lines are discarded, then the next valid line works.
	uint8_t large[DSTAR_SLOW_LINE_BYTES + 10];
	memset(large, 'A', sizeof large);
	large[0] = '$';
	large[sizeof large - 1u] = '\r';
	slow_bytes(&r, large, sizeof large, &seq);
	static const uint8_t bad[] = { '$', 'G', 'P', 0, 'A', '\r' };
	slow_bytes(&r, bad, sizeof bad, &seq);
	assert(t.lines == 2);
	slow_bytes(&r, long_nmea, sizeof long_nmea - 1u, &seq);
	assert(t.lines == 3);

	// A reset/call boundary cannot complete another caller's partial report.
	slow_bytes(&r, long_nmea, 20, &seq);
	dstar_stream_reset(&r);
	opening(&r, &simplex, false, false);
	seq = 0;
	slow_bytes(&r, long_nmea + 20, sizeof long_nmea - 21u, &seq);
	assert(t.lines == 3);
	slow_bytes(&r, long_nmea, sizeof long_nmea - 1u, &seq);
	assert(t.lines == 4);

	// '$' is legal in an APRS base-91 coordinate and in a GPS-A comment.
	static const char *positions[] = { "=/5L$!<*e7>7P[", "!1929.00N/09852.00W[$" };
	uint8_t gpsa[DSTAR_DPRS_BYTES];
	unsigned length = 0;
	for (unsigned i = 0; i < sizeof positions / sizeof positions[0]; i++) {
		length = dstar_dprs_packet(gpsa, (const uint8_t *)"XE1POC  ", positions[i]);
		assert(length != 0);
		slow_bytes(&r, gpsa, length, &seq);
		assert(t.lines == 5u + i && t.line_length == length && !memcmp(t.line, gpsa, length));
	}

	// A truncated GPS-A line stays intact for CRC rejection. After its terminator,
	// the next complete report recovers; an embedded '$' never changes framing.
	slow_bytes(&r, gpsa, 12, &seq);
	slow_bytes(&r, gpsa, length, &seq);
	assert(t.lines == 7 && t.line_length == length + 12u);
	slow_bytes(&r, gpsa, length, &seq);
	assert(t.lines == 8 && t.line_length == length && !memcmp(t.line, gpsa, length));

	// An oversized GPS-A comment may contain text that looks like a valid NMEA
	// report. Drop through the terminator instead of treating that text as a fix.
	uint8_t oversized[400];
	memset(oversized, 'A', sizeof oversized);
	static const char prefix[] = "$$CRC0000,XE1POC>APRS,DSTAR*:!1929.00N/09852.00W[";
	memcpy(oversized, prefix, sizeof prefix - 1u);
	unsigned offset = DSTAR_SLOW_LINE_BYTES + 10u;
	memcpy(oversized + offset, long_nmea, sizeof long_nmea - 1u);
	unsigned total = offset + sizeof long_nmea - 1u;
	uint16_t crc = dstar_fcs(oversized + 10, total - 10u);
	static const char hex[] = "0123456789ABCDEF";
	for (unsigned i = 0; i < 4; i++)
		oversized[5 + i] = (uint8_t)hex[(crc >> (12u - 4u * i)) & 15u];
	slow_bytes(&r, oversized, total, &seq);
	assert(t.lines == 8);
	slow_bytes(&r, gpsa, length, &seq);
	assert(t.lines == 9 && t.line_length == length && !memcmp(t.line, gpsa, length));
}

static void test_conversation(bool invert)
{
	dstar_stream_t r;
	struct trace t = {0};
	dstar_stream_init(&r, &hooks, &t);
	opening(&r, &simplex, invert, true);
	assert(t.starts == 1 && t.late == 0 && t.voices == 0 && t.ends == 0);
	assert(memcmp(&t.header, &simplex, sizeof simplex) == 0);
	for (unsigned seq = 0; seq <= DSTAR_SUPERFRAME_FRAMES; seq++) {
		const uint8_t *expected = seq & 1 ? voice_a : voice_b;
		frame(&r, expected, seq, invert);
		assert(t.voices == seq + 1);
		assert(memcmp(t.voice, expected, sizeof t.voice) == 0);
	}
	feed(&r, dstar_end, DSTAR_END_BITS, invert);
	assert(t.ends == 1 && t.voices == DSTAR_SUPERFRAME_FRAMES + 1);
	dstar_stream_reset(&r);
	assert(t.ends == 1);
	opening(&r, &simplex, invert, false);
	assert(t.starts == 2);
	dstar_stream_reset(&r);
	assert(t.ends == 2);
}

static void test_late_entry(void)
{
	dstar_stream_t r;
	struct trace t = {0};
	dstar_stream_init(&r, &hooks, &t);
	frame(&r, voice_a, 0, true);
	for (unsigned seq = 1; seq < DSTAR_SUPERFRAME_FRAMES; seq++)
		frame(&r, voice_a, seq, true);
	assert(t.starts == 0 && t.voices == 0);
	frame(&r, voice_b, 0, true);
	assert(t.starts == 1 && t.late == 1 && t.voices == 0);
	frame(&r, voice_a, 1, true);
	assert(t.voices == 1 && memcmp(t.voice, voice_a, sizeof t.voice) == 0);
	for (unsigned seq = 0; seq < DSTAR_SUPERFRAME_FRAMES * 3u; seq++)
		frame(&r, voice_a, 1, true);
	assert(t.ends == 1);
}

static void test_non_dv(void)
{
	dstar_stream_t r;
	struct trace t = {0};
	dstar_stream_init(&r, &hooks, &t);
	uint8_t air[DSTAR_OPEN_BYTES];
	dstar_open_bits(&simplex, air);
	// Retain opening synchronization while replacing the convolution-coded payload with zeros.
	air[DSTAR_PREAMBLE_BITS / 8 + 1] &= 0x7fu;
	memset(air + DSTAR_PREAMBLE_BITS / 8 + 2, 0, sizeof air - DSTAR_PREAMBLE_BITS / 8 - 2);
	feed(&r, air, DSTAR_OPEN_BITS, false);
	assert(t.starts == 0);
	dstar_header_t dd = simplex;
	dd.flags[0] = 0x80;
	opening(&r, &dd, false, false);
	assert(t.starts == 0);
	opening(&r, &simplex, false, false);
	assert(t.starts == 1);
}

static void test_realign(bool insert, unsigned slip)
{
	dstar_stream_t r;
	struct trace t = {0};
	dstar_stream_init(&r, &hooks, &t);
	opening(&r, &simplex, false, false);
	static const uint8_t idle[DSTAR_SLOW_DATA_BYTES] = {0x66, 0x66, 0x66};
	uint8_t air[DSTAR_FRAME_BYTES];
	dstar_frame_encode(air, voice_a, idle, 0);
	// Slip before the sync word, then check the next complete voice frame.
	if (insert) {
		for (unsigned i = 0; i < slip; i++)
			dstar_stream_bit(&r, 1);
		feed(&r, air, DSTAR_FRAME_BITS, false);
	} else {
		for (unsigned i = slip; i < DSTAR_FRAME_BITS; i++)
			dstar_stream_bit(&r, (air[i / 8] >> (i % 8)) & 1u);
	}
	frame(&r, voice_b, 1, false);
	assert(memcmp(t.voice, voice_b, sizeof t.voice) == 0);
}

// A weak signal: every sync word of the call arrives with bit errors. Two are still a sync, so the call goes on
// past three superframes; with three in each the receiver coasts that long and releases the channel.
static void test_sync_errors(unsigned errors, bool invert)
{
	static const uint8_t idle[DSTAR_SLOW_DATA_BYTES] = {0x66, 0x66, 0x66};
	static const unsigned at[] = { 1, 10, 22 };
	dstar_stream_t r;
	struct trace t = {0};
	dstar_stream_init(&r, &hooks, &t);
	opening(&r, &simplex, invert, false);
	for (unsigned seq = 0; seq < DSTAR_SUPERFRAME_FRAMES * 5u; seq++) {
		uint8_t air[DSTAR_FRAME_BYTES];
		dstar_frame_encode(air, seq & 1 ? voice_a : voice_b, idle, (uint8_t)(seq % DSTAR_SUPERFRAME_FRAMES));
		if (seq % DSTAR_SUPERFRAME_FRAMES == 0)
			for (unsigned i = 0; i < errors; i++)
				air[DSTAR_VOICE_BYTES + at[i] / 8] ^= 1u << (at[i] % 8);
		feed(&r, air, DSTAR_FRAME_BITS, invert);
	}
	if (errors <= 2) {
		assert(t.starts == 1 && t.ends == 0 && t.voices == DSTAR_SUPERFRAME_FRAMES * 5u);
		assert(memcmp(t.voice, voice_b, sizeof t.voice) == 0);
	} else {
		assert(t.starts == 1 && t.ends == 1 && t.voices < DSTAR_SUPERFRAME_FRAMES * 4u);
	}
}

// The end pattern with bit errors still ends the call, at once and not after three superframes of noise
static void test_end_errors(bool invert)
{
	dstar_stream_t r;
	struct trace t = {0};
	uint8_t tail[DSTAR_END_BITS / 8];
	dstar_stream_init(&r, &hooks, &t);
	opening(&r, &simplex, invert, false);
	for (unsigned seq = 0; seq < 4; seq++)
		frame(&r, voice_a, (uint8_t)seq, invert);
	memcpy(tail, dstar_end, sizeof tail);
	tail[1] ^= 0x10;
	tail[4] ^= 0x02;
	tail[5] ^= 0x40;
	feed(&r, tail, DSTAR_END_BITS, invert);
	assert(t.ends == 1 && t.voices == 4);
}

static void flip(uint8_t *frame, unsigned i)
{
	frame[i / 8] ^= 0x80u >> (i % 8);
}

static void test_second_word_extension(void)
{
	// Full-word D-STAR fixtures checked with the M17Forge decoder. Both values of the extended bit
	// occur on air. Slot 24 in the 49-slot legacy buffer is not speech.
	static const uint8_t frames[][DSTAR_VOICE_BYTES] = {
		{0x9e, 0x8d, 0x32, 0x88, 0x26, 0x1a, 0x3f, 0x61, 0xe8},
		{0x88, 0xd7, 0x98, 0x89, 0x05, 0xf0, 0xba, 0x67, 0x6e},
	};
	for (unsigned i = 0; i < sizeof frames / sizeof frames[0]; i++) {
		uint8_t raw[DSTAR_AMBE_BITS], copy[DSTAR_VOICE_BYTES];
		assert(dstar_ambe_wire_decode(frames[i], raw));
		for (unsigned v = 0; v < 2; v++) {
			raw[24] = (uint8_t)v;
			dstar_ambe_wire_encode(raw, copy);
			assert(memcmp(copy, frames[i], sizeof copy) == 0);
		}
	}
}

static void test_channel_words(void)
{
	// Synthetic priority bits with Golay/whitening and the original DSD channel interleaver.
	static const uint8_t packed[] = {0x35, 0xea, 0xf0, 0xbe, 0x02, 0xd3, 0x55, 0x80};
	static const uint8_t expected[DSTAR_VOICE_BYTES] = {0x50, 0x38, 0xa7, 0x0f, 0x20, 0x60, 0xf3, 0x58, 0x5c};
	uint8_t bits[DSTAR_AMBE_BITS], decoded[DSTAR_AMBE_BITS], frame[DSTAR_VOICE_BYTES];
	for (unsigned i = 0; i < DSTAR_AMBE_BITS; i++)
		bits[i] = (packed[i / 8] >> (7 - i % 8)) & 1u;
	dstar_ambe_wire_encode(bits, frame);
	assert(memcmp(frame, expected, sizeof frame) == 0);
	assert(dstar_ambe_wire_decode(frame, decoded) && memcmp(bits, decoded, sizeof bits) == 0);

	for (unsigned row = 0; row < 12; row++) {
		for (unsigned slot = 0; slot < (row == 11 ? 3u : 4u); slot++) {
			unsigned i = row * 6u + slot;
			flip(frame, i);
			assert(dstar_ambe_wire_decode(frame, decoded) && memcmp(bits, decoded, sizeof bits) == 0);
			flip(frame, i);
		}
	}
	for (unsigned row = 0; row < 3; row++) {
		flip(frame, row * 6u);
		flip(frame, row * 6u + 2);
	}
	assert(dstar_ambe_wire_decode(frame, decoded) && memcmp(bits, decoded, sizeof bits) == 0);
	flip(frame, 18);
	assert(!dstar_ambe_wire_decode(frame, decoded));
}

int main(void)
{
	test_metadata();
	test_data_boundaries();
	test_conversation(false);
	test_conversation(true);
	test_late_entry();
	test_non_dv();
	test_realign(false, 1);
	test_realign(true, 1);
	test_realign(false, 40);
	test_realign(true, 40);
	for (unsigned errors = 0; errors <= 3; errors++) {
		test_sync_errors(errors, false);
		test_sync_errors(errors, true);
	}
	test_end_errors(false);
	test_end_errors(true);
	test_channel_words();
	test_second_word_extension();
	puts("D-STAR stream and AMBE channel words passed");
	return 0;
}
