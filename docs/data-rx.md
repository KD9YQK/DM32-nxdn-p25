# Data RX in the experimental P25 Phase 2 build

Use the **p25p2** image for your radio. These tools listen on the tuned
analog frequency. They share the receiver with P25 and run one at a time.
They do not follow a trunked system in the background.

1. Turn off scanning and dual watch. Tune an analog channel or VFO.
2. Open **Tools → Data RX** (**Herramientas → RX de datos**). You can also
   open **Signal tools** or search for ACARS, VDL2 or POCSAG.
3. Select the decoder. The first two rows show the latest accepted message.
   Select either row or **Next page** for the next 24 characters. The page
   number wraps to the beginning.
4. Use **Stop RX** to select again or **Back** to exit. PTT is ignored while
   decoding. Leaving the session clears the display and releases the audio
   capture. This screen has no transmit, recording or forwarding function.

| Decoder | Tune | What the screen shows |
| --- | --- | --- |
| ACARS | VHF airband AM | Aircraft address, two-character label and text. The receiver checks parity and the block check sequence. |
| VDL2 (beta) | A VDL Mode 2 channel, for example 136.975 MHz where in use | Four source address bytes in wire order as hex, followed by a printable preview of the AVLC information field. |
| POCSAG | Analog FM, preferably 25 kHz and no tone | Capcode, function A–D, bit rate and page. The receiver tries 512, 1200 and 2400 bit/s in either polarity. |

## Filter POCSAG by RIC

Highlight **POCSAG** before starting reception. Type one capcode (0–2097151,
up to seven digits) and press OK. Only matching pages update the display.
Back removes one digit. Clear all digits to receive every address again.
The setting lasts until power-off and does not change the codeplug.
It is a display filter with no audible alert.

## Scope and limitations

- Bench status is synthetic PCM and host simulation. Reception, gain, the
  32 kHz discriminator response and sustained CPU load need checking on
  both models with real signals. A quiet display alone does not confirm
  reception. Use an authorized source with a known message for comparison.
- ACARS uses 8 kHz AM audio and 2,400 bit/s MSK. A failed parity or CRC
  check discards the block. Multipart messages are shown one block at a time.
- VDL2 temporarily switches to wide FM discriminator capture at 32 kHz,
  including when the radio normally selects AM. It restores the previous
  profile on exit. It checks the header, deinterleaves up to two data rows
  (498 octets), removes HDLC bit stuffing and requires a valid frame FCS.
  It does not perform Reed–Solomon repair, reconstruct ACARS over AVLC,
  or interpret binary ATN data. Missed frames are possible.
- POCSAG checks extended BCH words and corrects up to two bit errors per
  word. Function A uses the numeric alphabet and B–D use 7-bit text.
  Networks using other function assignments can show the wrong alphabet.
  A valid idle word or the next address ends a page.
- Only the latest message is held in memory. Long previews stop at 240
  characters and use `>` for truncation. Audio discontinuities reset
  synchronization so fragments are never combined across a gap.

## Validation

Run `python3 tools/build_current.py --monitor-cw-tests-only` for the native
decoder tests. The Phase 2 build also runs them. ACARS is also decoded from
audio captured on a DM-32UV (`acars_dm32_audio.h`). The fixtures exercise
timing offsets, polarity, bad checksums, audio loss, BCH correction and
both rectangular and raised-cosine D8PSK signals. The host tests in the
prepared Phase 2 tree also exercise the radio state machine and menu.

```sh
# Build with --tree build/p25-phase2 first.
cd build/p25-phase2/tests/host
make -j4 radioCoreTestCwAprs radioCoreTestMonitorCw uiSignalToolsTest hrc7000FmRxTest
./radioCoreTestCwAprs
./radioCoreTestMonitorCw
./uiSignalToolsTest
./hrc7000FmRxTest
```

For a hardware check, compare a known clean message in each mode, exit
and check normal AM/FM audio, then return to a known P25 channel. Repeat
after a mode change and an interrupted capture. Record the board revision,
frequency, mode, signal level and whether the expected text appeared.

The [ICAO Annex 10 Volume III, chapter 6](https://www.bazl.admin.ch/dam/en/sd-web/QQ3WlrAoWJRb/icao_annex_10_aeronauticaltelecommunicationsvolumeiii-communicat.pdf)
and [ETSI EN 301 841-1](https://www.etsi.org/deliver/etsi_en/301800_301899/30184101/01.03.01_60/en_30184101v010301p.pdf)
define the VDL2 physical layer. See [ITU-R M.584-2](https://www.itu.int/dms_pubrec/itu-r/rec/m/r-rec-m.584-2-199711-i%21%21pdf-e.pdf)
for paging and the [VHF ACARS framing summary](https://gophertrunk.org/acars.html)
for the MSK and block format.
