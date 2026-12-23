# AIS: ships on the marine data channels

The DM-32UV can list the ships it hears on the two AIS channels, 161.975 and 162.025 MHz. It only receives. This is in
the normal build, not in the P25 Phase 2 one.

1. Turn off scanning and dual watch.
2. Open **Tools → AIS** (**Herramientas → AIS**), or search for AIS.
3. Press **1** or **2** for a channel, or **0** to change between the two every 10 seconds. The VFO moves to that
   frequency, in FM.

The screen shows the frequency, the signal level and the messages received and damaged. Below, one row for each station,
the last one heard first: its name, or its MMSI until the name is known, with the distance and bearing from your position.
Without a position it shows how long ago it was heard. **OK** opens a station with its position, speed, course, status,
type, destination and callsign, as far as they have been received. **Back** returns to the list.

Reception runs while the screen is open. The speaker is quiet, and PTT and APRS reception are off meanwhile.

## Limits

- One receiver: only one channel at a time. Ships use the two in turn, so part of their messages are missed.
- Large ships send their name every 6 minutes. Until then the row shows the MMSI.
- The last 16 stations are kept, until the radio is switched off.
- Messages read: 1, 2, 3, 4, 5, 18, 19, 21 and 24. Others are counted only.
- **Not for navigation or collision avoidance.** The list is incomplete, and positions can be old.

## How it works

The discriminator is captured at 32 kHz, as the Phase 2 build's VDL2 does, with twice the sample ring. The decoder
(`experimental/ais/ais_rx.h`) looks for the end of the training sequence and the start flag at five sampling instants,
which also gives the decision level, so a frequency offset does not matter. Then it takes out the NRZI coding and the bit
stuffing, and checks the frame's FCS.

## Validation

`python3 tools/build_current.py --monitor-cw-tests-only` runs the decoder's test: synthetic GMSK with noise, frequency
offset, either polarity and any timing. The host tests of the prepared tree cover the radio core and the screens
(`radioCoreTestCw`, `uiSignalToolsTest`, `hrc7000FmRxTest`).

On a DM-32UV, a HackRF sent 15 valid messages and one with a wrong FCS into a dummy load on 434.000 MHz, twice. The
radio listed the three stations, received all 30 valid messages and rejected the two damaged ones. Real ships, weak
signals and the change of channel have not been tried on a radio yet.
