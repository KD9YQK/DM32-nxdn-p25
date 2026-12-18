<!-- SPDX-License-Identifier: MIT -->
# DM-32UV SSB receive experiment

This is an isolated receive experiment. The radio UI and production signal path are unchanged.
No hardware I/Q stream has been demonstrated. Existing FM PCM is already demodulated.

## Bench check on the existing Signal Tools firmware

Open DM32-IQ-Check.html locally in a desktop Web Serial browser. Use the normal programming cable with the radio booted normally. Close the CPS, stop scanning and leave PTT released. Choose FM on the radio and in the page, read twice automatically with Read radio, then repeat on a DMR channel at the same frequency if available. AM is optional. Save the combined JSON. The browser only issues VERSION and fixed three-byte CHIP_REG reads, chip 0 page 0. It never initiates transmission, changes mode or writes registers. Mode labels are provided manually. A failed read or an all-zero response does not establish absence of I/Q.

Compare the two snapshots for stability and compare FM with DMR. The 0x30 state and 0x38/39 synthesizer words provide controls. The other addresses include possible serial configuration words from the published FD6818 guide. Matching reset values alone cannot identify the map or prove pin connectivity. Do not apply that guide's register writes blindly. RadioFoundry documents different register layouts and two possible GPIO lines on the DM-32. There is no verified data/clock/frame-sync route. The next bench check requires identifying the actual pin functions, bus timing, and a reliable input peripheral. Validate two opposite RF offsets and the sample rate before feeding DSP. Stop if the hardware cannot provide a coherent stream.

## DSP contract and tests

Feed signed 16-bit I and Q pairs at 8000 pairs/s with positive complex rotation above the dial. Convert other sample rates with an appropriate anti-alias filter first. The 97-tap complex FIR has nominal 300–3000 Hz edges and 6 ms group delay. Trim shifts the dial in 10 Hz steps within ±800 Hz. Leave headroom for mixing. Reset after gaps or tuning changes and discard 96 samples. Output is signed mono PCM. Verify timing, DC offset, gain, image rejection and CPU load on hardware before integrating with the audio path. The test below connects this output to the fork’s experimental FT receiver on a host computer. There is no transmit path.

Run in this directory with Node and a C11 host compiler.

    node test_probe.js
    cc -std=c11 -O2 -Wall -Werror -fsanitize=undefined -fno-sanitize-recover=all ssb_rx.c test_ssb.c -lm -o /tmp/test-ssb && /tmp/test-ssb

The image test compares separate equal-amplitude wanted and mirrored tones at 100 Hz intervals from 500 through 2800 Hz on both sidebands. It uses ideal quadrature and excludes analog imperfections. The protocol tests use simulated responses.

## Synthetic FT acquisition

Run from this directory with the adjacent signal-tools sources available.

    cc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all ssb_rx.c test_ft_ssb.c -lm -o /tmp/test-ft-ssb && /tmp/test-ft-ssb

Each trial feeds signed complex samples through the actual FIR, automatic frequency and timing acquisition, parity and CRC checks, and free-text unpacker. USB and LSB carry different messages at 1500 Hz with ±120 Hz common tuning offset corrected by the mixer. The opposite signal is twice the wanted amplitude. Each mode and sideband runs at 16 symbol start offsets in deterministic uniform noise, then with only the opposite signal and noise.

At 35e6919, 16 of 32 wanted FT8 trials missed acquisition. Averaging the central 75% of each FT8 sync symbol avoids adjacent tones when the closest timing window is up to one eighth of a symbol off. The payload clock and the shorter FT4 and FT2 windows stay unchanged. All 96 wanted messages and 96 negative controls passed locally after the change.

These are continuous-phase stepped tones with ideal quadrature and a shared sample clock. They omit Gaussian shaping, fading, oscillator drift and real analog impairments. Fixtures use this fork's parity matrix. Results establish internal consistency only. They do not demonstrate over-the-air interoperability or hardware access.

## References

- [FD6818 programming guide, register summary](https://www.glaver.org/blog/UV-17/FD6818.pdf#page=71)
- [DM-32UV pin assignments and RF setup](https://radiofoundry.org/docs/spec/hardware-dm32)
- [FD6818 map differences, section 4.8](https://radiofoundry.org/docs/spec/hardware-db25d)

## AM audio probe on the radio

The modem-free experimental image adds AM access to the existing Signal tools
Audio FFT screen. Select AM on a VFO, turn off scan/dual watch, open the Audio
FFT and use squelch zero during bench measurements. The screen says AM audio
probe. Up/Down moves the actual VFO by 10 Hz in AM; tuning stops capture, so OK
restarts it. Exit stops capture and restores the normal audio route. FM retains
its ordinary tuning steps. All other signal decoders still require FM.

For a receiver with the measured AM 0x73 word 0x4682, the receive route
temporarily sets the AFC-disable bit to produce 0x4692 and restores 0x4682
when capture stops. Other values are left alone. This follows the FD6818 AFC
definition in the RadioFoundry driver; no I/Q output registers are changed.
Normal AM AGC stays active. This is a receive test of demodulated AM audio,
not a coherent USB/LSB mode. No new transmit behavior is introduced.

Use a known AM modulated tone as a positive control, then a weak, clean
single USB tone generated by a separate radio at a supported receive
frequency. Compare 700 Hz and 1900 Hz separately, then together, and repeat
with LSB and several dial offsets. Confirm the correct audio frequencies
instead of mistaking envelope beat products for recovered tones. An ideal
AM envelope detector produces DC for a single suppressed-carrier tone, so
it may fail this test entirely. Record the spectrum and audible result, and
include the RF dial and modulation type. Test FM after leaving the tool.
Keep PTT released on the test receiver. The hardware has not yet been
tested with this image.
