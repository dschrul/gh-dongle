# Protocol notes — Guitar Hero Live

How the **Guitar Hero Live** guitar (model `0000654`) and the receiver talk, as implemented
by this firmware. Each supported guitar gets its own notes here as it's added. Two halves:
the 2.4 GHz **RF link** (guitar ↔ dongle) and the **USB** side (dongle ↔ console/PC).

## RF link

The guitar uses Nordic's **Gazell** protocol:

- 2 Mbit/s, CRC-16, 5-byte addresses (4-byte base + 1-byte pipe prefix), max payload 32 bytes.
- The **guitar is the initiator**: it transmits short beacons and listens for the receiver's
  reply, carried back as the Gazell ACK payload. So the receiver acts as the Gazell **host**.
- The guitar **hops a 5-channel table** that it regenerates each pairing session from its
  system address, spread across the band (e.g. `{2, 25, 31, 48, 79}`). The receiver uses the
  same table so they stay in sync.
- Addressing: a base address plus per-pipe prefixes, both derived from the system address.

## Pairing handshake

The guitar walks through three phases; the receiver answers each as an ACK payload. A fixed
3-byte validation tag **`32 53 66`** appears in the later replies.

| Phase | Guitar sends (cmd) | Receiver replies |
|---|---|---|
| **Discovery** | `0x00` / `0x01` | `0x0A` + system address (4 bytes) |
| **System address** (pipe 1) | `0x03` | `0x0B` + echo of request bytes `[4..7]` + `32 53 66` |
| **Device address** | `0x06` | `0x0D` + echo of request bytes `[4..7]` + `32 53 66` |
| **Connected keepalive** (pipe 2) | `0x08` | `0x0E` + `32 53 66` + device address (4 bytes) |

Once connected, the guitar streams controller data and the receiver keeps answering the
`0x08` keepalive to hold the link (otherwise it drops back to searching).

## Connected controller data

Controller packets arrive on **pipe 2**, type `0x08`, and decode as:

| Byte | Field | Values |
|---|---|---|
| 0 | packet type | `0x08` |
| 1–4 | device id | — |
| 5 | 6-fret bitmask | bit per fret |
| 6 | buttons | Hero Power / Pause / GHTV / etc. |
| 7 | d-pad / hat | `0x0F` neutral |
| 9 | strum bar | `0x00` up · `0x80` neutral · `0xFF` down |
| 10 | tilt | `0x80` neutral · higher = tilted up |
| 11 | whammy | `0x80` released → `0xFF` pressed |

## USB side

The receiver enumerates as the genuine GHL dongle: **VID/PID `12BA:074B`**, an IN+OUT HID
gamepad interface, and a 27-byte input report with the GHL layout (frets, d-pad/hat,
strum, whammy and a tilt axis in the positions the console expects). For PlayStation 3 it
also answers the `GET_REPORT(FEATURE)` handshake the console uses to recognize a licensed
controller. The receiver translates the RF controller data above into this USB report.
