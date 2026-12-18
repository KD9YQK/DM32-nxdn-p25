# DM32 modem-free receive tools checkpoint

The AM/IQ-assisted SSB attempt was not intelligible on the owner's radio.
Do not ship a pseudo-SSB receiver or represent a decoder of FM audio as an
HF FT receiver. The source and standalone FT2/FT4/FT8 experiments remain
available, as do the prior commits. Their firmware menu, dispatch and runtime
workspace are excluded by the final RX-focus integration step. The AM audio
spectrum no longer makes the experimental AFC register override.

## Active receive tools

* RF waterfall uses the existing 100/200/400/800/1600 kHz selectable,
  centered RSSI sweep (400 kHz default; reduced near a band edge). This is a
  sequential receiver sweep, not simultaneous wideband I/Q.
* Audio waterfall uses the existing 8 kHz PCM capture and 0–4 kHz FFT.
  It handles real squelch, retains the measured history without manufacturing
  gap rows, distinguishes AM from FM, and clears history on frequency,
  bandwidth or demodulation changes.
* SSTV: automatic parity-checked VIS 8 (Robot36), 40 (Martin 2), and 44
  (Martin 1). Martin receives G/B/R lines at nominal timing, reacquires at
  each line sync, and skips missing rows. It maps 256 source rows onto the
  existing normalized 240x240 callback and compact 120x90, 16-color preview.
  No full-color image file is saved. FM and native AM audio are accepted
  for SSTV and DTMF; conventional HF USB/LSB is not implemented.
* Existing Morse, DTMF, FM audio RTTY and experimental PSK31, POCSAG
  alpha/numeric remain. No new pager implementation is introduced here.

## Avoid duplicating upstream work

Repository audit (2026-12-18), not a claim that every private/development
branch was checked:

* [Lyra Data RX documentation](https://github.com/donttellmeimcute/DM32-nxdn-p25/blob/main/docs/data-rx.md)
  describes POCSAG and aviation data for the experimental P25 phase 2 build.
  It is not a drop-in replacement for this fork's audio/baseband ownership.
  Retain the current receive-only pager until a tested upstream replacement
  is portable. FLEX was not confirmed in the inspected public tree.
* [ACARS PR #533](https://github.com/donttellmeimcute/DM32-nxdn-p25/pull/533)
  and [AIS PR #535](https://github.com/donttellmeimcute/DM32-nxdn-p25/pull/535)
  have separate active work. No duplication here.
* Potential follow-on: Scottie 1/2 SSTV, FM AFSK packet and two-tone detection
  after auditing existing APRS/other upstream capabilities. Scottie sync
  occurs mid-line; its reconstruction is not interchangeable with Martin.

## Validation limits

The independent Martin test exercises both full 57,600-pixel rasters from
ideal tone estimates and continuous-phase synthetic PCM, missing-line
recovery and silence timeout. The generated radio core test drives complete
VIS headers plus eight transmitted lines through the PCM capture mock in
FM and AM, including stop/no-TX checks. UI tests exercise FM and AM capture,
menu access and tuning. Actual audio routing, RF reception quality, colors,
refresh performance and installed operation must still be checked on hardware.
