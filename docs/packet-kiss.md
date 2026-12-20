<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (c) 2026 Bob KD9YQK -->

# Packet KISS

Packet KISS turns the radio into a serial hardware TNC for 1200-baud Bell 202 AX.25 packet.
Connect a computer through the programming cable; no sound card or external soundmodem is required.
See [Winlink Express setup](packet-kiss-winlink.md) for a worked example.

Contribution and hardware testing: **Bob, KD9YQK**. Based on the existing DM32 fork and RadioFoundry modem,
radio and host-link infrastructure; existing authors' credits and license notices remain unchanged.

## What it does

- Passes raw AX.25 frames between serial KISS port 0 and the radio, without rewriting callsigns or payloads.
- Handles HDLC framing, FCS, modulation/demodulation, channel access and bounded transmit jobs in the radio.
- Leaves AX.25 connections, acknowledgments, retries and applications to the computer.
- Uses an explicit Packet session, separate from **Tools > APRS > KISS on USB**.

This is half-duplex 1200-baud packet, not 9600-baud packet, VARA, ARDOP, a TCP KISS server or a command-prompt TNC.
Other KISS applications may work, but are not established by the Winlink test below.

## Start and stop

1. Use firmware built with `CONFIG_PACKET_KISS=y`. The feature is off by default and requires
   `CONFIG_HOSTLINK`, `CONFIG_FM`, `CONFIG_APRS`, `CONFIG_APRS_AFSK` and `CONFIG_APRS_RX` enabled.
   On the DM32, `CONFIG_DMR=y` is also required for the shared FM receive interrupt.
2. Select a **simplex FM channel** with matching receive/transmit frequencies. Stop scanning and other host-port
   uses. Choose a frequency and transmit power appropriate to your station and the intended packet gateway.
3. Close CPS, flashers, serial terminals and other programs using the programming cable's serial port.
4. Open **Tools > Packet KISS**, then select **Start Packet**. Leave this page open during the session.
5. Configure the computer for serial KISS: **115200 baud, 8 data bits, no parity, 1 stop bit, no flow control**.
   The over-air speed is **1200 baud**, not 115200.
6. Finish the host application's connection, then choose **Stop Packet**, or leave the Packet page with **Back**.

Starting Packet reserves the host port; normal serial commands are not available while it is active.
Packet does not start automatically at boot. Existing radio transmit restrictions still apply.

## Packet settings

Set these while Packet is stopped. **OK** increases a value; holding **OK** decreases it, with wraparound.
Preferences are saved separately from APRS settings. Start with defaults unless your gateway needs different timing.

| Setting | Default | Meaning |
|---|---:|---|
| TX delay x10ms | 30 | Preamble delay in 10 ms units |
| Persistence | 63 | Channel-access persistence, from 0 to 255 |
| Slot x10ms | 10 | Channel-access slot in 10 ms units |
| TX tail x10ms | 3 | Transmit tail in 10 ms units |
| TX audio level | 50 | Packet transmit audio level, from 1 to 100 |

A host can override TX delay, persistence, slot time and TX tail through KISS commands for the running session.
These host overrides do not save new radio preferences. Full duplex is not enabled.

## Test status

Bob, KD9YQK, reports successful flashing/boot, a bench transmit test, and a Winlink Express Packet connection to a
local gateway over RF with email retrieval. This is user-reported hardware evidence, not an automated HIL result.
The setup example reproduces the guidance used for that test; a final settings export and exact firmware image
identity were not recorded.

Outgoing email delivery, repeated reconnects, long transfers/soak, independent-modem interoperability and full
regression checks of other radio functions remain unverified. Do not interpret one successful receive session as
complete validation or a guarantee of compatibility with every gateway.

The submission was checked against the parent fork at `06a701c11f300efd5cdb9fe87b53331ec153027f`.
Native regression checks are not a substitute for building and testing that updated firmware on the radio.
From the generated firmware source tree, run `make -C tests/host run-packet` for the Packet tests.
The fork-level builder tests run with `python3 -m unittest discover -s tests -p test_build_current.py`.
