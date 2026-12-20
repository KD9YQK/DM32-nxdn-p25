<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (c) 2026 Bob KD9YQK -->

# Winlink Express with Packet KISS

Setup example and hardware testing by **Bob, KD9YQK**. See [Packet KISS](packet-kiss.md) for feature details,
radio settings and test limitations.

Bob reports that the earlier guidance below led to a working RF connection to a local Winlink gateway and email
retrieval. The final settings were not exported, so this is a reproducible starting configuration, not a capture
of every field from the tested installation. Winlink version, gateway and exact firmware build were not recorded.

## Radio and cable

1. Boot the radio with Packet KISS-enabled firmware and connect its programming cable to the computer.
2. Identify the cable's **COM port** in Windows Device Manager. Close CPS, flashers and any other serial-port users.
3. Select a simplex **FM** channel on the gateway's published **1200-baud packet** frequency; RX and TX frequencies
   must match. Stop scanning. Use an appropriate antenna and power level.
4. Open **Tools > Packet KISS > Start Packet** and remain on that page.
   Do **not** use **Tools > APRS > KISS on USB** for this procedure.

## Winlink Express settings

Open a **Packet Winlink** session, then its **Settings** dialog. Field wording may vary by Winlink version.
Use your own licensed station callsign in Winlink's station configuration.

| Field | Selection |
|---|---|
| Packet TNC Type | **KISS** |
| Packet TNC Model | **NORMAL** |
| Serial Port | Programming cable's **COM port**, not TCP |
| Serial Port Baud | **115200** |
| TNC / over-air speed | **1200 baud**, not 9600 |
| Automatically launch soundmodem | **Unchecked** |
| Serial format, if offered | **8N1**, flow control **off** |

The radio supplies the modem. Do not launch a soundmodem or select a command-mode TNC such as Kantronics.
**115200** is the computer-to-radio serial speed; **1200** is the over-air speed.

## Connect and retrieve email

1. Choose **Direct** for a gateway reachable without a digipeater; leave **Via** entries empty.
2. Enter the gateway's published packet callsign and SSID. Do not substitute your own callsign as the gateway.
3. Confirm that the selected radio frequency matches that gateway, then click **Start**.
4. Watch for the AX.25 connection and Winlink session exchange. Successful email retrieval, rather than a local
   "Ready" or "Initialization complete" message, establishes end-to-end receive operation.
5. End the session in Winlink. On the radio, select **Stop Packet** or press **Back** to leave the Packet page.

Only transmit with the required authorization and station identification. A real gateway connection transmits RF;
it is not a serial-only test. Packet Winlink is the example tested here, not VARA, ARDOP or Packet P2P.

## Troubleshooting

| Symptom | Check |
|---|---|
| COM port cannot open | Correct cable/driver and COM number; no other program holding the port |
| Ready but no radio transmission | Packet explicitly started; page still open; simplex FM selected; scan stopped; TX permitted |
| Radio transmits but no connection | Gateway callsign/SSID, frequency, availability, antenna and signal path; 1200-baud gateway |
| Unexpected serial behavior | KISS / NORMAL, 115200, 8N1, no flow control; stop conflicting host-port modes |
| Intermittent decoding | Signal quality and packet audio level/timing; change one setting at a time rather than assuming serial speed is RF speed |

Sending and confirming delivery of an outgoing email is a separate test and has not yet been reported.
