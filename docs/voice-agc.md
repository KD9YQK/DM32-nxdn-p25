# DM32-UV transmit audio for M17 and D-STAR

The regular DM32-UV builds include this option when M17 or D-STAR is present. To try it, select **Settings → Talk & listen → Mic AGC**. The radio reads the existing switch at the start of each transmission. It is shared with DMR. If it was already enabled, it now applies to M17 and D-STAR as well. Turning it off restores manual gain. No codeplug conversion is needed.

## Behaviour

- M17 uses first-order pre-emphasis with coefficient 0.75 before automatic gain and Codec 2 encoding.
- D-STAR retains the selected TX tone, including Jeff Gustafson's Treble adaptation. Automatic gain replaces the fixed preamplifier. With Mic AGC off, the original manual gain and preamplifier remain in use.
- The input trim is 12 dB. The controller targets a block RMS of 3300 counts, holds gain on quiet blocks and caps peaks at 28000 before encoding. It can make background noise more audible and strong voices softer. It resets for each PTT.
- The D-STAR channel encoder also supplies the second extended Golay parity bit after whitening. This fix applies with either gain setting. The receiver continues to accept older transmissions.
- For uneven **receive** volume, the separate setting is **Settings → Sound → Digital RX level → Auto level**.

## What the bench measured

The host comparison used the same Flite phrase in three voices (slt, awb, rms) at −47, −34 and −22 dBFS. It modeled manual step 5 and D-STAR Treble, encoded with the fork and decoded with libcodec2 1.2 for M17 and M17Forge for D-STAR. Speech level is the RMS of the loudest 30% of 20 ms blocks. The range below is the difference between the loudest and quietest of the three input-level means, averaged over voices in dB.

| Decoded speech level range | Manual | Automatic |
| --- | ---: | ---: |
| M17 | 22.1 dB | 3.0 dB |
| D-STAR | 20.2 dB | 5.4 dB |

With only the parity fix applied, the M17Forge D-STAR decoder corrected zero of 2,430 clean frames, down from 1,325. Decoded PCM was identical. That result isolates a framing issue. The level measurements cannot establish intelligibility, receiver compatibility or over-the-air performance.

For a listening comparison, use the same receiving radio, fixed recording volume and microphone distance. Start with manual step 5, keep D-STAR on Treble and compare separate transmissions with the switch off and on. Check the first syllable, consonants, long pauses, strong peaks and background noise. Restore the original setting after testing.

## Developer checks

Use `python3 tools/build_current.py` for the standard image. `--no-voice-agc` omits the software gain path in a custom build. The existing `radioCoreTestM17` and `radioCoreTestDstar` tests exercise repeated calls, the switch and restoration of manual audio. Run the independent PCM regression from the repository root with

```sh
cc -std=c11 -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=undefined \
    -Isrc/voice_mic tests/test_voice_mic.c -o build/test-voice-mic
build/test-voice-mic
```

## Credit

The original DM32 fork is by lyra XE1POC and contributors. The automatic gain control and peak limiter in `src/voice_mic` are unmodified MIT headers from [pyopower/M17Forge](https://github.com/pyopower/M17Forge/tree/3e383b9e04e423e4b1b18edf9c8d66117c0fd8e0/core/dsp) by the RadioFoundry authors and M17Forge contributors. Their licence and credits are under `LICENSES/M17Forge`. The integration and tests follow the fork's GPL-3.0-or-later licence.
