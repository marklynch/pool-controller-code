# Connect 10 Pool Controller Protocol Documentation

This document describes the proprietary serial protocol used by the Connect 10 pool controller and has been clean-room developed by sniffing the messages on the RS-232 like bus that is used for communications.

## Table of Contents

- [Message Structure](#message-structure)
  - [Message Format](#message-format)
  - [Frame Types](#frame-types)
  - [Checksum Calculation](#checksum-calculation)
  - [Device Addresses](#device-addresses)
- [Command Summary](#command-summary)
- [Commands](#commands)
  - [0x05 — Touchscreen Activation Ack ⚠️](#0x05--touchscreen-activation-ack-️)
  - [0x06 — Lighting Zone Configuration ✅](#0x06--lighting-zone-configuration-)
  - [0x07 — Lighting Zone Color Broadcast ⚠️](#0x07--lighting-zone-color-broadcast-️)
  - [0x0A — Firmware Version ✅](#0x0a--firmware-version-)
  - [0x0B — Channel Status ✅](#0x0b--channel-status-)
  - [0x0D — Active Channels Bitmask ✅](#0x0d--active-channels-bitmask-)
  - [0x0F — Set Channel State ✅](#0x0f--set-channel-state-)
  - [0x10 — Channel Toggle Command ✅](#0x10--channel-toggle-command-)
  - [0x11 — Pump Toggle Request ⚠️](#0x11--pump-toggle-request-️)
  - [0x12 — Device Status ⚠️](#0x12--device-status-️)
  - [0x13 — Chlorinator Change Notice ⚠️](#0x13--chlorinator-change-notice-️)
  - [0x14 — Mode (Spa/Pool) ✅](#0x14--mode-spapool-)
  - [0x15 — Mode Toggle Command (Spa/Pool) ✅](#0x15--mode-toggle-command-spapool-)
  - [0x16 — Water Temperature Reading ✅](#0x16--water-temperature-reading-)
  - [0x17 — Temperature Settings ✅](#0x17--temperature-settings-)
  - [0x18 — Pump Speed Command ✅](#0x18--pump-speed-command-)
  - [0x19 — Temperature Setpoint Command ✅](#0x19--temperature-setpoint-command-)
  - [0x1A — Heater Toggle Command ✅](#0x1a--heater-toggle-command-)
  - [0x1B — Pump Button Activity ✅](#0x1b--pump-button-activity-)
  - [0x1C — Chlorinator Safety Backwash ⚠️](#0x1c--chlorinator-safety-backwash-️)
  - [0x1D — Chlorinator Setpoint ⚠️](#0x1d--chlorinator-setpoint-️)
  - [0x1E — Chlorinator Setpoint Request ✅](#0x1e--chlorinator-setpoint-request-)
  - [0x1F — Chlorinator Reading ✅](#0x1f--chlorinator-reading-)
  - [0x25 — Valve Sync ✅](#0x25--valve-sync-)
  - [0x26 — Configuration ⚠️](#0x26--configuration-️)
  - [0x27 — Valve State Broadcast ✅](#0x27--valve-state-broadcast-)
  - [0x28 — Valve Control Command ✅](#0x28--valve-control-command-)
  - [0x29 — Valve Button ⚠️](#0x29--valve-button-️)
  - [0x2A — Favourite Control Command ✅](#0x2a--favourite-control-command-)
  - [0x2B — Unknown ⚠️](#0x2b--unknown-️)
  - [0x2C — Solar Status Broadcast ⚠️](#0x2c--solar-status-broadcast-️)
  - [0x2D — Solar Setpoint Broadcast ✅](#0x2d--solar-setpoint-broadcast-)
  - [0x31 — Water Temperature Reading (unclamped) ✅](#0x31--water-temperature-reading-unclamped-)
  - [0x36 — Internet Gateway Info Request ✅](#0x36--internet-gateway-info-request-)
  - [0x37 — Internet Gateway Info ⚠️](#0x37--internet-gateway-info-️)
  - [0x38 — Register Data ⚠️](#0x38--register-data-️)
  - [0x39 — Register Read Request ✅](#0x39--register-read-request-)
  - [0x3A — Register Write / Control ✅](#0x3a--register-write--control-)
  - [0x3B — Pump Speed Telemetry ✅](#0x3b--pump-speed-telemetry-)
  - [0x3C — Light Resync Command ⚠️](#0x3c--light-resync-command-️)
  - [0x41 — Heater Target State ⚠️](#0x41--heater-target-state-️)
  - [0xFD — Controller Day/Time/Clock ✅](#0xfd--controller-daytimeclock-)
- [Appendix A: Register Dispatch Table](#appendix-a-register-dispatch-table)
- [Implementation Notes](#implementation-notes)

---

## Message Structure

All messages follow this basic structure:

```
[START] [SRC_HI] [SRC_LO] [DST_HI] [DST_LO] [FRAME_TYPE_HI] [FRAME_TYPE_LO] [CMD] [LENGTH] [HEADER_CHECKSUM] [DATA...] [DATA_CHECKSUM] [END]
```

### Message Format

| Offset | Field           | Description                                                       |
| ------ | --------------- | ----------------------------------------------------------------- |
| 0      | START           | Always `0x02`                                                     |
| 1-2    | SOURCE          | Source device address (big endian)                                |
| 3-4    | DEST            | Destination device address (big endian)                           |
| 5-6    | FRAME_TYPE      | `0x80 0x00` = frame with data, `0x00 0x00` = frame with no data (see [Frame Types](#frame-types)) |
| 7      | COMMAND         | Command byte (message type)                                       |
| 8      | LENGTH          | Total message length in bytes (including START and END bytes)     |
| 9      | HEADER_CHECKSUM | Sum of bytes 0–8, masked to 8 bits (`sum(bytes[0..8]) & 0xFF`)    |
| 10+    | DATA            | Payload data (varies by message type)                             |
| N-2    | DATA_CHECKSUM   | Sum of all data bytes (from index 10 to N-3) masked with 0xFF. Frames with data only |
| N-1    | END             | Always `0x03`                                                     |

### Frame Types

The FRAME_TYPE bytes select one of two frame layouts:

| FRAME_TYPE | Name | Layout | LENGTH | Data checksum |
|------------|------------|--------|--------|---------------|
| `80 00` | Frame with data    | Header, header checksum, payload, data checksum, END | `0x0C` or more | Present, even with zero payload bytes |
| `00 00` | Frame with no data | Header, header checksum, END                         | Always `0x0B`  | Absent |

A frame with no data carries nothing beyond its CMD byte: bytes 0–8 are the header, byte 9 the header checksum and byte 10 END. Almost all traffic uses frames with data.

The same CMD can appear as either type. For example, [0x15](#0x15--mode-toggle-command-spapool-) comes both with a 1-byte payload and with no data, and the Touchscreen treats the two the same.

Frames with no data seen so far:

| CMD | Source → Destination | Meaning |
|-----|----------------------|---------|
| `0x13` | `0x0081` VX 11S v3, `0x0084` Viron Chlorinator, `0x0090` RolaChem → Broadcast | [Chlorinator Change Notice](#0x13--chlorinator-change-notice-️); sent next to the chlorinator's [0x12](#0x12--device-status-️) status |
| `0x15` | `0x0062` Connect 10, `0x0074` ICI Gas Heater, `0x0090` RolaChem → Broadcast | [Mode toggle](#without-payload-) |
| `0x1A` | `0x0050` Touchscreen → `0x007F` All Heaters | [Heater Toggle Command](#0x1a--heater-toggle-command-) |

Any other FRAME_TYPE value is invalid, and the frame is discarded.

### Checksum Calculation

There are two checksums in every frame with data (a [frame with no data](#frame-types) has only the header checksum):

**Header checksum** (byte 9): Sum of bytes 0–8 masked to 8 bits:

```c
uint8_t header_checksum = 0;
for (int i = 0; i < 9; i++) {
    header_checksum += data[i];
}
// header_checksum &= 0xFF  (implicit for uint8_t)
```

**Data checksum** (second-to-last byte): Sum of payload bytes from index 10 to (length - 3), masked to 8 bits:

```c
uint32_t sum = 0;
for (int i = 10; i < len - 2; i++) {
    sum += data[i];
}
uint8_t data_checksum = sum & 0xFF;
```

### Device Addresses

A 16-bit bus address splits into a **12-bit device family** (upper 12 bits) and a **4-bit model** within that family (low nibble). The Touchscreen shows an address it has no name for as `Other Device (<family>,<model>)` in decimal, e.g. `0x00D2` → `Other Device (13,2)` and `0xAC1D` → `Other Device (2753,13)`. Changing only the low nibble (`0xAC1D` → `0xAC1E`) changes only the second number (`(2753,14)`).

The low nibble is a model, not an instance number: each family is a list of related products, and the heaters and chlorinators each hold several different products.

#### Observed on the bus

| Address  | Device            | Description                       |
| -------- | ----------------- | --------------------------------- |
| `0x0050` | Touch Screen      | Touch screen interface            |
| `0x0062` | Connect 10        | Main pool controller              |
| `0x006F` | Internal Channels | Internal messages for active channels sent to this address |
| `0x0070` | Genus Heater      | Active i25 Evo electric heater    |
| `0x0072` | HiNRG Gas Heater  | Astral/Fluidra HiNRG gas pool heater |
| `0x0074` | ICI Gas Heater    | Astral/Fluidra ICI 400B NG gas pool heater |
| `0x007F` | All Heaters | Address for the whole heater family, which the Touchscreen writes to. Carries the heater-setpoint pair ([0x19](#0x19--temperature-setpoint-command-) slot `0x03`) and the [0x1A](#0x1a--heater-toggle-command-) / [0x41](#0x41--heater-target-state-️) heater commands. Never observed transmitting; the heaters answer from their own addresses. |
| `0x0081` | VX 11S v3 Salt Chlorinator | Salt chlorinator (VX 11S v3)|
| `0x0084` | Viron Chlorinator | Chemistry/chlorinator module (alternate variant; mutually exclusive with `0x0090`) |
| `0x0090` | RolaChem          | Chemistry/chlorinator module      |
| `0x00A0` | Viron Pump        | Viron XT Variable Speed Pump      |
| `0x00F0` | Internet Gateway  | Internet gateway module           |
| `0xAC1D` | Pool Controller ESP32 | This bridge firmware's own bus identity. Every command the firmware sends uses it, and the Touchscreen acts on them without impersonation |
| `0xFFFF` | Broadcast         | Broadcast to all devices          |

#### Touchscreen device name table

Mapped on a Touchscreen running firmware 2.8 by broadcasting a [0x0A](#0x0a--firmware-version-) Firmware Version frame (`02 00 <lo> FF FF 80 00 0A 0E <hdr_ck> 01 09 0A 03`) from each address and reading the name the Touchscreen lists for it. "Other Device" rows are addresses the Touchscreen has no name for. The table is not complete: the ICI Gas Heater is a real device at `0x0074` but shows as `Other Device (7,4)`.

The families group by function:

| Address  | Family | Model | Function                          | Touchscreen name       | Notes |
| -------- | ------ | ----- | --------------------------------- | ---------------------- | ----- |
| `0x0000` | 0      | 0     | Unknown                           | Other Device (0,0)     | |
| `0x0010` | 1      | 0     | Unknown                           | Other Device (1,0)     | |
| `0x0020` | 2      | 0     | Unknown                           | Other Device (2,0)     | |
| `0x0030` | 3      | 0     | Unknown                           | Other Device (3,0)     | |
| `0x0040` | 4      | 0     | Lighting controllers              | Delta Lighting         | |
| `0x0041` |        | 1     |                                   | Connect Lite           | |
| `0x0042` |        | 2     |                                   | Other Device (4,2)     | |
| `0x0050` | 5      | 0     | Touchscreen                       | Other Device (5,0)     | The Touchscreen's own address; it does not list itself by name |
| `0x0060` | 6      | 0     | Main controllers and relay boards | Relay Board            | |
| `0x0061` |        | 1     |                                   | Plus 4 Relay Board     | |
| `0x0062` |        | 2     |                                   | Connect 10             | Observed on the bus |
| `0x0063` |        | 3     |                                   | Connect Lite Plus      | |
| `0x0064` |        | 4     |                                   | Other Device (6,4)     | |
| `0x006F` |        | 15    |                                   | Other Device (6,15)    | Internal Channels: a sub-address the Touchscreen writes to (see below) |
| `0x0070` | 7      | 0     | Heaters                           | Genus Heater           | Observed on the bus |
| `0x0071` |        | 1     |                                   | Viron Heater           | Observed on the bus as a Viron Gas Heater |
| `0x0072` |        | 2     |                                   | HiNRG Heater           | Observed on the bus |
| `0x0073` |        | 3     |                                   | Other Device (7,3)     | |
| `0x0074` |        | 4     |                                   | Other Device (7,4)     | Observed on the bus as an ICI Gas Heater |
| `0x007F` |        | 15    |                                   | Other Device (7,15)    | All Heaters: the heater family address the Touchscreen writes to (see below) |
| `0x0080` | 8      | 0     | Chlorinators                      | VX Chlorinator TM      | |
| `0x0081` |        | 1     |                                   | VX Chlorinator NT      | Observed on the bus as a VX 11S v3 |
| `0x0082` |        | 2     |                                   | E-Series Chlorinator   | |
| `0x0083` |        | 3     |                                   | US VX Chlorinator      | |
| `0x0084` |        | 4     |                                   | Viron Chlorinator      | Observed on the bus |
| `0x0085` |        | 5     |                                   | Other Device (8,5)     | |
| `0x0090` | 9      | 0     | Chemistry controllers             | RolaChem               | Observed on the bus |
| `0x0091` |        | 1     |                                   | Other Device (9,1)     | |
| `0x0092` |        | 2     |                                   | Other Device (9,2)     | |
| `0x00A0` | 10     | 0     | Pumps                             | P300 Three Speed Pump  | Observed on the bus as a Viron XT variable-speed pump |
| `0x00A1` |        | 1     |                                   | Solar Pump             | |
| `0x00A2` |        | 2     |                                   | Viron Three-speed Pump | |
| `0x00A3` |        | 3     |                                   | Other Device (10,3)    | |
| `0x00B0` | 11     | 0     | Wireless / RF                     | Genus II FM Receiver   | |
| `0x00B1` |        | 1     |                                   | Wireless Transceiver   | |
| `0x00B2` |        | 2     |                                   | RF Handheld Remote     | |
| `0x00B3` |        | 3     |                                   | Other Device (11,3)    | |
| `0x00C0` | 12     | 0     | Wired remotes and expansion       | Spa Remote TM          | |
| `0x00C1` |        | 1     |                                   | Spa Remote NT          | |
| `0x00C2` |        | 2     |                                   | Plus 4 Controller      | |
| `0x00C3` |        | 3     |                                   | Other Device (12,3)    | |
| `0x00D0` | 13     | 0     | Solar                             | Solar Controller       | |
| `0x00D1` |        | 1     |                                   | Solar Roof Sensor      | |
| `0x00D2` |        | 2     |                                   | Other Device (13,2)    | |
| `0x00E0` | 14     | 0     | Unknown                           | Other Device (14,0)    | |
| `0x00F0` | 15     | 0     | Internet Gateway                  | Internet Gateway       | Observed on the bus |
| `0x00F1` |        | 1     |                                   | Other Device (15,1)    | |
| `0xAC1D` | 2753   | 13    | Pool Controller ESP32             | Other Device (2753,13) | Pool Controller ESP32: this bridge firmware's own bus identity |

Other patterns:

- **Model `F` is a family address**, not a product: `0x006F` (Internal Channels) and `0x007F` (All Heaters) are both written to by the Touchscreen and never transmit. For `0x007F` this is confirmed: an ICI gas heater (`0x0074`) and a Genus heat pump (`0x0070`) both act on the [0x1A Heater Toggle Command](#0x1a--heater-toggle-command-) sent there. By the same reading `0x006F` would address family 6, the Connect 10 controllers, which switch the channel outputs that its [0x0D](#0x0d--active-channels-bitmask-) bitmask describes; that is untested ⚠️ The Touchscreen has no name for either (`Other Device (6,15)` / `(7,15)`), even though it sends to both.
- **Some product names appear in more than one family**: Plus 4 Relay Board (`0x0061`) and Plus 4 Controller (`0x00C2`); Connect Lite (`0x0041`) and Connect Lite Plus (`0x0063`).
- **Some devices use an address the Touchscreen names as a different product**: a Viron XT variable-speed pump is on the bus at `0x00A0`, which the Touchscreen names P300 Three Speed Pump, and a VX 11S v3 at `0x0081`, which it names VX Chlorinator NT.

---

## Command Summary

The command byte (byte 7) identifies the message type. Some commands are universal across sources (same payload layout regardless of who sends — e.g. `0x0A`); others are source-dependent (same CMD byte, different payload per source — e.g. `0x12`, `0x16`, `0x17`).

Click any CMD in the first column to jump to the full section in [Commands](#commands). The **In code?** column distinguishes commands that have an actual handler in `message_decoder.c` from those that are only documented in this file.

| CMD                                                            | Name                                | Direction                                                              | Variants / Notes                                                                            | In code?                |
|----------------------------------------------------------------|-------------------------------------|------------------------------------------------------------------------|---------------------------------------------------------------------------------------------|-------------------------|
| [`0x05`](#0x05--touchscreen-activation-ack-️)                  | Touchscreen Activation Ack          | `0x0050` → Broadcast                                                   | 1-byte payload (`0x00` or `0x01` observed); sent after a mode or favourite activation     | Yes (log-only)          |
| [`0x06`](#0x06--lighting-zone-configuration-)                  | Lighting Zone Configuration         | `0x0050` → Broadcast                                                   |                                                                                             | Yes                     |
| [`0x07`](#0x07--lighting-zone-color-broadcast-️)               | Lighting Zone Color Broadcast       | `0x0050` → Broadcast                                                   | `{zone_idx, color}`; only emitted for multicolor-capable zones; shared color code table, per-model subsets; dispatched on CMD byte alone | Yes (log-only)          |
| [`0x0A`](#0x0a--firmware-version-)                             | Firmware Version                    | `0x0050`, `0x0062`, `0x0070`, `0x0074`, `0x0081`, `0x0084`, `0x0090`, `0x00A0`, `0x00F0`, `0xAC1D` → Broadcast | Same `{major, minor}` payload across all sources; dispatched on CMD byte alone              | Yes (unified handler)   |
| [`0x0B`](#0x0b--channel-status-)                               | Channel Status                      | `0x0050` → Broadcast                                                   |                                                                                             | Yes                     |
| [`0x0D`](#0x0d--active-channels-bitmask-)                      | Active Channels Bitmask             | `0x0050` → `0x006F` Internal Channels                                  | Unicast                                                                                     | Yes                     |
| [`0x0F`](#0x0f--set-channel-state-)                | Set Channel State          | `0x0081`, `0x0084`, `0x0062`, `0xAC1D` → `0x0050`                                                  | `{channel, state}` — sets a **pump-driven** channel to a named state directly (Off/Auto/On/Low/Med/High). The Connect 10 sends it for its Cleaning button | Yes                     |
| [`0x10`](#0x10--channel-toggle-command-)                      | Channel Toggle Command              | `0x00F0`, `0x0062`, `0xAC1D` → Broadcast                               | Same 1-byte channel-index payload from either source; dispatched on CMD byte alone         | Yes (unified handler)   |
| [`0x11`](#0x11--pump-toggle-request-️)                         | Pump Toggle Request                 | `0x0090` RolaChem → `0x0050`                                           | Unicast, 1-byte payload `0x01`; sent from the RolaChem's own screen, and the Touchscreen steps the Filter channel one state as for a [0x10](#0x10--channel-toggle-command-) | **No (doc only)**       |
| [`0x12`](#0x12--device-status-️)                               | Device Status                       | `0x0050`, `0x0062`, `0x0070`–`0x0072`, `0x0074`, `0x0081`, `0x0084`, `0x0090`, `0x00F0` → Broadcast | Payload layout differs per source; dispatched on CMD byte, routed by source address         | Yes (per-source)        |
| [`0x13`](#0x13--chlorinator-change-notice-️)                   | Chlorinator Change Notice           | `0x0081`, `0x0084`, `0x0090` → Broadcast                               | Frame with no data (LEN `0x0B`, FRAME_TYPE `00 00`); from the RolaChem it heads an off-cycle status burst when a setup change is saved at its screen, and the Touchscreen answers with `0x14` and `0x0B` | **No (doc only)**       |
| [`0x14`](#0x14--mode-spapool-)                                 | Mode (Spa/Pool)                     | `0x0050` → Broadcast                                                   |                                                                                             | Yes                     |
| [`0x15`](#0x15--mode-toggle-command-spapool-)                  | Mode Toggle Command (Spa/Pool)      | `0x0050`, `0x0062`, `0x0074`, `0x0090`, `0xAC1D` → Broadcast           | Toggles the mode, in two forms by LEN: `0x0B` (frame with no data, FRAME_TYPE `00 00`) from the Connect 10 Pool/Spa button, the ICI Gas Heater, the RolaChem's screen and our firmware; `0x0D` carries one byte, which the Touchscreen ignores, and is only seen injected; dispatched on CMD byte alone | Yes (both forms)        |
| [`0x16`](#0x16--water-temperature-reading-)                    | Water Temperature Reading           | `0x0062` (LEN `0x0E`), `0x0070`/`0x0071`/`0x0072`/`0x0074` (LEN `0x0D`) → Broadcast | Payload length differs by source: LEN `0x0E` = `{temp1, temp2}`, LEN `0x0D` = `{temp1}`; dispatched on CMD byte alone | Yes (unified handler)   |
| [`0x17`](#0x17--temperature-settings-)                         | Temperature Settings                | `0x0050` (LEN `0x10`), `0x0070`/`0x0071`/`0x0072`/`0x0074` (LEN `0x0E`) → Broadcast | Source-dependent payload layout                                                             | Yes (per-source)        |
| [`0x18`](#0x18--pump-speed-command-)                           | Pump Speed Command                  | `0x0050`, `0x0084` → `0x00A0` Viron XT Pump                            | Set pump speed (low/med/high)                                                       | Yes                     |
| [`0x19`](#0x19--temperature-setpoint-command-)                 | Temperature Setpoint Command        | `0x00F0` Gateway, `0x0050` Touchscreen, `0xAC1D` → Broadcast           | Sub-dispatched by slot byte (`0x01`/`0x02` Pool/Spa from Gateway, `0x03` heater pair from Touchscreen); dispatched on CMD byte alone | Yes (unified handler)   |
| [`0x1A`](#0x1a--heater-toggle-command-)                             | Heater Toggle Command               | `0x0050` → `0x007F` All Heaters                                        | Unicast frame with no data (LEN `0x0B`, FRAME_TYPE `00 00`) that toggles the heater on/off; sent in a mode change when the heater needs switching | Yes (log-only)          |
| [`0x1B`](#0x1b--pump-button-activity-)                         | Pump Button Activity                | `0x00A0` Viron XT Pump → Broadcast                                      | Speed button pressed on pump (Low/Med/High)                                                  | Yes (log-only)          |
| [`0x1C`](#0x1c--chlorinator-safety-backwash-️)                  | Chlorinator Safety Backwash         | `0x0081` VX 11S v3 → Broadcast                                          | `01` while a Safety Backwash run is in progress, repeated every ~60 s; `00` marks the end only of a run that ends on one of those cycles; dispatched on CMD byte alone | Yes                     |
| [`0x1D`](#0x1d--chlorinator-setpoint-️)                         | Chlorinator Setpoint                | `0x0090` RolaChem, `0x0084` Viron, `0x0081` VX 11S v3 → Broadcast         | Byte 10: `0x00`=chlorine output level (VX 11S v3 only), `0x01`=pH, `0x02`=ORP; dispatched on CMD byte alone | Yes (unified handler)   |
| [`0x1E`](#0x1e--chlorinator-setpoint-request-)                 | Chlorinator Setpoint Request        | `0x0050` Touchscreen, `0xAC1D` → Broadcast                              | Byte 10: `0x01`=pH, `0x02`=ORP; same payload as `0x1D`, which carries the confirmed value; dispatched on CMD byte alone | Yes (log-only; sent for HA setpoint changes) |
| [`0x1F`](#0x1f--chlorinator-reading-)                          | Chlorinator Reading                 | `0x0090` RolaChem, `0x0084` Viron → Broadcast                          | Byte 10: `0x01`=pH, `0x02`=ORP; same payload from both sources; dispatched on CMD byte alone | Yes (unified handler)   |
| [`0x25`](#0x25--valve-sync-)                                   | Valve Sync                          | `0x0050` → `0x006F` Internal Channels                                  | Unicast; valve counterpart of `0x0D`; dispatched on CMD byte alone                          | Yes (log-only)          |
| [`0x26`](#0x26--configuration-️)                               | Configuration                       | `0x0050` → Broadcast                                                   |                                                                                             | Yes                     |
| [`0x27`](#0x27--valve-state-broadcast-)                        | Valve State Broadcast               | `0x0050` → Broadcast                                                   | Slot count + 3 bytes per slot; count is `0x00` (LEN `0x0D`) until a valve zone is configured, then `0x02` (LEN `0x13`); dispatched on CMD byte alone | Yes                     |
| [`0x28`](#0x28--valve-control-command-)                        | Valve Control Command               | `0x00F0` Gateway, `0xAC1D` → Broadcast                                 |                                                                                             | **No (doc only)**       |
| [`0x29`](#0x29--valve-button-️)                                | Valve Button                        | `0x0062` Connect 10 → Broadcast                                        | 1-byte 0-based valve index; sent when a Valve button is pressed on the controller; the Touchscreen answers with `0x27`; dispatched on CMD byte alone | Yes (log-only)          |
| [`0x2A`](#0x2a--favourite-control-command-)                    | Favourite Control Command           | `0x00F0` Gateway, `0x0062` Connect 10, `0xAC1D` → `0x0050` Touchscreen   | Unicast; dispatched on CMD byte alone (source-agnostic). The Connect 10 sends All Auto (`0x81`) for its Auto button | Yes (unified handler)   |
| [`0x2B`](#0x2b--unknown-️)                                     | Unknown (heartbeat)                 | `0x0062` Connect 10 → `0x0050` Touchscreen                            | Unicast ~60 s; payload `[02 00]` observed; meaning unknown. Handler flags any deviation      | Yes (log-only + flag)   |
| [`0x2C`](#0x2c--solar-status-broadcast-️)                      | Solar Status Broadcast              | `0x0050` Touchscreen → Broadcast                                       | Byte 11 = solar mode (Off/Auto/On); byte 15 = temperature differential °C; dispatched on CMD byte alone | Yes                     |
| [`0x2D`](#0x2d--solar-setpoint-broadcast-)                     | Solar Setpoint Broadcast            | `0x0050` Touchscreen → Broadcast                                       | Fired when the solar setpoint is changed; 1-byte °C value; dispatched on CMD byte alone     | Yes (log-only)          |
| [`0x31`](#0x31--water-temperature-reading-unclamped-)          | Water Temperature Reading (unclamped) | `0x0062` → Broadcast                                                   | Same `{temp1, temp2}` field layout as `0x16`; different not-connected encoding (`>= 0x80` vs `0x00`); shared handler, not published | Yes (unified handler)   |
| [`0x36`](#0x36--internet-gateway-info-request-)               | Internet Gateway Info Request       | `0x0050` Touchscreen → `0x00F0` Gateway                                | Unicast; byte 10 selects the item (`0x01` network config, `0x02` comms status, `0x04` serial, `0x05` firmware version) and the Gateway answers with the matching `0x37`; `0x03` is a Reconnect command with no reply; dispatched on CMD byte alone | Yes (log-only)          |
| [`0x37`](#0x37--internet-gateway-info-️)                       | Internet Gateway Info               | `0x00F0` → Broadcast                                                   | Byte 10 (item ID) selects the variant: network config (`0x01`), comms status (`0x02`), serial (`0x04`), firmware version (`0x05`); LEN alone is ambiguous (`0x02` and `0x05` are both `0x0F`); sent on its own and in reply to `0x36`; dispatched on CMD byte alone | Yes (routed by item)    |
| [`0x38`](#0x38--register-data-️)                               | Register Data (Response)            | `0x0050` Touchscreen, `0x0070` Genus / `0x0072` HiNRG / `0x0074` ICI Heater → Broadcast | Universal register system — sub-dispatched by register + slot (see [Appendix A](#appendix-a-register-dispatch-table)); dispatched on CMD byte alone | Yes (unified handler)   |
| [`0x39`](#0x39--register-read-request-)                        | Register Read Request               | `0x00F0` Gateway, `0x0070` Genus Heater, `0xAC1D` → Broadcast          | Dispatched on CMD byte alone (source-agnostic)                                              | Yes (unified handler)   |
| [`0x3A`](#0x3a--register-write--control-)                      | Register Write / Control            | `0x00F0`, `0x0084`, `0xAC1D` → Broadcast; `0x0050` → `0x00F0`          | Same `{register, slot, value}` payload from every source; dispatched on CMD byte alone. Used for Light Zone state (`0xC0`–`0xC7`/slot `0x01`) and color (`0xD0`–`0xD7`/slot `0x01`), Heater Control (`0xE6`/slot `0x00`), Heater 2 pool setpoint (`0xEA`/slot `0x00`), and, from the Touchscreen, the Gateway's WiFi SSID/password (`0xD0`/`0xD1`, slot `0x07`) | Yes (both)              |
| [`0x3B`](#0x3b--pump-speed-telemetry-)                                   | Pump Speed Telemetry                | `0x00A0` Viron XT Pump → Broadcast                                      | Big-endian RPM (LEN `0x0E`), plus big-endian power in W on newer pump firmware (LEN `0x10`); ~60 s | Yes                     |
| [`0x3C`](#0x3c--light-resync-command-️)                       | Light Resync Command               | `0x0050`, `0xAC1D` → Broadcast                                         | 1-byte zone index; resyncs the zone's light; observed during light config and color operations; dispatched on CMD byte alone | Yes (log-only)          |
| [`0x41`](#0x41--heater-target-state-️)                  | Heater Target State                 | `0x0050` → `0x007F` All Heaters                                        | `{state, heater?}`; sent after every Touchscreen `0x1A`, naming the state it produced; ignored by an ICI gas heater | Yes (log-only)          |
| [`0xFD`](#0xfd--controller-daytimeclock-)                      | Controller Day/Time/Clock           | `0x0050` → Broadcast                                                   |                                                                                             | Yes                     |

---

## Commands

The protocol is organised around a single-byte CMD identifier carried in byte 7 of every frame. Each section below documents one CMD, in ascending hex order, covering all known sources, sub-variants (by LENGTH, slot, or source where they differ), payload layout, and any handler notes.

Read this section linearly to learn the protocol bottom-up, or jump in via:

- the [Command Summary](#command-summary) master table for a one-line summary of every CMD plus its source/destination directions and whether it has a handler in `message_decoder.c`;
- the [Table of Contents](#table-of-contents) for direct links;
- [Appendix A](#appendix-a-register-dispatch-table) when you're looking for a specific register inside the universal register message ([0x38](#0x38--register-data-️)).

Status markers in section titles: ✅ = fully decoded (every byte's meaning is known), ⚠️ = unknowns remain (unknown bytes, bits, values, or tentative interpretations). Handler presence in the firmware is conveyed separately via the master table's **In code?** column.

### 0x05 — Touchscreen Activation Ack ⚠️

Single-byte broadcast emitted by the Touchscreen (`0x0050`) immediately after a mode or favourite activation, ahead of the corresponding mode, active-channel, and channel-status broadcasts that announce the resulting state.

**Pattern:** `02 00 50 FF FF 80 00 05 0D E2`

**Example:**

```
02 00 50 FF FF 80 00 05 0D E2 01 01 03
                              ^^ Always 0x00 or 0x01 in observed captures
```

**Data Fields:**

- Byte 10: Acknowledgement value (always `0x00` or `0x01` in observed captures)
- Byte 11: Data checksum (equals byte 10, the only payload byte)

**Notes:**

- Decoded in code by `handle_touchscreen_activation_ack` — log-only, no `pool_state` update. Any byte-10 value other than `0x00`/`0x01` is recorded as an "undocumented" entry on the Unknown Messages page.
- Triggered by [0x2A Favourite Control Command](#0x2a--favourite-control-command-); see that section for the full activation sequence.
- Status ⚠️ because the meaning of the constants `0x00` and `0x01` is unconfirmed — it could be a fixed "ack" sentinel or a single-value-observed flags field.

---

### 0x06 — Lighting Zone Configuration ✅

Indicates which lighting zones are installed and their current on/off state. Broadcast by the Touchscreen (`0x0050`).

**Pattern:** `02 00 50 FF FF 80 00 06 0E E4`

**Example:**

```
02 00 50 FF FF 80 00 06 0E E4 00 00 00 03
                              ^^ Zone index (0-7 for zones 1-8)
                                 ^^ Light status (00 off, 01 on)
```

**Data Fields:**

- Byte 10: Zone index (`0x00` to `0x07` for zones 1-8)
- Byte 11: Light status (`0x00` off, `0x01` on)
- Byte 12: Data checksum (sum of bytes 10–11)

**Notes:**

- Only indices `0x00`–`0x03` have been observed directly. The `0x04`–`0x07` half is taken from the 8-wide slot-`0x01` light zone register families, which a real install has been seen using for zones 5–8 (see [Appendix A](#appendix-a-register-dispatch-table)); an install with more than four zones should exercise it here too.

---

### 0x07 — Lighting Zone Color Broadcast ⚠️

Reports a lighting zone's current color — the CMD companion to [0x06 Lighting Zone Configuration](#0x06--lighting-zone-configuration-), with the same frame shape. Broadcast by the Touchscreen (`0x0050`), but only for multicolor-capable zones (those with the [Light Zone Multicolor register](#appendix-a-register-dispatch-table) `0xA0`+/slot `0x01` set to `0x01`); zones without multicolor never emit this CMD even though their Light Zone Color register still broadcasts a static value.

**Pattern:** `02 00 50 FF FF 80 00 07 0E E5`

**Example:**

```
02 00 50 FF FF 80 00 07 0E E5 00 05 05 03
                              ^^ Zone index (0-7 for zones 1-8)
                                 ^^ Color code (0x05 here)
```

**Data Fields:**

- Byte 10: Zone index (`0x00` to `0x07` for zones 1-8)
- Byte 11: Color code — same value and enumeration as the zone's Light Zone Color register (`0xD0`+zone, slot `0x01`)
- Byte 12: Data checksum (sum of bytes 10–11)

**Notes:**

- The color byte tracks the zone's `0xD0`+/slot `0x01` register exactly: in a capture where the zone-1 color was changed from the Viron Chlorinator's app, the `0x07` payload flipped `00 05` → `00 01` within 120 ms of the `0xD0` register rebroadcasting `0x01` (Red).
- Color codes come from the shared color table (each light model exposes a subset, selected by the Multicolor Light Type register `0xF0`) — see [Light Zone Color Control](#light-zone-color-control-register-0xd00xd7-slot-0x01-️).
- ⚠️ Only zone index `0x00` has been observed (the only multicolor-configured zone on the observed install), so the zone-index reading of byte 10 is inferred from the CMD `0x06` layout rather than confirmed across zones. The `0x00`–`0x07` range likewise follows CMD `0x06` and the 8-wide light zone register families.

---

### 0x0A — Firmware Version ✅

Firmware-version announcement (`{major, minor}` payload) broadcast by multiple devices on the bus. CMD byte (`0x0A`) and payload layout are identical across every observed source — the source address selects which device is announcing its firmware. Dispatched in code by a single source-agnostic handler.

**Pattern:** `02 <SRC_HI> <SRC_LO> FF FF 80 00 0A 0E <HDR_CK>`

A broadcast frame with data and LENGTH `0x0E`: 14 bytes in total, carrying a 2-byte payload. Every sender uses the same header apart from its own source address in bytes 1–2. The header checksum (byte 9) changes with the source, and works out to `(0x98 + SRC_HI + SRC_LO) & 0xFF`, because the fixed header bytes sum to `0x98`. The table below gives each source's full header.

**Example (Internet Gateway, v5.1):**

```
02 00 F0 FF FF 80 00 0A 0E 88 05 01 06 03
                              ^^ Major version (5)
                                 ^^ Minor version (1)
                                    ^^ Data checksum (0x05 + 0x01 = 0x06)
                                       ^^ END
                              → Version 5.1
```

**Data Fields:**

- Byte 10: Major version number
- Byte 11: Minor version number
- Byte 12: Data checksum (sum of bytes 10–11)

**Known sources and observed samples:**

| Source   | Device                                   | Full prefix (bytes 0–9)                 | Observed payload (bytes 10–12) | Version       |
|----------|------------------------------------------|-----------------------------------------|--------------------------------|---------------|
| `0x0050` | Touchscreen                              | `02 00 50 FF FF 80 00 0A 0E E8`         | `02 08 0A`                     | 2.8           |
| `0x0062` | Connect 10 Controller                    | `02 00 62 FF FF 80 00 0A 0E FA`         | `02 06 08`                     | 2.6           |
| `0x0070` | Genus Heater (Active i25 Evo)            | `02 00 70 FF FF 80 00 0A 0E 08`         | `14 00 14`                     | 20.0          |
| `0x0074` | ICI Gas Heater                           | `02 00 74 FF FF 80 00 0A 0E 0C`         | `02 06 08`                     | 2.6           |
| `0x0081` | VX 11S v3 Salt Chlorinator               | `02 00 81 FF FF 80 00 0A 0E 19`         | `05 02 07`                     | 5.2           |
| `0x0084` | Viron Chlorinator                        | `02 00 84 FF FF 80 00 0A 0E 1C`         | `05 07 0C`                     | 5.7           |
| `0x00A0` | Viron XT Pump                            | `02 00 A0 FF FF 80 00 0A 0E 38`         | `01 09 0A`                     | 1.9           |
| `0x00F0` | Internet Gateway                         | `02 00 F0 FF FF 80 00 0A 0E 88`         | `05 01 06` / `05 00 05`        | 5.1 / 5.0     |
| `0xAC1D` | Pool Controller ESP32 (this firmware)    | `02 AC 1D FF FF 80 00 0A 0E 61`         | `01 13 14`                     | 1.19          |

**Notes:**

- Decoded by the source-agnostic `handle_firmware_version` handler (matches on `data[7] == 0x0A` regardless of source); the version is stored on the source's entry in the seen-devices list, for every source.
- This firmware broadcasts its own from `0xAC1D`: once about 5 s after startup, then every 60 s. The pair is the major and minor of the release (`v1.19.0` → 1.19; an untagged build sends 0.0). The Touchscreen lists the bridge as `Other Device (2753,13)`.
- The same `{major, minor}` pair is also redundantly embedded in the Internet Gateway variant of [0x12 — Device Status](#0x12--device-status-️); firmware-version state population is performed once here.
- **Repeated about once a minute, not only at startup.** Each device that sends it repeats it periodically. On the install with the Viron Chlorinator, all six sources sent it, at intervals of about 28 s (Connect 10) to 60 s. On the install with the RolaChem, the Touchscreen and Internet Gateway send it about every 60 s, but the Connect 10 (`0x0062`) and RolaChem (`0x0090`) sent none in a 6.6-hour capture. Rebooting the Touchscreen did not prompt them to send one either. The RolaChem sends its own (2.1) only in the burst headed by its [0x13 Chlorinator Change Notice](#0x13--chlorinator-change-notice-️), when a setup change is saved at its screen. A device can therefore be present on the bus with its firmware version never announced.

---

### 0x0B — Channel Status ✅

Detailed status for all configured channels. Broadcast by the Touchscreen (`0x0050`).

**Pattern:** `02 00 50 FF FF 80 00 0B 25 00`

**Example:**

```
02 00 50 FF FF 80 00 0B 25 00 08 01 00 00 02 00 00 FE 00 00 FE 00 00 0B 02 01 09 00 00 FD 00 00 00 00 00 1B 03
                              ^^ Number of channels
                                 ^^  Channel 1: Type=1 (Filter)
                                    ^^ Channel 1: State (00 off, 01, Auto, 02 On)
                                       ^^ Channel 1:  currently active (either on or auto timer)
                                         ^^ Channel 2: Type=2 (Cleaner)
                                            etc
```

**Data Fields:**

- Byte 10: Number of channels
- Bytes 11+: For each channel (3 bytes):
  - Byte 0: Channel type — see lookup table below
  - Byte 1: Channel state (`0x00` Off, `0x01` Auto, `0x02` On)
  - Byte 2: Currently active (e.g. turned on by timer)
- Last byte before END: Data checksum (sum of bytes 10 onwards)

**Channel Types:**

- `0x00`: Unused
- `0x01`: Filter
- `0x02`: Cleaning
- `0x03`: Heater Pump
- `0x04`: Booster
- `0x05`: Waterfall
- `0x06`: Fountain
- `0x07`: Spa Pump
- `0x08`: Solar
- `0x09`: Blower
- `0x0A`: Swimjet
- `0x0B`: Jets
- `0x0C`: Spa Jets
- `0x0D`: Overflow
- `0x0E`: Spillway
- `0x0F`: Audio
- `0x11`: Hot Seat
- `0x12`: Heater Power
- `0x13`: Custom Name
- `0xFB`: Secondary Heater
- `0xFC`: Dedicated temperature-controlled Solar
- `0xFD`: Flagged as heater power
- `0xFE`: Flagged as light channel

**Channel States:**

- `0x00`: Off
- `0x01`: Auto
- `0x02`: On
- `0x03`: On — Low Speed
- `0x04`: On — Medium Speed
- `0x05`: On — High Speed

States `0x03`–`0x05` are used by channels driving a multi-speed pump (e.g. a Filter channel paired with the `0x00A0` Viron XT Variable Speed Pump) in place of the plain `0x02` On; simple on/off channels only use `0x00`–`0x02`. When a multi-speed channel enters one of these states, the Touchscreen unicasts the matching speed preset to the pump via [CMD `0x18`](#0x18--pump-speed-command-) (`0x03`→Low, `0x04`→Med, `0x05`→High) within ~130 ms of the channel status broadcast.

---

### 0x0D — Active Channels Bitmask ✅

Reports which channels are currently active. Unicast from the Touchscreen (`0x0050`) to Internal Channels (`0x006F`).

**Pattern:** `02 00 50 00 6F 80 00 0D 0D 5B`

**Example:**

```
02 00 50 00 6F 80 00 0D 0D 5B 10 10 03
                              ^^
                              Bitmask: 0x10 = Channel 5 active
```

**Data Fields:**

- Byte 10: Channel bitmask
  - Bit 7: Channel 8
  - Bit 6: Channel 7
  - Bit 5: Channel 6
  - Bit 4: Channel 5
  - Bit 3: Channel 4
  - Bit 2: Channel 3
  - Bit 1: Channel 2
  - Bit 0: Channel 1
- Byte 11: Data checksum (equals byte 10, the only payload byte)

---

### 0x0F — Set Channel State ✅

Unicast to the Touchscreen (`0x0050`) setting a channel directly to a named state. In the wild, this is a Chlorinator device (`0x0084` or `0x0081`) asking for pump flow, or the Connect 10 (`0x0062`) when its Cleaning button is pressed (see [Connect 10 Cleaning button](#connect-810-cleaning-button-)). Our firmware uses its own device address (`0xAC1D` Pool Controller ESP32), regardless of what chlorinator (if any) has been seen on the bus.

Byte 10 selects the channel and byte 11 the state. It is not limited to the filter channel — it can drive the simple on/off Cleaning channel too. 

This sets the internal channel status of the Touchscreen (it broadcasts this via `0x0B`), and then the Touchscreen sends its normal commands to control the pump (via `0x18`).

It does **not** control every channel: lights and the blower ignore it entirely (see below). 

The Touchscreen does not check that the source address belongs to a chlorinator it has actually seen on the bus, or even that it belongs to a known chlorinator: it has been confirmed working as `0x0084` on a bus where no such device exists, as `0x0081` on a system where that device does exist, and as `0xAC1D`, the Pool Controller ESP32's own recognised device address (see [Device Addresses](#device-addresses)), on Touchscreen firmware 2.8.

**Pattern:** `02 00 84 00 50 80 00 0F 0E 73` 

**Data Fields:**

- Byte 10: Target circuit, **1-based** — `0x01` = channel 1 (Filter), `0x02` = channel 2 (Cleaning). Only pump-driven channels respond; see below
- Byte 11: Target state, using the [0x0B](#0x0b--channel-status-) Channel State code space:
  - `0x00` = Off
  - `0x01` = Auto
  - `0x02` = Manual / On (on a multi-speed channel the Touchscreen normalises this to `0x05` High Speed)
  - `0x03` = Low Speed
  - `0x04` = Medium Speed
  - `0x05` = High Speed
- Byte 12: Data checksum (sum of bytes 10–11)

**Notes:**

- Decoding is handled in `message_decoder.c` (`handle_set_channel_state`), dispatched on the CMD byte alone since any address may source it. Log-only: the Touchscreen applies the state and broadcasts it back via [0x0B](#0x0b--channel-status-), which is what updates state.
- Our firmware uses its own ID `0xAC1D` when sending this `0x0F` command - it does not track or impersonate a chlorinator address seen on the bus.
- **Byte 11 uses the same code space as the [0x0B](#0x0b--channel-status-) Channel States**, extended speeds included. The only message that sets a channel's state *persistently* — [0x10](#0x10--channel-toggle-command-) only cycles it, and [0x18](#0x18--pump-speed-command-) sets the pump's RPM directly but gets overwritten by the Touchscreen's next broadcast.

#### Direct channel-state control ✅

Here are some examples of setting a channel to a state:

| Injected                                    | Prior state (live) | Requested  | Resulting `0x0B` | Resulting `0x18` |
|---------------------------------------------|--------------------|------------|------------------|------------------|
| `02 00 81 00 50 80 00 0F 0E 70 01 05 06 03` | Low Speed          | Ch1 High   | High Speed       | High Speed       |
| `02 00 81 00 50 80 00 0F 0E 70 01 04 05 03` | High Speed         | Ch1 Medium | Medium Speed     | Medium Speed     |
| `02 00 81 00 50 80 00 0F 0E 70 01 00 01 03` | Medium Speed       | Ch1 Off    | Off              | Nothing sent     |
| `02 00 81 00 50 80 00 0F 0E 70 01 03 04 03` | Off                | Ch1 Low    | Low Speed        | Low Speed        |


Note that every request landed on exactly the state asked for, independent of where it started from. 

The Touchscreen's response sequence is the same one it emits for its own state changes:

```
+0 ms         0x0F injected
+150..170 ms  0x0D Active channels bitmask updated
+330..730 ms  0x0B Channel status carries the new state
+~450 ms      0x18 unicast to the pump with the matching speed preset (pump channels only)
```

This is the way to reach a specific pump speed without cycling — in particular it avoids the toggle ring's unavoidable transit through **Auto** (going up from Off) and through **High** (coming down from Medium), both of which start the pump.

**Byte 10 selects the target, but does not reach every channel.** Injecting byte 10 = `0x02` with state `0x02` (On) turned on **channel 2 (Cleaning)**:

```
02 00 84 00 50 80 00 0F 0E 73 02 02 04 03    channel 2 → On
+168 ms   0x0D Active channels 0x02  [------2-]
+337 ms   0x0B Ch2: Cleaning (2) = On (Active)
```

Both pump-driven channels sent from `0xAC1D`:

```
02 AC 1D 00 50 80 00 0F 0E B8 01 02 03 03    channel 1 → On
02 AC 1D 00 50 80 00 0F 0E B8 01 00 01 03    channel 1 → Off
02 AC 1D 00 50 80 00 0F 0E B8 01 01 02 03    channel 1 → Auto
02 AC 1D 00 50 80 00 0F 0E B8 02 02 04 03    channel 2 → On
02 AC 1D 00 50 80 00 0F 0E B8 02 00 02 03    channel 2 → Off
02 AC 1D 00 50 80 00 0F 0E B8 02 01 03 03    channel 2 → Auto
```

But the same frame shape aimed at other channels is **silently ignored** — accepted on the wire, parsed by the Touchscreen, and acted on not at all:

| Byte 10 | Channel | Type | Result |
|---------|---------|------|--------|
| `0x01` | 1 Filter Pump | Filter (`0x01`) | ✅ state set |
| `0x02` | 2 Cleaning | Cleaning (`0x02`) | ✅ state set |
| `0x03` | 3 pool light | Custom Name (`0x12`) | ❌ no effect |
| `0x06` | 6 Blower | Blower (`0x09`) | ❌ no effect |

The two that are tested to work are the install's two **pump-driven** circuits; the two that don't are a light and a blower. So byte 10 is a 1-based index into channels, but the Touchscreen only honours the command for channels whose type drives a pump. 

#### Connect 10 Cleaning button ✅

The Connect 10 has a dedicated Cleaning button, and pressing it sends `0x0F` to the Touchscreen rather than the [0x10](#0x10--channel-toggle-command-) toggle its channel buttons use. Each press alternates between two fixed requests:

```
02 00 62 00 50 80 00 0F 0E 51 02 02 04 03    1st press: channel 2 (Cleaning) → On

02 00 62 00 50 80 00 0F 0E 51 02 01 03 03    2nd press: channel 2 (Cleaning) → Auto
02 00 62 00 50 80 00 0F 0E 51 01 01 02 03      ~70 ms later: channel 1 (Filter) → Auto
```

- **Switching cleaning on names only the Cleaning channel.** With Filter already On, and again with Filter Off, the controller sent just `02 02`. When Filter was Off, the Touchscreen turned it on by itself in the same `0x0B` update that turned Cleaning on. Cleaning then reported Inactive for ~9 s before going Active.
- **Switching cleaning off always resets both channels to Auto**, whatever state Filter was in before cleaning started. A Filter set to On by hand before the button was pressed came back as Auto.
- Seen in two captures on the same install, where Cleaning is channel 2. Whether the controller sends a fixed channel 2, or looks up the install's Cleaning channel, is unknown.


---

### 0x10 — Channel Toggle Command ✅

Cycles a channel through its available states (Auto → On → Off, or On → Off depending on channel type). Sent by the Internet Gateway (`0x00F0`) for remote toggles, and broadcast by the Connect 10 controller (`0x0062`) when a channel button is pressed on the controller itself. The payload is identical from either source — a single channel-index byte.

**Patterns:**

- Gateway: `02 00 F0 FF FF 80 00 10 0D 8D`
- Connect 10 controller: `02 00 62 FF FF 80 00 10 0D FF`

**Examples (Gateway-sourced):**

| Channel                    | Index | Command                                   | States        |
| -------------------------- | ----- | ----------------------------------------- | ------------- |
| Filter (single speed pump) | 0x00  | `02 00 F0 FF FF 80 00 10 0D 8D 00 00 03`  | Auto, On, Off |
| Filter (multi speed pump)  | 0x00  | `02 00 F0 FF FF 80 00 10 0D 8D 00 00 03`  | Auto, Low, Med, High, Off |
| Cleaning                   | 0x01  | `02 00 F0 FF FF 80 00 10 0D 8D 01 01 03`  | Auto, On, Off |
| Pool Light                 | 0x02  | `02 00 F0 FF FF 80 00 10 0D 8D 02 02 03`  | Auto, On, Off |
| Spa Light                  | 0x03  | `02 00 F0 FF FF 80 00 10 0D 8D 03 03 03`  | Auto, On, Off |
| Jets                       | 0x04  | `02 00 F0 FF FF 80 00 10 0D 8D 04 04 03`  | On, Off       |
| Blower                     | 0x05  | `02 00 F0 FF FF 80 00 10 0D 8D 05 05 03`  | On, Off       |

**Examples (controller-sourced, channel buttons pressed on the Connect 10):**

Captured for indices `0x00`–`0x05` by pressing each channel button on the Connect 10 in turn, in both Pool and Spa mode. Every press was followed within ~150 ms by the Touchscreen's [0x0D](#0x0d--active-channels-bitmask-) and [0x0B](#0x0b--channel-status-) updates, the same as for a Gateway toggle.

| Channel   | Index | Command                                   |
| --------- | ----- | ----------------------------------------- |
| Channel 5 | 0x04  | `02 00 62 FF FF 80 00 10 0D FF 04 04 03`  |
| Channel 6 | 0x05  | `02 00 62 FF FF 80 00 10 0D FF 05 05 03`  |
| Channel 7 | 0x06  | `02 00 62 FF FF 80 00 10 0D FF 06 06 03`  |
| Channel 8 | 0x07  | `02 00 62 FF FF 80 00 10 0D FF 07 07 03`  |

**Data Fields:**

- Byte 10: Channel index (0-based)
- Byte 11: Data checksum (equals byte 10, the only payload byte)

**Channel Index Mapping:**

Index `N` is channel `N+1` (`0x00`–`0x07` = Channels 1–8). Channel functions are per-installation configuration; the names below are from the reference system:

- `0x00`: Channel 1 (Filter)
- `0x01`: Channel 2 (Cleaning)
- `0x02`: Channel 3 (Pool Light)
- `0x03`: Channel 4 (Spa Light)
- `0x04`: Channel 5 (Jets)
- `0x05`: Channel 6 (Blower)
- `0x06`: Channel 7
- `0x07`: Channel 8

**Behaviour:**

- Each send **cycles** the channel to its next state; it does not set a specific state
- Channels with Auto support cycle: Auto → On → Off → Auto → ...
- Channels without Auto cycle: On → Off → On → ...
- Multi-speed pump channels expand the single "On" step into three speeds, cycling
  **Off (`0x00`) → Auto (`0x01`) → Low (`0x03`) → Medium (`0x04`) → High (`0x05`) → Off** — see below
- The controller broadcasts the new channel state after processing the toggle

**Notes:**

- Sending this command always advances the state — there is no direct way to set a specific state.
- The controller will respond with an updated [Channel Status message (0x0B)](#0x0b--channel-status-).
- Channel index is 0-based and corresponds to the channel's position in the controller configuration.
- The controller-sourced broadcast informs other bus devices (Gateway, Touchscreen) of toggles made at the controller's physical buttons; it is followed by the usual [Channel Status (0x0B)](#0x0b--channel-status-) update.
- Decoded in code by `handle_channel_toggle_cmd` — dispatched on the CMD byte alone (source-agnostic), log-only, no `pool_state` update (state comes from the follow-up `0x0B`).
- Multi-speed pump channels report extended states `0x03`–`0x05` (On at Low/Med/High — see [Channel States](#0x0b--channel-status-)). Six consecutive toggles of a Filter channel driving a `0x00A0` Viron XT pump walked the full cycle and wrapped:

  | Toggle | New state | Channel Status (`0x0B`)                 | Follow-up `0x18` to pump |
  |--------|-----------|-----------------------------------------|--------------------------|
  | 1      | `0x00`    | Off (Inactive)                          | none sent                |
  | 2      | `0x01`    | Auto (Active/Inactive depends on timers)| depends on timers        |
  | 3      | `0x03`    | Low Speed (Active)                      | `0x00` Low               |
  | 4      | `0x04`    | Medium Speed (Active)                   | `0x01` Med               |
  | 5      | `0x05`    | High Speed (Active)                     | `0x02` High              |
  | 6      | `0x00`    | Off (Inactive)                          | none sent                |

- To reach a state **without** cycling use [0x0F](#0x0f--set-channel-state-), which names the target state directly.
- The Touchscreen does not check the source address: on Touchscreen firmware 2.8 it acts on this command sent from the Pool Controller ESP32's own address `0xAC1D` (`02 AC 1D FF FF 80 00 10 0D 66`). Our firmware sends it from `0xAC1D`.

---

### 0x11 — Pump Toggle Request ⚠️

Sent by the RolaChem (`0x0090`) to the Touchscreen when its Manual On / Off / Auto pump setting is changed on the RolaChem's own screen. The Touchscreen steps the Filter channel to its next state, as a [0x10 Channel Toggle](#0x10--channel-toggle-command-) for that channel would. Unlike `0x10` it is unicast to `0x0050`, not broadcast. No handler in `message_decoder.c`; it is logged as an unhandled CMD.

**Pattern:** `02 00 90 00 50 80 00 11 0D 80`

**Example:**

```
02 00 90 00 50 80 00 11 0D 80 01 01 03
                              ^^ Byte 10: 0x01 in every capture
                                 ^^ Data checksum (equals byte 10)
```

**Data Fields:**

- Byte 10: `0x01` in every captured request. Meaning unknown ⚠️ It could be a 1-based channel number (the Filter is channel 1 on the capturing install), which would differ from the 0-based index of `0x10`, or a fixed code.
- Byte 11: Data checksum (equals byte 10, the only payload byte)

**Observed (single-speed Filter on channel 1, see `test/samples/rolachem_controls.txt`):**

| Request at | Filter before → after | Touchscreen `0x0B` after |
|------------|-----------------------|--------------------------|
| 02:30:37.07 | Off → Auto | 190 ms |
| 02:34:42.28 | Auto → On  | 720 ms |
| 02:34:43.29 | On → Off   | 310 ms |
| 02:38:30.12 | Auto → On  | 330 ms |
| 02:38:31.14 | On → Off   | 400 ms |

**Notes:**

- Each request advances one step through the same Auto → On → Off cycle as `0x10`; it does not name a state. Two requests 1 s apart advanced two steps.
- The setting shown on the RolaChem matches the Filter's state: its screen read "Sanitising Pool Manually On" with the Filter On, and choosing Off and then Auto there sent one request each, taking the Filter On → Off → Auto.
- The Touchscreen answers with its usual [0x0D](#0x0d--active-channels-bitmask-) and [0x0B](#0x0b--channel-status-) updates. Nothing acknowledges the request itself.
- Untested: whether the Touchscreen acts on it from `0xAC1D`, what another byte 10 value does, and how it steps a multi-speed Filter.

---

### 0x12 — Device Status ⚠️

Status broadcast emitted by multiple devices, each sending its own alongside its [0x0A](#0x0a--firmware-version-) firmware version. The CMD byte is shared but the **payload layout differs per source**, so `0x12` is dispatched on the CMD byte and then routed by source address (`handle_device_status`) to a per-source handler. Each variant is documented separately below. A source not listed here is logged as unhandled.

**Source variants:**

| Source                          | LENGTH | Payload shape                            | Status | Handler                       |
|---------------------------------|--------|------------------------------------------|--------|-------------------------------|
| `0x0050` Touchscreen            | `0x0E` | 2 bytes — `{flags, 00}`; `01`/`05`/`09` observed in byte 10 | ⚠️     | `handle_touchscreen_status`   |
| `0x0062` Connect 10 Controller  | `0x0F` | 3 bytes — unknown + heater state/service mode + unknown | ⚠️     | `handle_heater`               |
| `0x0070` Genus Heater           | `0x10` | 4 bytes — `{00, status, 00, 00}`         | ⚠️     | `handle_genus_heater_status`  |
| `0x0071` Viron / `0x0072` HiNRG / `0x0074` ICI Gas Heater | `0x10` | 4 bytes — `{00, status, 00, 00}` | ✅     | `handle_gas_heater_status`    |
| `0x0081` VX 11S v3 Salt Chlorinator | `0x0D` | 1 byte — always `00` observed       | ⚠️     | `handle_vx11s_status`         |
| `0x0084` Viron / `0x0090` RolaChem Chlorinator | `0x0D` | 1 byte — status, meaning unknown | ⚠️     | `handle_chlor_status`         |
| `0x00F0` Internet Gateway       | `0x0F` | 3 bytes — `{major, minor, checksum}`     | ✅     | `handle_gateway_status`       |

---

#### Touchscreen (`0x0050`) ⚠️

The Touchscreen's own device status. Like the other devices in this family, it is sent alongside the device's [0x0A](#0x0a--firmware-version-) firmware version: ~120 ms after the Touchscreen's `0x0A`, at the head of its status sequence (`0x0A` → `0x12` → `0x05` → `0x06` → … → `0x0D` → `0x0B`), about every 60 s and in change bursts.

**Pattern:** `02 00 50 FF FF 80 00 12 0E F0`

**Example:**

```
02 00 50 FF FF 80 00 12 0E F0 05 00 05 03
                              ^^ Byte 10: flags
                                 ^^ Byte 11: always 0x00
                                    ^^ Data checksum
```

**Data Fields:**

- Byte 10: Bit 0 is always set. Bits 2–3 hold a value of 0–2 (3 never seen); bits 1 and 4–7 are always clear. Meaning unknown ⚠️
- Byte 11: Always `0x00` in observed samples
- Byte 12: Data checksum (sum of bytes 10–11)

**Values (byte 10):**

| Value  | Bits 3–2 | Where seen |
|--------|----------|------------|
| `0x01` | 0        | ninkasi and skymuster installs |
| `0x05` | 1        | Every capture from installs with a RolaChem (`0x0090`), including the round 8 reference install — constant whatever the channel, heater, mode or service-mode state |
| `0x09` | 2        | ninkasi and skymuster installs |

On ninkasi and skymuster the value moves between `0x01` and `0x09` with the Filter channel, but not consistently: ninkasi gave `0x09` only while the Filter was Auto (Active) and `0x01` while it ran at a manual Medium/High Speed, whereas skymuster gave `0x09` at High Speed (Active). The 0/1/2 value range would fit the Off/Auto/On convention, but what it reports is unconfirmed.

`handle_touchscreen_status` logs the value; anything outside the three observed values, or a non-zero byte 11, is recorded as an "undocumented" entry on the Unknown Messages page.

---

#### Connect 10 Controller (`0x0062`) ⚠️

Broadcast by the main controller (`0x0062`) reporting the inbuilt heater's on/off state and the controller's service mode.

**Pattern:** `02 00 62 FF FF 80 00 12 0F 03`

**Examples:**

```
02 00 62 FF FF 80 00 12 0F 03 00 01 08 09 03   Heater On
02 00 62 FF FF 80 00 12 0F 03 00 00 08 08 03   Heater Off
02 00 62 FF FF 80 00 12 0F 03 00 02 08 0A 03   Service Mode (heater off)
                              ^^ Unknown (0x00 or 0x04 observed)
                                 ^^ Status bitfield
                                    ^^ Unknown (0x00 or 0x08 observed)
```

**Data Fields:**

- Byte 10: Unknown — `0x00` on most installs; `0x04` on the skymuster install (HiNRG gas heater `0x0072`), including while that external heater was running with the heater bit in byte 11 still clear ⚠️
- Byte 11: Status bitfield:
  - Bit 0: Heater state (`0` = Off, `1` = On)
  - Bit 1: Service mode (`0` = Off, `1` = On)
  - Bit 2: Dedicated Solar output active, correlated with physical pump stop/start on a Connect 10 (2026-10-18 capture): payload `00 00 00` stopped, `00 04 00` running under Auto and On, then `00 00 00` stopped again.
  - Bits 3–7: Unknown
- Byte 12: Unknown (maybe bitmask or interlock?) — `0x08` or `0x00`. It differs between captures from the same install (the round 8 reference install shows `0x08` in some captures and `0x00` in others, such as round 8 `run_3`–`run_6`), and is always `0x00` on ninkasi ⚠️
- Byte 13: Data checksum (sum of bytes 10–12)

**Timing and the controller's mode buttons:**

- **Sent on change, otherwise about every 60 s.** Pressing Service on the Connect 10 produced a frame with bit 1 set in the same second.
- **Auto clears service mode.** Pressing Auto sent a frame with bit 1 cleared, then ~70 ms later the [0x2A](#0x2a--favourite-control-command-) All Auto (`0x81`) command to the Touchscreen.
- **Timeout mode reports as service mode.** Timeout is service mode with a time limit: the controller stays in service mode for 1 hour, then returns to Auto by itself. Pressing Timeout while already in service mode produced no frame from `0x0062`, and the next periodic frame still carried just bit 1 (`00 02 08`). Nothing in this frame tells Timeout apart from Service.

`handle_heater` monitors this frame for deviations from the observed values: byte 10 other than `0x00`/`0x04`, byte 11 with any bit above bit 2 set, or byte 12 other than `0x00`/`0x08` is recorded as an "undocumented" entry on the Unknown Messages page.

---

#### Genus Heater (`0x0070`) ⚠️

Status broadcast from the Active i25 Evo (Genus) heat pump. Same LENGTH and payload shape as the gas heaters below — byte 11 is the only varying byte, and the data checksum (byte 14) equals it — and bits 0 (Heater On) and 1 (Pressure / Flow) carry the same meaning. The upper status bits do **not** follow the gas-heater table: a heat pump has no gas valve or flame, and the observed values suggest bit 4 plays a different role here (see below).

**Pattern:** `02 00 70 FF FF 80 00 12 10 12`

**Examples:**

```
02 00 70 FF FF 80 00 12 10 12 00 00 00 00 00 03   Off, no water flow
02 00 70 FF FF 80 00 12 10 12 00 02 00 00 02 03   Off, water flow (pump running)
02 00 70 FF FF 80 00 12 10 12 00 03 00 00 03 03   On, setpoint reached
02 00 70 FF FF 80 00 12 10 12 00 07 00 00 07 03   On, starting up? (unconfirmed)
02 00 70 FF FF 80 00 12 10 12 00 13 00 00 13 03   On, heating? (unconfirmed)
                                 ^^ Status byte
```

**Data Fields:**

- Byte 10: Always `0x00` in all observed samples
- Byte 11: Status byte — see table below
- Bytes 12–13: Always `0x00` in all observed samples
- Byte 14: Data checksum (sum of bytes 10–13)

**Values (byte 11):**

| Value  | Bit 4 | Bit 2 | Bit 1 <br> Pressure / Flow | Bit 0 <br> Heater On | Meaning |
|--------|-------|-------|-------|-------|---------|
| `0x00` | 0     | 0     | 0     | 0     | Off, no water flow |
| `0x02` | 0     | 0     | 1     | 0     | Off, water flow (pump running) |
| `0x03` | 0     | 0     | 1     | 1     | Setpoint reached (on, not calling for heat) |
| `0x07` | 0     | 1     | 1     | 1     | Starting up? — bit 2 is Gas Valve on the gas heaters; its meaning for a heat pump is unconfirmed |
| `0x13` | 1     | 0     | 1     | 1     | Heating? — observed ~360 ms after the Gateway's [Heater Control](#heater-control-register-0xe6-slot-0x00-) On write, so bit 4 is believed to mean actively heating (compressor running), **not** the gas heaters' Locked Out; unconfirmed |

**Notes:**
- Bit 3 (Flame on the gas heaters) has never been observed set — consistent with a heat pump having no burner.
- `handle_genus_heater_status` accepts only the observed value set; any other status byte, or a non-zero byte 10/12/13, is recorded as an "undocumented" entry on the Unknown Messages page.
- Bit 0 updates Heater 1 state (the Gateway drives the Genus via register `0xE6`, Heater 1 On/Off).

---

#### Gas Heaters: Viron (`0x0071`), HiNRG (`0x0072`) & ICI (`0x0074`) ✅

**Patterns:**

- Viron Gas Heater (`0x0071`): `02 00 71 FF FF 80 00 12 10 13`
- HiNRG Gas Heater (`0x0072`): `02 00 72 FF FF 80 00 12 10 14`
- ICI Gas Heater (`0x0074`): `02 00 74 FF FF 80 00 12 10 16`

All three send the same four-byte payload; only the source address (and so the header checksum) differs. The examples below are from the ICI Gas Heater (`0x0074`).

**Examples:**

```
02 00 74 FF FF 80 00 12 10 16 00 00 00 00 00 03   Idle / off
02 00 74 FF FF 80 00 12 10 16 00 01 00 00 01 03   Heater On, no water flow yet
02 00 74 FF FF 80 00 12 10 16 00 03 00 00 03 03   At Setpoint (on but not heating)
02 00 74 FF FF 80 00 12 10 16 00 07 00 00 07 03   Igniting
02 00 74 FF FF 80 00 12 10 16 00 0F 00 00 0F 03   Heater Lit and Running
                                 ^^ Status byte
```

Viron Gas Heater (`0x0071`) example:

```
02 00 71 FF FF 80 00 12 10 13 00 0F 00 00 0F 03   Heater Lit and Running
```

**Data Fields:**

- Byte 10: Always `0x00` in all observed samples
- Byte 11: Status byte — see table below
- Byte 12: Always `0x00` in all observed samples
- Byte 13: Always `0x00` in all observed samples
- Byte 14: Data checksum (sum of bytes 10–13)

**Values (byte 11):**

| Value  | Bits 7–5 Diagnostics | Bit 4 <br> Locked Out | Bit 3 <br> Flame | Bit 2 <br> Gas Valve | Bit 1 <br> Pressure / Flow | Bit 0 <br> Heater On | Meaning |
|--------|---------|-------|-------|-------|-------|-------|---------|
| `0x00` | X       | 0     | 0     | 0     | 0     | 0     | System Idle (Heater Off, No Water Flow)|
| `0x01` | X       | 0     | 0     | 0     | 0     | 1     | Heater On / No Flow (temporary state if heater is turned on while pump is off)|
| `0x02` | X       | 0     | 0     | 0     | 1     | 0     | Heater Off / Water Flow (Normal state when heater is off and pump is running) |
| `0x03` | X       | 0     | 0     | 0     | 1     | 1     | Setpoint Reached |
| `0x07` | X       | 0     | 0     | 1     | 1     | 1     | Igniting |
| `0x0F` | X       | 0     | 1     | 1     | 1     | 1     | Heating |
| `0x12` | X       | 1     | 0     | 0     | 1     | 0     | Cooling Down (Heater Off, Pump Forced On)|
| `0x13` | X       | 1     | 0     | 0     | 1     | 1     | Locked Out (Heater On, Pump Forced On) |

**Notes:**

 - 'Heater On' is required for 'Gas Valve' to open.
 - 'Pressure / Flow' is required for 'Gas Valve' to open.
 - 'Gas Valve' is required for 'Flame'.
 - 'Pressure / Flow' is required for 'Locked Out'.
 - 'Locked Out' implies 'Gas Valve' is closed.

Diagnostic Bits
 - Bit 5: General Service Required
 - Bit 6: Ignition Service Required
 - Bit 7: Cooling Available (Heatpump installed?)
It is unclear whether the diagnostic bits can be set at the same time as the functional status bits.

Payload[1] is the only byte that varies; bytes 10, 12, and 13 are always `0x00`. The data checksum (byte 14) equals payload[1] since all other payload bytes are zero.

`handle_gas_heater_status` records an "undocumented" entry on the Unknown Messages page for a status value outside the table above, or a non-zero byte 10, 12 or 13.

---

#### VX 11S v3 Salt Chlorinator (`0x0081`) ⚠️

Broadcast by the VX 11S v3 on the same ~60-second cycle as its CMD `0x1D` chlorine output level message. The single payload byte is always `0x00` in all observed captures (normal operation), so the frame always ends `00 00 03`. Meaning unknown — may carry status or warning flags.

**Pattern:** `02 00 81 FF FF 80 00 12 0D 20`

**Example:**

```
02 00 81 FF FF 80 00 12 0D 20  00 00  03
                               ^^ ^^
                               byte 10: unknown (always 0x00 observed)
                               byte 11: data checksum (sum of byte 10 = 0x00)
```

**Data Fields:**

- Byte 10: Unknown — always `0x00` in observed captures; suspected status/warning flags (see [CMD 0x1D slot 0x00 notes](#0x1d--chlorinator-setpoint-️))
- Byte 11: Data checksum (equals byte 10, the only payload byte)

Handler: `handle_vx11s_status` — log-only, no state update (meaning unknown); a non-zero byte 10 is recorded as an "undocumented" entry on the Unknown Messages page.

---

#### Chlorinator (`0x0084` Viron / `0x0090` RolaChem) ⚠️

Carries a 1-byte status whose meaning is unknown. Both chlorinator address variants (mutually exclusive; see [Device Addresses](#device-addresses)) emit this with the same structure — the header checksum differs (`0x23` vs `0x2F`) purely because the source byte changes.

**Patterns:**

- Variant A (`0x0090` RolaChem): `02 00 90 FF FF 80 00 12 0D 2F`
- Variant B (`0x0084` Viron): `02 00 84 FF FF 80 00 12 0D 23`

**Examples:**

```
02 00 90 FF FF 80 00 12 0D 2F 01 01 03   RolaChem 0x0090, status = 0x01
02 00 84 FF FF 80 00 12 0D 23 02 02 03   Viron 0x0084, status = 0x02
```

**Data Fields:**

- Byte 10: Status value. Meaning unknown ⚠️
- Byte 11: Data checksum (equals byte 10, the only payload byte)

**Values:**

| Value  | Source   | Where seen |
|--------|----------|------------|
| `0x00` | RolaChem | From a setup change saved at the RolaChem's screen onwards (see `test/samples/rolachem_controls.txt`) |
| `0x01` | RolaChem | Every earlier capture. All RolaChem captures so far come from one install |
| `0x02` | Viron    | Every capture from the Viron install |
| `0x12` | Viron    | Four frames in one capture: `0x02` with bit 4 also set |

On the RolaChem the value moved from `0x01` to `0x00` in the burst headed by a [0x13 Chlorinator Change Notice](#0x13--chlorinator-change-notice-️), when a setup change was saved, and has stayed `0x00` since. It is **not** any of these, as the byte stayed `0x00` while each one changed:

- the RolaChem's Manual On / Off / Auto pump setting, which sends [0x11](#0x11--pump-toggle-request-️) instead
- the Filter channel's state
- Pool/Spa mode
- its alarm, pool and spa volume, G4, or rinse-after-timer settings
- whether [0x1F](#0x1f--chlorinator-reading-) readings are being sent
- acid dosing

`handle_chlor_status` logs the raw value (e.g. `Chlorinator status - 0x00`) and stores it, but the firmware shows it nowhere. A value above `0x02` is recorded on the Unknown Messages page.

---

#### Internet Gateway (`0x00F0`) ✅

Firmware version broadcast by the Internet Gateway on startup. One byte longer than the other variants because it carries an embedded data-level checksum in addition to the standard frame checksum.

**Pattern:** `02 00 F0 FF FF 80 00 12 0F 91`

**Example:**

```
02 00 F0 FF FF 80 00 12 0F 91 05 01 06 0C 03
                              ^^ Major version (5)
                                 ^^ Minor version (1)
                                    ^^ Embedded checksum (major + minor)
                                       → Version 5.1
```

**Data Fields:**

- Byte 10: Major version number
- Byte 11: Minor version number
- Byte 12: Data checksum (sum of bytes 10–11)

**Observed samples:**

| Sample (bytes 10–12) | Major | Minor | Data checksum     |
|----------------------|-------|-------|-------------------|
| `05 01 06`           | 5     | 1     | `0x06` (=5+1)     |
| `05 00 05`           | 5     | 0     | `0x05` (=5+0)     |

Carries redundant firmware-version information already announced by [0x0A](#0x0a--firmware-version-); firmware-version state population is left to that handler alone. Repeated about once a minute, like the Gateway's `0x0A` firmware-version announcement.

---

### 0x13 — Chlorinator Change Notice ⚠️

A [frame with no data](#frame-types) broadcast by a chlorinator. From the RolaChem (`0x0090`) it heads an off-cycle burst sent when a setup change is saved at the RolaChem's own screen, and the Touchscreen answers that burst. Also seen from the VX 11S v3 (`0x0081`) and Viron (`0x0084`), next to their [0x12](#0x12--device-status-️) status. No handler in `message_decoder.c`; it is logged as an unhandled CMD.

**Patterns:**

- RolaChem (`0x0090`): `02 00 90 FF FF 00 00 13 0B AE 03`
- VX 11S v3 Salt Chlorinator (`0x0081`): `02 00 81 FF FF 00 00 13 0B 9F 03`
- Viron Chlorinator (`0x0084`): `02 00 84 FF FF 00 00 13 0B A2 03`

**Example:**

```
02 00 90 FF FF 00 00 13 0B AE 03
               ^^ ^^ FRAME_TYPE 00 00 (frame with no data)
                        ^^ LENGTH (0x0B = 11 bytes)
                           ^^ Header checksum
                              ^^ END
```

**Data Fields:**

- None. LEN `0x0B` leaves no room for payload or data checksum, as with the no-data form of [0x15](#without-payload-).

**RolaChem burst** (the same every time, about 190 ms between frames):

| Order | Frame |
|-------|-------|
| 1 | `0x13` Chlorinator Change Notice |
| 2 | [0x12](#0x12--device-status-️) status |
| 3 | [0x0A](#0x0a--firmware-version-) firmware version (2.1) |
| 4 | [0x1D](#0x1d--chlorinator-setpoint-️) pH setpoint |
| 5 | [0x1D](#0x1d--chlorinator-setpoint-️) ORP setpoint |

**Notes:**

- One is sent per save, whatever changed. Seen after enabling the alarm, after changing the rinse-after timer, and after one save that changed pool volume, spa volume and G4 together, which sent a single `0x13`.
- Only one save has changed the [0x12](#0x12--device-status-️) status byte (`0x01` → `0x00`, in `test/samples/rolachem_controls.txt`). Which setting that was is unknown; the saves above left it unchanged.
- About 120 ms after the burst's last frame the Touchscreen broadcasts [0x14 Mode](#0x14--mode-spapool-) and [0x0B Channel Status](#0x0b--channel-status-), with no `0x0D` between them.
- This burst is the only place the RolaChem's `0x0A` has been seen. Its regular ~60 s cycle is `0x12` → `0x1D` ×2 → `0x1F` ×2, without `0x13` or `0x0A`.
- A setpoint change made at the screen does not raise a `0x13`: the new `0x1D` is sent on its own (see [0x1D](#0x1d--chlorinator-setpoint-️)).

---

### 0x14 — Mode (Spa/Pool) ✅

Reports the current operating mode — pool or spa. Broadcast by the Touchscreen (`0x0050`).

**Pattern:** `02 00 50 FF FF 80 00 14 0D F1`

**Examples:**

```
02 00 50 FF FF 80 00 14 0D F1 00 00 03   Spa mode
02 00 50 FF FF 80 00 14 0D F1 01 01 03   Pool mode
                              ^^
                              Mode: 0x00 = Spa, 0x01 = Pool
```

**Data Fields:**

- Byte 10: Mode (`0x00` = Spa, `0x01` = Pool)
- Byte 11: Data checksum (equals byte 10, the only payload byte)

**Notes:**

- The mode can be switched with the companion [0x15 Mode Toggle Command](#0x15--mode-toggle-command-spapool-)
- The Touchscreen also holds the mode in register `0x65`/slot `0x00`, with the same encoding, readable with [0x39](#0x39--register-read-request-) — see [Appendix A](#appendix-a-register-dispatch-table)
- **Drives the pool/spa valve actuators.** The Connect 10 (`0x0062`) sets the actuator pair on its inlet/outlet sockets from this broadcast, and re-applies it on every `0x14` it receives, not only when the mode changes. Shown by injection on the capturing install while in Spa mode: a spoofed `0x14` Pool, sent as `0x0050`, clicked a relay in the Connect 10 and started the valves towards the pool path. The Touchscreen's next regular `0x14` Spa, 34 s later, clicked it back and reversed them. No other frame was on the bus near either click. The Connect 10 does not check the source address: a `0x14` Spa sent from `0xAC1D` moved the valves the same way.
- **The valve position cannot be set independently of the mode.** The Touchscreen re-sends the real mode about every 60 s and the Connect 10 follows it, so the valves cannot be held in the other position from the bus. Spoofing `0x14` would also mislead every other device that reads the mode
- **Nothing reports where the actuators actually are.** The `0x14` says which way the Connect 10 is driving them. An actuator that stalls part-way is invisible on the bus. A full swing took 25–35 s on the capturing install, depending on each actuator's cam settings
- **The bus does not decide which flow path a mode selects.** The actuators are 24 V Jandy-type. The controller only chooses which of two conductors to energise, and the `ON1 / OFF / ON2` toggle on each actuator body sets which way the motor turns in response. Flipping the toggle is the standard way to re-sync an actuator that turns the wrong way relative to its partner

---

### 0x15 — Mode Toggle Command (Spa/Pool) ✅

Switches the operating mode to the other one, Pool to Spa or Spa to Pool. It names no target, so a sender must check the current mode ([0x14](#0x14--mode-spapool-)) first, and send nothing if it already matches. Our firmware does, and sends the form without payload from its own address `0xAC1D`. The command comes in two forms, told apart by LEN, which the Touchscreen (firmware 2.8) treats the same:

| Form | Seen from | LEN | FRAME_TYPE | Payload |
|------|-----------|-----|------------|---------|
| [Without payload](#without-payload-) | `0x0062` Connect 10, `0x0074` ICI Gas Heater, `0x0090` RolaChem, `0xAC1D` our firmware | `0x0B` | `00 00` | none |
| [With payload](#with-payload-) | Injection only, as `0x0050` and `0xAC1D` | `0x0D` | `80 00` | 1 byte, ignored |

**Notes:**

- The Touchscreen does not check the source address: it acts on both forms sent from `0xAC1D`
- The Touchscreen reacts with a fixed ~1 s burst that confirms the mode ([0x14](#0x14--mode-spapool-)), republishes channel and valve state, and re-sends the pump speed. The `0x14` is what moves the pool/spa valve actuators.
- On one install (Touchscreen firmware 2.8, set up by the installer), every mode switch set the Filter channel to High ([0x0B](#0x0b--channel-status-), then [0x18](#0x18--pump-speed-command-) to the pump), whatever it had been: six switches, in both directions, from Off, Auto, Low and Med. This may be a per-install setting, such as a speed stored in the Pool/Spa favourites, and needs confirming on another install.
- When the new mode needs the heater switched, the burst also carries the [0x1A](#0x1a--heater-toggle-command-)/[0x41](#0x41--heater-target-state-️) heater pair. On an install with the heater plumbed to the spa, that means a switch to Spa with the heater off, or a switch to Pool with it on. The sender of the `0x15` makes no difference.
- Alternative to switching mode via the Pool/Spa built-in favourites of [0x2A](#0x2a--favourite-control-command-): `0x2A` is unicast to the Touchscreen and names the mode, whereas this command is a broadcast toggle
- Handled by `handle_mode_toggle_cmd`, dispatched on the CMD byte alone. It logs both forms, the 1-byte form with its payload byte, without updating `pool_state`: the new mode comes from the `0x14` that follows.

#### Without payload ✅

Broadcast by the Connect 10 (`0x0062`) when its Pool/Spa button is pressed, by the RolaChem (`0x0090`) when Pool/Spa is switched at its own screen, and by the ICI Gas Heater (`0x0074`) to put the system in the mode it needs. Two switches at the RolaChem, 10 s apart, took the Touchscreen Pool → Spa → Pool (see `test/samples/rolachem_controls.txt`). Sent from `0xAC1D`, two toggles 10 s apart switched Pool → Spa → Pool (see `test/samples/heater_commands.txt`). It carries no payload, so it cannot name a mode: the same bytes switched Pool → Spa and Spa → Pool.

**Patterns:**

- Connect 10: `02 00 62 FF FF 00 00 15 0B 82`
- RolaChem: `02 00 90 FF FF 00 00 15 0B B0`
- ICI Gas Heater: `02 00 74 FF FF 00 00 15 0B 94`
- Our firmware: `02 AC 1D FF FF 00 00 15 0B E9`

**Example:**

```
02 00 62 FF FF 00 00 15 0B 82 03
               ^^^^^ FRAME_TYPE 00 00 (frame with no data), not the usual 80 00
                     ^^ CMD 0x15
                        ^^ LEN 0x0B — no data bytes
```

**Data Fields:**

- None. As with [0x1A](#0x1a--heater-toggle-command-), LEN `0x0B` leaves no room for payload or data checksum: the frame is header (bytes 0–8), header checksum (byte 9), END (byte 10).

**Notes:**

- The Touchscreen confirms the switch with a [0x14 Mode](#0x14--mode-spapool-) broadcast 120–190 ms later, followed by [0x27](#0x27--valve-state-broadcast-) about 600 ms after the toggle.
- One toggle that arrived just after a bus collision (a corrupted Gateway frame) was ignored; the mode only changed on the next press, 4 s later. Nothing acknowledges the toggle except the `0x14` that follows.
- On the capturing install, the pool/spa valves took 25–35 s to move after each toggle, with no [0x1A](#0x1a--heater-toggle-command-)/[0x41](#0x41--heater-target-state-️) frames on the bus. The Connect 10 drives those actuators from the [0x14](#0x14--mode-spapool-) mode broadcast.

#### With payload ✅

Not seen in normal bus traffic: known only from injection, first as the Touchscreen address (`0x0050`), later from `0xAC1D`. The Touchscreen ignores the byte and toggles the mode, just as with the form without payload.

This form was long taken to set the mode, because early tests always sent the other mode's value (in the `0x14` encoding, `0x00` = Spa, `0x01` = Pool), where a toggle and a set look the same. Sent from `0xAC1D`, a byte naming the mode already current switched to the other mode too, as did `0x02`, `0x7F` and `0xFF`, each sent twice in a row (see `test/samples/mode_toggle.txt`). What the byte was meant to carry, if anything, is unknown.

**Patterns:**

- As `0x0050`: `02 00 50 FF FF 80 00 15 0D F2`
- As `0xAC1D`: `02 AC 1D FF FF 80 00 15 0D 6B`

**Example:**

```
02 AC 1D FF FF 80 00 15 0D 6B 01 01 03
                              ^^ Payload, ignored by the Touchscreen
                                 ^^ Data checksum (equals the payload byte)
```

**Data Fields:**

- Byte 10: ignored by the Touchscreen, which switches to the other mode whatever it holds (`0x00`, `0x01`, `0x02`, `0x7F` and `0xFF` tested)
- Byte 11: Data checksum (equals byte 10, the only payload byte)

---

### 0x16 — Water Temperature Reading ✅

Current water temperature broadcast by the device that measures it. There are two variants of CMD `0x16` - heater and controller based. The payload **length** distinguishes the two layouts.

**Source variants:**

| Source                          | LENGTH | Payload                       | Status |
|---------------------------------|--------|-------------------------------|--------|
| `0x0062` Connect 10 Controller  | `0x0E` | 2 bytes — `{temp1, temp2}`    | ✅ |
| `0x0070` Genus Heater           | `0x0D` | 1 byte  — `{temp1}`           | ✅ |
| `0x0071` Viron Gas Heater       | `0x0D` | 1 byte  — `{temp1}`           | ✅ |
| `0x0072` HiNRG Gas Heater       | `0x0D` | 1 byte  — `{temp1}`           | ✅ |
| `0x0074` ICI Gas Heater         | `0x0D` | 1 byte  — `{temp1}`           | ✅ |

All variants are handled by the unified `handle_temp_reading()`, which selects the layout from `payload_len`. The Connect 10 also emits a second water-temperature variant under [0x31 — Water Temperature Reading (unclamped)](#0x31--water-temperature-reading-unclamped-) — same `{temp1, temp2}` field layout, routed through the same handler, but not published and with a different not-connected encoding (`>= 0x80` rather than `0x00`).

**Sensor not connected:** CMD `0x16` reports a sensor that is not connected as `0x00`, the same byte as a genuine 0°C. The handler keeps the latest [0x31](#0x31--water-temperature-reading-unclamped-) byte for each sensor and accepts a `0x16` zero as 0°C only when that sensor's `0x31` also read `0x00`. Until a `0x31` arrives, and for sources that never send one (the heaters), a `0x16` zero is treated as not connected. A byte `>= 0x80` (≥ 128°C) is also treated as not connected. A sensor that is not connected is logged as such, reported as not connected on the web status page, and published to MQTT as a null value (unknown in Home Assistant).

---

#### Connect 10 Controller (`0x0062`) ✅

**Pattern:** `02 00 62 FF FF 80 00 16 0E 06`

**Example:**

```
02 00 62 FF FF 80 00 16 0E 06 19 00 19 03
                              ^^ Current water temperature 1 (0x19 = 25°C)
                                 ^^ Current water temperature 2 in °C (0x00 in this sample)
```

**Data Fields:**

- Byte 10: Current water temperature 1 in °C
- Byte 11: Current water temperature 2 in °C — second sensor reading; often `0x00` in installations with only one sensor wired.
- Byte 12: Data checksum (sum of bytes 10–11)

The touchscreen mirrors this reading into register `0x30`/slot `0x01` (same 2-byte payload), which the Internet Gateway polls — see [Appendix A](#appendix-a-register-dispatch-table).

---

#### Genus Heater (`0x0070`) / Viron Gas Heater (`0x0071`) / HiNRG Gas Heater (`0x0072`) / ICI Gas Heater (`0x0074`) ✅

When an Active i25 Evo (Genus), Viron Gas Heater, HiNRG Gas Heater or ICI Gas Heater is fitted it broadcasts its own current water-temperature reading on the same CMD but with a shorter LENGTH (`0x0D`) and only one data byte.

**Patterns:**

- Genus Heater (`0x0070`): `02 00 70 FF FF 80 00 16 0D 13`
- Viron Gas Heater (`0x0071`): `02 00 71 FF FF 80 00 16 0D 14`
- HiNRG Gas Heater (`0x0072`): `02 00 72 FF FF 80 00 16 0D 15`
- ICI Gas Heater (`0x0074`): `02 00 74 FF FF 80 00 16 0D 17`

**Example:**

```
02 00 70 FF FF 80 00 16 0D 13 12 12 03
                              ^^ Current water temperature (0x12 = 18°C)
                                 ^^ Data checksum (equals byte 10 — only one data byte)
```

**Data Fields:**

- Byte 10: Current water temperature in °C
- Byte 11: Data checksum (equals byte 10, the only payload byte)

This is the Heater's own water-temperature reading; it is independent of the controller's reading and may differ if the two sensors are sited differently in the plumbing. The Genus Heater also returns it when the [Heater Water Temperature register](#appendix-a-register-dispatch-table) (`0x2C`/slot `0x01`) is read.

Handled by the unified `handle_temp_reading()` via the LEN `0x0D` path.

---

### 0x17 — Temperature Settings ✅

Setpoint broadcast. CMD `0x17` is shared across two sources with different payload layouts: the Touchscreen (`0x0050`) emits spa/pool setpoints in both °C and °F, while the heater devices (`0x0070`/`0x0071`/`0x0072`/`0x0074`) emit their spa/pool setpoints in °C only.

**Source variants:**

| Source                | LENGTH | Payload                                | Status | Handler                       |
|-----------------------|--------|----------------------------------------|--------|-------------------------------|
| `0x0050` Touchscreen  | `0x10` | 4 bytes — spa/pool setpoint °C + spa/pool setpoint °F    | ✅     | `handle_temp_setting`         |
| `0x0070` Genus Heater | `0x0E` | 2 bytes — Spa setpoint °C, Pool setpoint °C | ✅     | `handle_heater_temp_setting`      |
| `0x0071` Viron Gas Heater | `0x0E` | 2 bytes — Spa setpoint °C, Pool setpoint °C | ✅     | `handle_heater_temp_setting`      |
| `0x0072` HiNRG Heater | `0x0E` | 2 bytes — Spa setpoint °C, Pool setpoint °C | ✅     | `handle_heater_temp_setting`      |
| `0x0074` ICI Gas Heater | `0x0E` | 2 bytes — Spa setpoint °C, Pool setpoint °C | ✅     | `handle_heater_temp_setting`      |

The same setpoints are also broadcast individually via the register system — see the [Register-based variant](#register-based-temperature-setpoints-) below.

---

#### Touchscreen (`0x0050`) ✅

**Pattern:** `02 00 50 FF FF 80 00 17 10 F7`

**Example:**

```
02 00 50 FF FF 80 00 17 10 F7 25 1D 63 54 F9 03
                              ^^ Spa setpoint °C (0x25 = 37°C)
                                 ^^ Pool setpoint °C (0x1D = 29°C)
                                    ^^ Spa setpoint °F (0x63 = 99°F)
                                       ^^ Pool setpoint °F (0x54 = 84°F)
```

**Data Fields:**

- Byte 10: Spa setpoint temperature (°C)
- Byte 11: Pool setpoint temperature (°C)
- Byte 12: Spa setpoint temperature (°F)
- Byte 13: Pool setpoint temperature (°F)
- Byte 14: Data checksum (sum of bytes 10–13)

Temperature scale (Celsius vs Fahrenheit) is set by [0x26 Configuration](#0x26--configuration-️).

---

#### Genus Heater (`0x0070`) / Viron Gas Heater (`0x0071`) / HiNRG Gas Heater (`0x0072`) / ICI Gas Heater (`0x0074`) ✅

When an Active i25 Evo (Genus), Viron Gas Heater, HiNRG Gas Heater or ICI Gas Heater is fitted it broadcasts its own setpoints using the same CMD but a shorter LENGTH and a different payload — both heater setpoints in a single frame, °C only.

**Patterns:**

- Genus Heater (`0x0070`): `02 00 70 FF FF 80 00 17 0E 15`
- Viron Gas Heater (`0x0071`): `02 00 71 FF FF 80 00 17 0E 16`
- HiNRG Gas Heater (`0x0072`): `02 00 72 FF FF 80 00 17 0E 17`
- ICI Gas Heater (`0x0074`): `02 00 74 FF FF 80 00 17 0E 19`

**Example:**

```
02 00 70 FF FF 80 00 17 0E 15 18 1B 33 03
                              ^^ Spa setpoint °C (0x18 = 24°C)
                                 ^^ Pool setpoint °C (0x1B = 27°C)
                                    ^^ Data checksum (0x18 + 0x1B = 0x33)
```

**Data Fields:**

- Byte 10: Spa setpoint (°C)
- Byte 11: Pool setpoint (°C)
- Byte 12: Data checksum (sum of bytes 10–11)

Both setpoints are carried in a single broadcast; these heaters never send them separately. The actual current water temperature is reported separately via [0x16](#0x16--water-temperature-reading-) (Genus Heater variant).

**The frame does not name a heater slot**, and the sending device cannot be assumed to be Heater 1: on the two-heater install in [Appendix A](#appendix-a-register-dispatch-table) the Genus heat pump's values track the Heater 2 registers (`0xEA`/`0xEB`), not Heater 1's. The only association between a heater device and a slot observed so far is which register trio the device answers — see [Non-Touchscreen Responders](#non-touchscreen-responders-️). On a single-heater install the question does not arise, since Heater 1 is the only configured slot.

Of the two ways a setpoint reaches the bus, this is the only one sent unprompted on a schedule. The [register form](#register-based-temperature-setpoints-) below appears in reply to a [0x39](#0x39--register-read-request-) read request, after a register write, and in the Touchscreen's periodic register dump — so on a bus with no Internet Gateway issuing reads, and a Touchscreen that does not send CMD `0x17` itself, a setpoint changed at the Touchscreen or on the heater's own panel appears only in this broadcast. An ICI Gas Heater repeats it roughly every 60 s as part of a status burst: CMD `0x12` → `0x16` → `0x17` → `0x0A`, about 370 ms apart. Captured Genus frames follow its own CMD `0x16` and a Gateway setpoint change; whether the Genus also repeats them on a schedule has not been established.

A heater not plumbed to both circuits reports `0x0A` (10°C) for the unused circuit — the same unused-circuit default the registers carry (see the `0xEB` default note in [Appendix A](#appendix-a-register-dispatch-table)). 10°C is also the lowest setpoint the controller accepts, so in this frame a genuinely unused circuit and a real 10°C setpoint are indistinguishable.

---

#### Register-based Temperature Setpoints ✅

The controller also broadcasts pool and spa setpoints as individual register messages (one per message, Celsius only) using CMD `0x38` — see [0x38 Register Data](#0x38--register-data-️) and [Appendix A](#appendix-a-register-dispatch-table) for the full register dispatch system.

**Pattern:** `02 00 50 FF FF 80 00 38 0F 17`

**Examples:**

```
02 00 50 FF FF 80 00 38 0F 17 E7 00 1D 04 03   Pool setpoint = 29°C (register 0xE7)
02 00 50 FF FF 80 00 38 0F 17 E8 00 25 0D 03   Spa setpoint  = 37°C (register 0xE8)
                              ^^ Register ID
                                 ^^ Slot
                                    ^^ Temperature in °C
```

The Touchscreen is not always the source: on some installs the heater device answers for these registers instead — see [Non-Touchscreen Responders](#non-touchscreen-responders-️). The register ID identifies the heater slot either way (`0xE7`/`0xE8` = Heater 1, `0xEA`/`0xEB` = Heater 2), so these frames are the authoritative per-heater setpoint source regardless of who sends them — unlike the heater's own CMD `0x17` broadcast above, which carries both circuits in one frame with an unused-circuit default and no indication of which heater slot it belongs to (see [0x17](#0x17--temperature-settings-)).

---

### 0x18 — Pump Speed Command ✅

Inter-device unicast sent by the controller (Touchscreen `0x0050` or Viron Chlorinator `0x0084`) to the Viron XT Pump (`0x00A0`) to set the pump speed. The controller sends this periodically (approx. every 60 seconds) and whenever the speed needs to change (e.g., due to timers or manual mode changes).

It is only sent to control the pump when its channel is active/on - this command cannnot be used to turn a pump channel on or off. 

**Patterns:**

- Touchscreen: `02 00 50 00 A0 80 00 18 0D 97`
- Chlorinator: `02 00 84 00 A0 80 00 18 0D CB`

**Examples:**
```
02 00 50 00 A0 80 00 18 0D 97 02 02 03   Touchscreen sets Pump to High
                              ^^ Target Speed (0x02 = High)
```

**Data Fields:**

- Byte 10: Speed command value
- Byte 11: Data checksum (equals byte 10, the only payload byte)

**Values:**

| Value  | Meaning    |
|--------|------------|
| `0x00` | Low Speed  |
| `0x01` | Med Speed  |
| `0x02` | High Speed |

**Notes:**

- The Touchscreen sends this command to implement its timers
- The speed value mirrors the driving channel's extended state in the [Channel Status (0x0B)](#0x0b--channel-status-) broadcast: channel states `0x03`/`0x04`/`0x05` (On at Low/Med/High) map to speed `0x00`/`0x01`/`0x02`, with the `0x18` unicast following the channel broadcast within ~130 ms.
- The `0x0090` RolaChem chlorinator variant has not been observed using this command; the `0x18` traffic appears specific to the `0x0084` Viron / `0x00A0` Viron XT Pump two-module chlorinator topology.
- **Sets the pump's speed directly, but not the Touchscreen's state.** Injecting `0x18` works immediately on the pump, but then the Touchscreen overwrites it on its next cycle. Use [0x0F](#0x0f--set-channel-state-) to set the channel state the Touchscreen uses to send `0x18` *from*.

---

### 0x19 — Temperature Setpoint Command ✅

Command from the Internet Gateway (`0x00F0`) to set the pool or spa temperature setpoint. The temperature byte is repeated twice within the payload.

**Pattern:** `02 00 F0 FF FF 80 00 19 0F 98`

**Examples:**

```
02 00 F0 FF FF 80 00 19 0F 98 01 1E 1E 3D 03   Set Pool to 30°C
02 00 F0 FF FF 80 00 19 0F 98 02 25 25 4C 03   Set Spa  to 37°C
                              ^^ Target (0x01 = Pool, 0x02 = Spa)
                                 ^^ Temperature °C
                                    ^^ Temperature °C (repeated)
                                       ^^ Data checksum (sum of bytes 10–12)
```

**Data Fields:**

- Byte 10: Target (`0x01` = Pool, `0x02` = Spa)
- Byte 11: Temperature in °C
- Byte 12: Temperature in °C (repeated)
- Byte 13: Data checksum (sum of bytes 10–12)

**Notes:**

- The temperature value is repeated at bytes 11 and 12 — this is part of the message format, not two separate sends.
- The controller will respond with an updated [Temperature Settings message (0x17)](#0x17--temperature-settings-).
- The Touchscreen does not check the source address: on Touchscreen firmware 2.8 it acts on this command sent from the Pool Controller ESP32's own address `0xAC1D` (`02 AC 1D FF FF 80 00 19 0F 71`). Our firmware sends it from `0xAC1D`.

---

### 0x1A — Heater Toggle Command ✅

Zero-payload unicast from the Touchscreen (`0x0050`) to All Heaters (`0x007F`) that switches the heater to its other on/off state. The Touchscreen sends it when it switches the heater, including in a mode-change burst when the new mode needs it, followed ~120 ms later by a [0x41 Heater Target State](#0x41--heater-target-state-️). Handled in `message_decoder.c` (`handle_heater_toggle_cmd`) as a log-only message. The heater's own [0x12](#0x12--device-status-️) status reply is what reports the result.

**Pattern:** `02 00 50 00 7F 00 00 1A 0B F6`

**Example:**

```
02 00 50 00 7F 00 00 1A 0B F6 03
         ^^^^^ DST 0x007F All Heaters
               ^^^^^ FRAME_TYPE 00 00 (frame with no data), not the usual 80 00
                     ^^ CMD 0x1A
                        ^^ LEN 0x0B — no data bytes
```

**Data Fields:**

- None. LEN `0x0B` leaves no room for payload or data checksum: the frame is header (bytes 0–8), header checksum (byte 9), END (byte 10).

**Notes:**

- **Confirmed by injection** on an install with an ICI gas heater (`0x0074`), with the pump unplugged so the heater could switch on but not fire. Each `0x1A` sent on its own as `0x0050` flipped the heater, which reported the new state in its `0x12` status 0.4–0.5 s later. The heater's [Heater 1 State register](#heater-control-register-0xe6-slot-0x00-) (`0xE6`), which the heater answers itself, followed each toggle. See `test/samples/heater_toggle.txt`. A Genus heat pump (`0x0070`) on another install follows it too.
- **The Touchscreen only sends it when the heater needs to change.** On that install the heater is plumbed to the spa. A switch to Spa toggles it on if it is off, a switch to Pool toggles it off if it is on, and a switch that finds the heater already in the right state carries no `0x1A`/`0x41` at all. The Touchscreen tracks the heater's state from the heater's `0x12` broadcasts. When bus collisions swallowed every `0x12` after a `0x1A` had switched the heater on, the Touchscreen left Spa without toggling it off. A minute or two later, once a status had got through, it treated the heater as on: re-entering Spa sent no toggle, and leaving sent one.
- A toggle, not a set: the payload-less form matches the [0x15 Mode Toggle Command](#without-payload-) sent by the Connect 10's Pool/Spa button. Setting the heater to a named state goes through the [Heater Control register](#heater-control-register-0xe6-slot-0x00-) (`0x3A`, `0xE6`) instead, which the heater answers directly with no `0x1A` involved.
- Never sent during the idle broadcast cycle. No frame from `0x007F` has ever been seen: the heaters answer from their own addresses.

---

### 0x1B — Pump Button Activity ✅

Broadcast by the Viron XT Pump (`0x00A0`) when one of the three preset speed buttons is pressed on the physical pump panel.

**Pattern:** `02 00 A0 FF FF 80 00 1B 0D 48`

**Example:**

```
02 00 A0 FF FF 80 00 1B 0D 48 00 00 03   
                              ^^ Low button pressed
02 00 A0 FF FF 80 00 1B 0D 48 01 01 03   
                              ^^ Med button pressed
02 00 A0 FF FF 80 00 1B 0D 48 02 02 03   
                              ^^ HIGH button pressed
```

**Data Fields:**

- Byte 10: Button identifier
- Byte 11: Data checksum (equals byte 10, the only payload byte)

**Values:**

| Value  | Button |
|--------|--------|
| `0x00` | Low    |
| `0x01` | Med    |
| `0x02` | High   |

**Notes:**

- Only the preset speed buttons (LOW, MED, HIGH) trigger this message.
- Other buttons on the panel (Power ON/OFF, Menu, Enter, UP/DOWN arrows) do **not** trigger a `0x1B` broadcast.
- The controller's [0x18 Speed Command](#0x18--pump-speed-command-) will override manual button presses during its next scheduled broadcast (every 60s).
- Decoded in code by `handle_pump_buttons` — log-only, no `pool_state` update.

---

### 0x1C — Chlorinator Safety Backwash ⚠️

Broadcast by the VX 11S v3 Salt Chlorinator (`0x0081`) while a Safety Backwash run, started from its own panel, is in progress.

**Pattern:** `02 00 81 FF FF 80 00 1C 0D 2A`

**Example:**

```
02 00 81 FF FF 80 00 1C 0D 2A 01 01 03
                              ^^ Safety Backwash active
                                 ^^ Data checksum
```

**Data Fields:**

- Byte 10: `0x01` while a backwash run is in progress; `0x00` when it has ended (see below, not sent for every run)
- Byte 11: Data checksum (equals byte 10, the only payload byte)

**Sequence** (one capture, two backwash runs: a 2-minute backwash, then a 1-minute rinse):

```
+0 ms        0x0081 → 0x0050  0x0F  Set channel state - channel 1 -> On (0x02)
+90 ms       0x0081 → Bcast   0x1C  01
next cycle   0x0081 → Bcast   0x12  status 00          ┐ the chlorinator's normal
             0x0081 → Bcast   0x1C  01                 │ ~60 s cycle, with 0x1C
             0x0081 → Bcast   0x1D  output level       ┘ between 0x12 and 0x1D
...          (0x1C repeats on each cycle while the run lasts)
end of run   0x1C 00 in place of 0x1C 01, if the run ends on a cycle;
             otherwise nothing, and the next cycle has no 0x1C
```

**Notes:**

- The panel's Safety Backwash button runs the pump with the cell unpowered. The first press starts a 1-minute run; each further press adds 1 minute, up to 3 minutes in all, and a press after that turns the backwash off. On a bus with a Touchscreen, the chlorinator first asks for pump flow with [0x0F](#0x0f--set-channel-state-) (channel 1, `0x02` On). The Touchscreen then sets a multi-speed Filter channel to High, even if it was on Low before. The Filter channel stays on High when the run ends.
- `0x1C` is sent two ways:
  - **Once at the button press, as a start marker.** It goes out 90 ms after the chlorinator's `0x0F`: that is its usual spacing between consecutive frames. The Touchscreen's reaction and the pump's boot come after it, so `0x1C` is not a reply to either. In both runs it arrived away from the chlorinator's ~60 s cycle, with no `0x12` before it.
  - **In each ~60 s cycle while the run lasts.** The cycle runs on the chlorinator's own clock, not from the start of the run. It drifted from :22.44 to :21.79 past the minute over the capture, the same before, during and after both runs, and starting a run did not reset it.
- **Detecting a run:**
  - **Start:** a `0x1C` that comes within a fraction of a second after a `0x0F` (channel 1 → On) from `0x0081`, with no `0x12` before it. The Pool and Spa buttons send no `0x0F`, so the pair points to a backwash. A `0x1C` inside a cycle with no start seen (for example, after the listener has rebooted) means a run is in progress but its start time is unknown.
  - **End:** `0x1C 00` has been seen once, between `0x12` and `0x1D`, in a cycle that fell 120 s after the start of a 2-minute run. Runs that ended between cycles sent no frame at their end and no `0x00` afterwards. For those, a cycle where `0x12` is followed by `0x1D` with no `0x1C` between them means the run is over. That cycle can come up to ~60 s after the real end.
  - **Length:** the payload does not give it: the 2-minute and the 1-minute runs both sent `01`. Since each press adds a whole minute, a run can only end at its start + 1, 2 or 3 minutes, however far apart the presses were. Those times are 60 s apart, so exactly one of them falls between the last cycle with a `0x1C` and the first cycle without one. In the capture this gave 2 minutes (start 23:34:37; `0x1C` cycle at 23:36:22, none at 23:37:22) and 1 minute (start 23:36:54; `0x1C` cycle at 23:37:22, none at 23:38:22). That matches the presses, and the times the pump lost power (it is plugged into this chlorinator's outlet).
  - **Cancel:** cancelling from the panel sends nothing: no frame at the press and no `0x1C 00`, and the next cycle has no `0x1C`. Seen twice, once with four presses in quick succession and once about 90 s into a 2-minute run. Only the first press of a run sends the `0x0F` + `0x1C` pair; the presses that add a minute, or turn the run off, are silent.
  - A new `0x0F` + `0x1C` pair starts a new run, even if the previous run's last `0x1C` cycle has not yet been missed.
- Unconfirmed: whether a 3-minute run fits the length rule above, whether the `0x12` → `0x1C` → `0x1D` order holds every time (seen in 3 cycles), and whether `0x1C` is only a status broadcast or something the Touchscreen or the pump acts on.
- Decoded in code by `handle_vx11s_backwash`. Each `0x1C 01` turns the Safety Backwash state on (the Home Assistant binary sensor "Safety Backwash", and `backwash` in `/status`), and `0x1C 00` turns it off. `expire_backwash` also turns it off once no `0x1C` has arrived for `BACKWASH_TIMEOUT_MS` (150 s, so one garbled `0x1C` doesn't end it). The chlorinator's `0x12` status makes the state known, as off, so the entity exists before the first backwash. Any other value leaves the state unchanged and is recorded on the Unknown Messages page.

---

### 0x1D — Chlorinator Setpoint ⚠️

Setpoint broadcasts from chlorinator devices. The slot byte (byte 10) selects which value the message carries. Three sources are known; slots `0x01` and `0x02` come from the chemistry controllers while slot `0x00` comes from the VX 11S v3 Salt Chlorinator.

**Patterns:**

| Source | Pattern |
|--------|---------|
| `0x0090` RolaChem | `02 00 90 FF FF 80 00 1D 0F 3C` |
| `0x0084` Viron    | `02 00 84 FF FF 80 00 1D 0F 30` |
| `0x0081` VX 11S v3 | `02 00 81 FF FF 80 00 1D 0F 2D` |

**Slot variants:**

| Slot | Source | Meaning | Value units |
|------|--------|---------|-------------|
| `0x00` | `0x0081` | Chlorine output level | Integer 1–8 (byte 11); byte 12 = `0x00` |
| `0x01` | `0x0090`, `0x0084` | pH setpoint | pH × 10, little-endian (e.g. `4E 00` = 78 → 7.8) |
| `0x02` | `0x0090`, `0x0084` | ORP setpoint | mV, little-endian (e.g. `8A 02` = 0x028A = 650 mV) |

#### Chlorinator (`0x0084` Viron / `0x0090` RolaChem) ✅

pH and ORP setpoints, slots `0x01` and `0x02`.

**Examples:**

```
02 00 90 FF FF 80 00 1D 0F 3C 01 4E 00 4F 03   pH  setpoint = 7.8
02 00 90 FF FF 80 00 1D 0F 3C 02 8A 02 8E 03   ORP setpoint = 650 mV
                              ^^ Slot (0x01 = pH, 0x02 = ORP)
                                 ^^ ^^ Value (little-endian)
                                       ^^ Data checksum
```

**Data Fields:**

- Byte 10: Slot (`0x01` = pH, `0x02` = ORP)
- Bytes 11-12: Value (little-endian; pH × 10 or mV depending on slot)
- Byte 13: Data checksum (sum of bytes 10–12)

**Notes:**

- Sent in the ~60 s cycle, and also at once when a setpoint is changed at the RolaChem's screen: one frame for the changed slot only, outside the cycle and with no [0x13](#0x13--chlorinator-change-notice-️). pH 7.4 → 7.5 → 7.4 and ORP 670 → 675 → 670 mV each appeared within seconds of the edit (see `test/samples/rolachem_controls.txt`).
- A change requested over the bus with [0x1E](#0x1e--chlorinator-setpoint-request-) is not answered at once: the new value first appears in the next regular cycle.

---

#### VX 11S v3 Salt Chlorinator (`0x0081`) ⚠️

Chlorine output level, slot `0x00`.

**Examples:**

```
02 00 81 FF FF 80 00 1D 0F 2D 00 03 00 03 03   Chlorine output level = 3
02 00 81 FF FF 80 00 1D 0F 2D 00 02 00 02 03   Chlorine output level = 2
                              ^^ Slot (0x00 - Chlorine Output Level)
                                 ^^ Chlorine Output Level value
                                    ^^ Always 0x00
                                       ^^ Data checksum
```

**Data Fields:**

- Byte 10: `0x00` in all observed captures.
- Byte 11: Chlorine output level (integer 1–8; matches the 8 physical LEDs on the device)
- Byte 12: `0x00` in all observed captures (normal operation). This could potentially carry warning flags — the device has two warnings lights (LOW SALT, NO FLOW) that may be encoded here as bits. ⚠️ Unconfirmed: capture a message while a warning is active to verify. `handle_chlor_output_level` now records any non-zero byte 12 as an "undocumented" entry on the Unknown Messages page to catch exactly this case.
- Byte 13: Data checksum (sum of bytes 10–12)

**Notes:**

- Per the VX 11S v3 manual: "This 'chlorine output level' only applies to Pool Mode. When the Chlorinator is in Spa mode, the chlorine output will be at level 1."
- During a Pool→Spa transition the device continued broadcasting the displayed level value (e.g. `03`) unchanged — it seems to broadcast the configured level, not the effective output?
- The chlorine output level value is user-set via the physical buttons. Unsure if it is bus-controllable.
- The device has physical Pool mode, Spa mode, and Safety Backwash buttons with indicator LEDs:
  - **Pool mode** (On / Standby/Off) sends nothing on the bus. It switches the chlorinator's 3-pin pump socket, and AstralPool chlorinators cut power to the pump completely in Standby/Off, per the Viron XT pump manual. A Viron XT pump plugged into that socket stops sending [0x3B](#0x3b--pump-speed-telemetry-) and sends its [0x0A](#0x0a--firmware-version-) firmware version when power returns, as it boots.
  - **Spa mode** sends nothing on the bus either. On a bus with a Touchscreen, the chlorinator follows the Touchscreen's mode: a Spa press on the chlorinator reverts to Pool on its own, while a mode change made at the Touchscreen (or through the Gateway or this firmware) switches the chlorinator's Spa LED on. The VX 3 Series manual says the mode buttons send a message "to other Hurlcon equipment (if fitted)"; this has not been seen on a bus with a Touchscreen.
  - **Safety Backwash** sends a [0x0F](#0x0f--set-channel-state-) request for the Filter channel, then [0x1C](#0x1c--chlorinator-safety-backwash-️) for the length of the run.
- Neither the `0x12` status nor this message changed while the chlorinator's LOW SALT warning flickered, or when Pool mode was switched off.

---

### 0x1E — Chlorinator Setpoint Request ✅

Asks the chlorinator to change its pH or ORP setpoint. Broadcast by the Touchscreen (`0x0050`) when a chlorinator setpoint is changed on its screen, and accepted from `0xAC1D` as well. The payload has the same shape as [0x1D Setpoint](#0x1d--chlorinator-setpoint-️), which is the chlorinator's confirmation of the value it now holds.

**Pattern:** `02 00 50 FF FF 80 00 1E 0F FD` (Touchscreen), `02 AC 1D FF FF 80 00 1E 0F 76` (our firmware)

**Slot variants:**

| Slot | Meaning | Value units |
|------|---------|-------------|
| `0x01` | pH setpoint  | pH × 10, little-endian (e.g. `4A 00` = 74 → 7.4) |
| `0x02` | ORP setpoint | mV, little-endian (e.g. `9E 02` = 0x029E = 670 mV) |

**Examples:**

```
02 00 50 FF FF 80 00 1E 0F FD 01 4A 00 4B 03   Set pH  setpoint = 7.4
02 00 50 FF FF 80 00 1E 0F FD 02 A8 02 AC 03   Set ORP setpoint = 680 mV
02 AC 1D FF FF 80 00 1E 0F 76 01 4A 00 4B 03   Set pH  setpoint = 7.4 (from 0xAC1D)
                              ^^ Slot (0x01 = pH, 0x02 = ORP)
                                 ^^ ^^ Value (little-endian)
                                       ^^ Data checksum
```

**Data Fields:**

- Byte 10: Slot (`0x01` = pH, `0x02` = ORP)
- Bytes 11-12: Value (little-endian; pH × 10 or mV depending on slot)
- Byte 13: Data checksum (sum of bytes 10–12)

**Notes:**

- **One frame per tap.** The Touchscreen sends a request for every up/down press, not once when the change is finished: ORP 670 → 675 → 680 → 675 → 670 mV went out as four frames, two of them under a second apart.
- **Confirmed through the next `0x1D` cycle.** On the RolaChem (`0x0090`) a requested pH of 7.4 (from 7.5) appeared in the next regular `0x1D` about 45 s later, and a request back to 7.5 appeared 25 s after it was sent. There is no immediate `0x1D`, unlike a change made at the RolaChem's own screen. A request is not a confirmed setpoint, so the decoder only logs it (see `test/samples/chlorinator_setpoint_request.txt`).
- **Accepted from `0xAC1D`.** The same frame sent from our address set the RolaChem's pH setpoint to 7.4.
- **Range:**

  | | Touchscreen | Pool Controller (Home Assistant) | Typical pool target |
  |---|---|---|---|
  | pH  | 4.0–10.0, step 0.1 | 7.0–8.0, step 0.1 | 7.4–7.6 |
  | ORP | 200–900 mV, step 5 | 300–800 mV, step 5 | 650–750 mV without CYA; lower with CYA |

  The Touchscreen's limits are what it allows on its chlorinator setup screen. Our firmware keeps to a narrower band when sending `0x1E` from Home Assistant, so a mistyped or automated value can't set an extreme target remotely. A low pH setpoint means a lot of acid dosing. The right ORP target depends on the cyanuric acid (CYA, stabiliser) level: CYA holds chlorine in a form the ORP probe reads lower, so a stabilised pool can be adequately sanitised at a target as low as about 350 mV, while an unstabilised pool needs about 650 mV or more. What the chlorinator itself accepts outside the Touchscreen's limits has not been tested.
- Whether the Viron (`0x0084`) also reports the change through register frames has not been captured here.

---

### 0x1F — Chlorinator Reading ✅

Current pH or ORP reading from the RolaChem chlorinator's sensors (`0x0090`). The slot byte (byte 10) selects which value the message carries — same shape as [0x1D Setpoint](#0x1d--chlorinator-setpoint-️).

**Pattern:** `02 00 90 FF FF 80 00 1F 0F 3E`

**Slot variants:**

| Slot | Meaning      | Value units                                       |
|------|--------------|---------------------------------------------------|
| `0x01` | pH reading  | pH × 10, little-endian (e.g. `55 00` = 85 → 8.5)  |
| `0x02` | ORP reading | mV, little-endian (e.g. `0A 02` = 0x020A = 522 mV) |

**Examples:**

```
02 00 90 FF FF 80 00 1F 0F 3E 01 55 00 56 03   pH  reading = 8.5
02 00 90 FF FF 80 00 1F 0F 3E 02 0A 02 0E 03   ORP reading = 522 mV
                              ^^ Slot (0x01 = pH, 0x02 = ORP)
                                 ^^ ^^ Value (little-endian)
                                       ^^ Data checksum
```

**Data Fields:**

- Byte 10: Slot (`0x01` = pH, `0x02` = ORP)
- Bytes 11-12: Value (little-endian; pH × 10 or mV depending on slot)
- Byte 13: Data checksum (sum of bytes 10–12)

**Notes:**

- **Not sent from entering setup until the pre-purge that follows has finished.** On the RolaChem the readings stopped when its setup menu was entered, and came back only once its screen had moved on from pre-purge to measuring pH and ORP, about 19 minutes later in one capture. They stayed stopped with the Filter running. Status and setpoints carried on throughout. A missing reading can therefore mean the RolaChem is in setup or purging, not only that it has gone quiet.
- **Also sent as soon as a measurement finishes**, as a pH/ORP pair on its own between status cycles, besides the pair in each ~60 s status group.

---

### 0x25 — Valve Sync ✅

Unicast from the Touchscreen (`0x0050`) to Internal Channels (`0x006F`) carrying the overall valve-active bitmask. Emitted as part of the Touchscreen's status cycle, but only once a valve zone is configured. The valve counterpart of [0x0D Active Channels Bitmask](#0x0d--active-channels-bitmask-), just as `0x27` is of [0x0B Channel Status](#0x0b--channel-status-). Handled by `handle_valve_sync` (log-only).

**Pattern:** `02 00 50 00 6F 80 00 25 0D 73`

**Examples:**

```
02 00 50 00 6F 80 00 25 0D 73 00 00 03   No valves active
02 00 50 00 6F 80 00 25 0D 73 01 01 03   Valve 1 active
                              ^^ Active bitmask
                                 ^^ Data checksum (equals byte 10)
```

**Data Fields:**

- Byte 10: Valve-active bitmask — bit 0 = valve 1, bit 1 = valve 2 (`0x00` = none active)
- Byte 11: Data checksum (equals byte 10, the only payload byte)

**Values:**

| Value  | Meaning              |
|--------|----------------------|
| `0x00` | No valves active     |
| `0x01` | Valve 1 active only  |
| `0x02` | Valve 2 active only  |
| `0x03` | Both valves active   |

**Notes:**

- Unlike most touchscreen messages, this is addressed specifically to Internal Channels (`0x006F`), not broadcast.
- Mirrors the OR of all `active` flags in [0x27 Valve State Broadcast](#0x27--valve-state-broadcast-), encoded as a bitmask.
- Sent only while at least one valve zone is configured. An install with no zones never emits it; on the zagnuts install the first `0x25` appeared in the same cycle as the first two-slot `0x27`, right after a valve was configured.
- Part of the Touchscreen's status cycle, ~130 ms before the `0x27` that follows it — see [0x27](#0x27--valve-state-broadcast-) for the full sequence.
- May lag real-time valve state: a valve switched On at the Touchscreen produced an immediate `0x27`, while the `0x25` with bit 0 set only arrived with the next cycle, 3.7 s later.

---

### 0x26 — Configuration ⚠️

Broadcast from the Touchscreen (`0x0050`) carrying system configuration including temperature scale, heater type, and current heater on/off state.

**Pattern:** `02 00 50 FF FF 80 00 26 0E 04`

**Example (Celsius):**

```
02 00 50 FF FF 80 00 26 0E 04 01 06 07 03
                              ^^ 0x01 - Celsius
                                 ^^ Unknown
```

**Example (Fahrenheit):**

```
02 00 50 FF FF 80 00 26 0E 04 11 06 17 03
                              ^^ 0x11 - Fahrenheit
                                 ^^ Unknown
```

**Data Fields:**

- Byte 10: Configuration bitmask
  - Bit 7:
  - Bit 6:
  - Bit 5:
  - Bit 4: `0` = Celsius, `1` = Fahrenheit
  - Bit 3: `0` = heater Off, `1` = heater currently On (live state, not a config flag)
  - Bit 2: `0` = 1° temperature step, `1` = 2° temperature step
  - Bit 1: `0` = heat, `1` = cooler-only
  - Bit 0: Unknown — always `1` in observed samples
- Byte 11: Unknown (consistently `0x06`)
- Byte 12: Data checksum (sum of bytes 10–11)

**Values (byte 10):**

| Value  | Binary       | Meaning                                                   |
|--------|--------------|-----------------------------------------------------------|
| `0x01` | `0000 0001`  | Celsius, heat, heater Off, 1° step                        |
| `0x03` | `0000 0011`  | Celsius, **cooler-only**, heater Off, 1° step             |
| `0x05` | `0000 0101`  | Celsius, heat, heater Off, **2° step**                    |
| `0x09` | `0000 1001`  | Celsius, heat, **heater On**, 1° step                     |
| `0x11` | `0001 0001`  | Fahrenheit, heat, heater Off, 1° step                     |

---

### 0x27 — Valve State Broadcast ✅

Broadcast by the Touchscreen (`0x0050`) to report the configured and active state of all valve zones.

The payload is a slot count followed by one 3-byte entry (configured flag, state, active flag) per slot, so the frame length follows the count: `1 + 3×N` data bytes. Only two counts have been seen:

| Slot count | LENGTH | Header                          | When                                   |
|------------|--------|---------------------------------|----------------------------------------|
| `0x00`     | `0x0D` | `02 00 50 FF FF 80 00 27 0D 04` | No valve zone configured               |
| `0x02`     | `0x13` | `02 00 50 FF FF 80 00 27 13 0A` | At least one valve zone configured     |

The count does not track the number of *configured* valves. Configuring a single valve takes it straight from `0x00` to `0x02`, with the unused slot sent as `00 00 00`; configuring the second valve later only fills that slot in. Confirmed live on two installs (round 8 and zagnuts), each captured while its first valve zone was configured. Each valve's configured flag and state can also be read as registers: [Valve Configured](#appendix-a-register-dispatch-table) (`0x26`–`0x2D`, slot `0x02`) and [Valve State](#appendix-a-register-dispatch-table) (`0xE0`–`0xE7`, slot `0x02`).

**When it is sent:**

- **Status cycle, valves configured:** once a valve zone exists, `0x27` is part of the Touchscreen's status cycle, which runs about every 60 s and also a few seconds after a setting changes. It lands ~130 ms after [0x25 Valve Sync](#0x25--valve-sync-):
  ```
  0x05 → 0x06 → 0x06 → 0x14 → 0x25 → 0x27 → 0x26
  ```
  With no zones configured, the same cycle goes straight from `0x14` to `0x26`, with no `0x25` or `0x27`.
- **Valve change at the Touchscreen:** sent immediately, ahead of the next cycle.
- **[0x28 Valve Control Command](#0x28--valve-control-command-) from the Gateway:** answered ~130 ms later.
- **Pool/Spa mode change:** appears exactly once, ~670–680 ms after the `0x15`, so the Touchscreen republishes valve state as a deliberate step of a mode change. When the mode change also switches the heater, it lands just before the [0x1A](#0x1a--heater-toggle-command-)/[0x41](#0x41--heater-target-state-️) pair. On an install with no zones this is the only time `0x27` is seen, in its zero-slot form.

**Example (No valve zones configured):**

```
02 00 50 FF FF 80 00 27 0D 04 00 00 03
                              ^^ Slot count (0x00 = no slots follow)
                                 ^^ Data checksum
```

**Example (Only Valve 1 configured, Off):**

```
02 00 50 FF FF 80 00 27 13 0A 02 01 00 00 00 00 00 03 03
                              ^^ Slot count (0x02)
                                 ^^^^^^^^ Valve 1: configured, Off, Inactive
                                          ^^^^^^^^ Valve 2: not configured
```

**Example (Both valves configured, both Off):**

```
02 00 50 FF FF 80 00 27 13 0A 02 01 00 00 01 00 00 04 03
                              ^^ Slot count (0x02 = 2 slots)
                                 ^^ Valve 1 configured (0x01 = yes)
                                    ^^ Valve 1 state (0x00 = Off)
                                       ^^ Valve 1 active (0x00 = Inactive)
                                          ^^ Valve 2 configured (0x01 = yes)
                                             ^^ Valve 2 state (0x00 = Off)
                                                ^^ Valve 2 active (0x00 = Inactive)
```

**Example (Valve 1 On and active):**

```
02 00 50 FF FF 80 00 27 13 0A 02 01 02 01 01 00 00 07 03
                                    ^^ Valve 1 state: 0x02 = On
                                       ^^ Valve 1 active: 0x01 = Active
```

**Example (Valve 2 On and active):**

```
02 00 50 FF FF 80 00 27 13 0A 02 01 00 00 01 02 01 07 03
                                          ^^ Valve 2 state: 0x02 = On
                                             ^^ Valve 2 active: 0x01 = Active
```

**Data Fields:**

- Byte 10: Valve slot count (`0x00` = no zones configured, nothing follows; `0x02` = 2 slots)
- Bytes 11–13: Valve 1 entry:
  - Byte 11: Configured (`0x00` = not present, `0x01` = configured)
  - Byte 12: State (`0x00` = Off, `0x01` = Auto, `0x02` = On)
  - Byte 13: Active (`0x00` = Inactive, `0x01` = Active)
- Bytes 14–16: Valve 2 entry (same layout as bytes 11–13)
- Last byte before END: Data checksum (sum of bytes 10 onwards)

**Values (state byte):**

- `0x00`: Off
- `0x01`: Auto (only for valves configured with Auto mode)
- `0x02`: On

**Notes:**

- The valve counterpart of [0x0B Channel Status](#0x0b--channel-status-): the same count + `{kind, state, active}` entry layout and state codes, with unused slots sent as `00 00 00`. Unlike `0x0B`, which always carries every channel slot, `0x27` drops to zero slots while no valve zone exists
- These are the user-configurable **valve zones**. The combo valve actuators that swing on a mode change are a separate subsystem, driven by the Connect 10 from the [0x14](#0x14--mode-spapool-) mode, and are not reported here — an install can be actuating them while `0x27` reports zero slots
- Valves not yet configured appear as `00 00 00` in their slot
- Whether a valve supports Auto mode depends on its configuration; in the observed capture valve 1 was configured without Auto, valve 2 was configured with Auto
- Valve labels are stored via the register system (`0xD0`–`0xD7`, Slot `0x02`; only `0xD0`/`0xD1` ever hold a label); see [Appendix A](#appendix-a-register-dispatch-table)
- State transitions correlate exactly with [0x25 Valve Sync](#0x25--valve-sync-)
- In every capture so far, Active is set exactly when State is On. Auto has only been seen with Active clear, so whether Active tracks a running Auto schedule is untested ⚠️
- Not yet captured: configuring only Valve 2 (expected `02 00 00 00 01 …`), or removing every zone (expected to fall back to zero slots and stop `0x25`) ⚠️

---

### 0x28 — Valve Control Command ✅

Sent by the Internet Gateway (`0x00F0`) to set a valve to a specific state directly. Unlike the [Channel Toggle Command (0x10)](#0x10--channel-toggle-command-) which cycles through states, this sets the target state explicitly. No handler in `message_decoder.c` — documented only.

**Pattern:** `02 00 F0 FF FF 80 00 28 0E A6`

**Examples:**

| Command      | Full message                                |
|--------------|---------------------------------------------|
| Valve 1 Off  | `02 00 F0 FF FF 80 00 28 0E A6 00 00 00 03` |
| Valve 1 Auto | `02 00 F0 FF FF 80 00 28 0E A6 00 01 01 03` |
| Valve 1 On   | `02 00 F0 FF FF 80 00 28 0E A6 00 02 02 03` |
| Valve 2 Off  | `02 00 F0 FF FF 80 00 28 0E A6 01 00 01 03` |
| Valve 2 Auto | `02 00 F0 FF FF 80 00 28 0E A6 01 01 02 03` |
| Valve 2 On   | `02 00 F0 FF FF 80 00 28 0E A6 01 02 03 03` |

**Data Fields:**

- Byte 10: Valve index, 0-based (`0x00`=Valve 1, `0x01`=Valve 2)
- Byte 11: Target state (`0x00`=Off, `0x01`=Auto, `0x02`=On)
- Byte 12: Data checksum (sum of bytes 10–11)

**Notes:**

- Whether Auto is accepted by the controller depends on the valve's configuration
- The controller responds immediately with an updated Valve State Broadcast ([0x27](#0x27--valve-state-broadcast-))
- The Touchscreen does not check the source address: on Touchscreen firmware 2.8 it acts on this command sent from the Pool Controller ESP32's own address `0xAC1D` (`02 AC 1D FF FF 80 00 28 0E 7F`). Our firmware sends it from `0xAC1D`.

---

### 0x29 — Valve Button ⚠️

Broadcast by the Connect 10 (`0x0062`) when one of its Valve buttons is pressed. It is the valve counterpart of the [0x10 Channel Toggle](#0x10--channel-toggle-command-) the controller sends for its channel buttons: one byte naming which valve.

**Pattern:** `02 00 62 FF FF 80 00 29 0D 18`

**Examples:**

```
02 00 62 FF FF 80 00 29 0D 18 00 00 03   Valve 1 button
02 00 62 FF FF 80 00 29 0D 18 01 01 03   Valve 2 button
                              ^^ Valve index (0-based)
                                 ^^ Data checksum (equals the valve index)
```

**Data Fields:**

- Byte 10: Valve index, 0-based (`0x00` = Valve 1, `0x01` = Valve 2) — same indexing as [0x28](#0x28--valve-control-command-)
- Byte 11: Data checksum (equals byte 10, the only payload byte)

**Notes:**

- The Touchscreen answers every press within ~200 ms with a [0x27 Valve State Broadcast](#0x27--valve-state-broadcast-).
- Captured only on an install with no valve zones configured on the Touchscreen, so every answer was a zero-slot `0x27` and the press changed nothing. Valve 1 is confirmed by a single recorded press. Valve 2 is inferred from an earlier capture that also had `0x01` presses.
- **Unknown:** what the press does when a valve zone is configured. By analogy with `0x10` it probably cycles the valve's state, which would show as a changed `0x27` slot entry.
- Handled by `handle_valve_button`, dispatched on the CMD byte alone. Log-only: valve state comes from the `0x27` that follows.

---

### 0x2A — Favourite Control Command ✅

Command sent to the Touchscreen (`0x0050`) to activate a favourite — the Pool and Spa built-ins, a stored user Favourite preset, All Off, or All Auto. A single data byte encodes the favourite value. Sent by the Internet Gateway (`0x00F0`) for remote activations, and by the Connect 10 Controller (`0x0062`) for activations made at the controller itself.

**Pattern:** `02 00 F0 00 50 80 00 2A 0D F9` (Gateway) or `02 00 62 00 50 80 00 2A 0D 6B` (Controller)

**Examples:**

```
02 00 F0 00 50 80 00 2A 0D F9 00 00 03   Pool mode (all extras off)
02 00 F0 00 50 80 00 2A 0D F9 01 01 03   Spa mode
02 00 F0 00 50 80 00 2A 0D F9 02 02 03   Activate Favourite 1
02 00 F0 00 50 80 00 2A 0D F9 80 80 03   All Off mode
02 00 F0 00 50 80 00 2A 0D F9 81 81 03   All Auto mode
02 00 F0 00 50 80 00 2A 0D F9 FF FF 03   None
                              ^^ Favourite byte
                                 ^^ Data checksum (equals the favourite byte)

02 00 62 00 50 80 00 2A 0D 6B 81 81 03   All Auto mode, Auto button on the controller
```

The Connect 10's Auto button sends All Auto (`0x81`). When the controller is in service mode, it first broadcasts a [0x12](#0x12--device-status-️) with the service bit cleared, then sends this command ~70 ms later.

**Data Fields:**

- Bytes 1-2: Source — Internet Gateway (`0x00F0`) or Connect 10 Controller (`0x0062`)
- Bytes 3-4: `00 50` — Destination (Touchscreen = `0x0050`) — **not broadcast**
- Byte 10: Favourite value (see table below)
- Byte 11: Data checksum (equals byte 10, the only payload byte)

**Values:**

| Value  | Meaning       | Label register (slot `0x03`) | Enable register (slot `0x03`) |
|--------|---------------|------------------------------|-------------------------------|
| `0x00` | Pool mode     | `0x31` — always `"Pool"`     | `0x21` — `0x01` with separate pool/spa modes on, `0x00` with them off |
| `0x01` | Spa mode      | `0x32` — always `"Spa"`      | `0x22` — `0x01` with separate pool/spa modes on, `0x00` with them off |
| `0x02` | Favourite 1   | `0x33` — user-defined label  | `0x23` — `0x01`=enabled, `0x00`=disabled |
| `0x03` | Favourite 2   | `0x34` — user-defined label  | `0x24` — `0x01`=enabled, `0x00`=disabled |
| `0x04` | Favourite 3   | `0x35` — user-defined label  | `0x25` — `0x01`=enabled, `0x00`=disabled |
| `0x05` | Favourite 4   | `0x36` — user-defined label  | `0x26` — `0x01`=enabled, `0x00`=disabled |
| `0x06` | Favourite 5   | `0x37` — user-defined label  | `0x27` — `0x01`=enabled, `0x00`=disabled |
| `0x07` | Favourite 6   | `0x38` — user-defined label  | `0x28` — `0x01`=enabled, `0x00`=disabled |
| `0x80` | All Off mode  | — (no label register)        | — (always available)          |
| `0x81` | All Auto mode | — (no label register)        | — (always available)          |
| `0xFF` | None          | — (no label register)        | — (always available)          |

**Notes:**

- **Destination is Touchscreen (`0x0050`), not broadcast** — addressed specifically to the touchscreen, which holds the stored Favourite presets and applies them
- **Command values are inverted from status values** — in status messages ([0x14 Mode](#0x14--mode-spapool-)), Spa=`0x00` and Pool=`0x01`; in this command, Pool=`0x00` and Spa=`0x01`.
- The Touchscreen acknowledges each activation with an immediate [0x05 Touchscreen Activation Ack](#0x05--touchscreen-activation-ack-️) (value `0x01`) followed by the relevant mode, active-channel, and channel-status broadcasts
- Up to 6 user Favourites are supported (`0x02`–`0x07`). The labels for all 8 slots (including the Pool and Spa built-ins) are stored in registers `0x31`–`0x38` (slot `0x03`), readable via the register protocol ([0x38](#0x38--register-data-️))
- Each slot's enabled/disabled state is stored in registers `0x21`–`0x28` (slot `0x03`), with `0x01` = enabled and `0x00` = disabled. Pool (`0x21`) and Spa (`0x22`) follow the "Use separate pool and spa modes" setting ([`0x64`](#appendix-a-register-dispatch-table)): `0x01` with it on, `0x00` with it off. All Off (`0x80`) and All Auto (`0x81`) have no corresponding enable registers and are always available
- The Touchscreen does not check the source address: on Touchscreen firmware 2.8 it acts on this command sent from the Pool Controller ESP32's own address `0xAC1D` (`02 AC 1D 00 50 80 00 2A 0D D2`). Our firmware sends it from `0xAC1D`.
- There is no known "deactivate favourite" command: value `0xFF` (the "none active" sentinel used by the [Active Favourite register `0x20`](#appendix-a-register-dispatch-table)) was tested here and is ignored by the controller

---

### 0x2B — Unknown ⚠️

Unicast message sent by the Connect 10 Controller (`0x0062`) directly to the Touchscreen (`0x0050`). Purpose is unknown.

**Pattern:** `02 00 62 00 50 80 00 2B 0E 6D`

**Example:**

```
02 00 62 00 50 80 00 2B 0E 6D 02 00 02 03
                              ^^ ^^ Unknown payload bytes
```

**Data Fields:**

- Byte 10: `0x02` — meaning unknown
- Byte 11: `0x00` — meaning unknown
- Byte 12: Data checksum (sum of bytes 10–11)

**Notes:**

- Payload `02 00` is the only value observed across all captures.
- Sent approximately every 60 seconds.
- Decoded in code by `handle_controller_heartbeat` — log-only for the expected `02 00`, but any deviation is recorded as an "undocumented" entry on the Unknown Messages page. As one of only two message types the controller sends directly to the touchscreen (the other being [0x2A](#0x2a--favourite-control-command-)), this heartbeat is a prime candidate carrier for a controller-originated state signal (e.g. a service-mode flag), so a payload change is surfaced rather than lost in per-cycle noise.

---

### 0x2C — Solar Status Broadcast ⚠️

Broadcast from the Touchscreen (`0x0050`) carrying the Solar mode,
configuration flags and further not-yet-decoded fields. Whether the Solar
pump is running is reported by the Connect 10's CMD `0x12`, byte 11 bit 2. Like
[0x2D](#0x2d--solar-setpoint-broadcast-), it only appears on systems where the
solar configuration has been touched.

**Pattern:** `02 00 50 FF FF 80 00 2C 12 0E`

**Examples:**

```
02 00 50 FF FF 80 00 2C 12 0E 23 00 00 00 04 07 2E 03   Solar mode Off
02 00 50 FF FF 80 00 2C 12 0E 23 01 00 00 04 07 2F 03   Solar mode Auto, pump stopped
02 00 50 FF FF 80 00 2C 12 0E 2B 01 02 00 02 04 34 03   Solar mode Auto, pump running
02 00 50 FF FF 80 00 2C 12 0E 2B 00 02 00 02 04 33 03   Solar mode Off, pump stopped
                                 ^^ Solar mode
02 00 50 FF FF 80 00 2C 12 0E 03 00 00 00 04 07 0E 03   Winter (byte 10 bit 5 clear)
02 00 50 FF FF 80 00 2C 12 0E 23 00 00 00 04 07 2E 03   Summer (byte 10 bit 5 set)
                              ^^ Season/config bitmask
02 00 50 FF FF 80 00 2C 12 0E 21 00 00 00 03 06 2A 03   Temperature differential 6°C
                                             ^^ Temperature differential
02 00 50 FF FF 80 00 2C 12 0E 2B 00 00 00 03 06 34 03   Filter pump required for solar (byte 10 bit 3 set)
```

**Data Fields:**

- Byte 10: Configuration bitmask
  - Bit 5: `0` = Winter, `1` = Summer
  - Bit 3: Filter pump required for solar (`0` = no, `1` = yes)
  - Bit 1: Flush daily (`0` = disabled, `1` = enabled)
  - Bit 0: Unknown — always `1` in observed samples
  - Other bits: `0` in observed samples
- Byte 11: Solar mode (`0x00`=Off, `0x01`=Auto, `0x02`=On — same encoding as channel state)
- Byte 12: Unknown. Observed `0x00` and `0x02`. On one Connect 10 install it read `0x02` throughout Auto/running, On/running and Off/stopped (2026-10-18 capture), so it does not track whether the Solar pump is running.
- Byte 13: Unknown (`0x00` observed).
- Byte 14: Unknown. Observed alongside byte 15 as `04`/`07`, `03`/`06` and `02`/`04`; the first two fit (differential − 3) but the `02`/`04` capture does not, so no relationship is established
- Byte 15: Temperature differential in °C
- Byte 16: Data checksum (sum of bytes 10–15)

**Notes:**

- `handle_solar_status_broadcast` retains the selected mode for dedicated Solar
  (`0xFC`). Actual activity comes from `0x0062` CMD `0x12` byte 11 bit 2.
  Both values are applied independently when the channel is learned from CMD
  `0x0B` or the Channel Type register. Its stale `FC 00 00` tuple and Channel
  State register (`0x8C`+N) cannot replace those observations.
- CMD `0x0D` omitted the dedicated Solar output in the capture (`80`, Filter
  channel 8 only), regardless of whether the Solar pump was running.
- CMD `0x2C` does not set whether the Solar channel is running. Until the
  Connect 10's CMD `0x12` arrives, the Solar channel stays inactive.

---

### 0x2D — Solar Setpoint Broadcast ✅

Broadcast from the Touchscreen (`0x0050`) when the solar temperature setpoint is changed, carrying the setpoint as a single byte. The same value lives in the [Solar Setpoint register](#appendix-a-register-dispatch-table) (`0x3A`/slot `0x01`), which the Gateway polls — this CMD is the push notification of a change, mirroring how the heater setpoints have both register and dedicated-CMD representations.

**Pattern:** `02 00 50 FF FF 80 00 2D 0D 0A`

**Example:**

```
02 00 50 FF FF 80 00 2D 0D 0A 19 19 03   Solar setpoint 25°C
                              ^^ Setpoint °C
                                 ^^ Data checksum (equals byte 10, the only data byte)
```

**Data Fields:**

- Byte 10: Solar setpoint in °C
- Byte 11: Data checksum (equals byte 10, the only payload byte)

**Notes:**

- Fired on a solar setpoint change at the touchscreen. Never seen in captures from systems where the solar config was untouched.
- Decoded in code by `handle_solar_setpoint_broadcast` — log-only, no `pool_state` update.

---

### 0x31 — Water Temperature Reading (unclamped) ✅

Second water-temperature reading broadcast by the Connect 10 Controller (`0x0062`), in parallel to the [0x16](#0x16--water-temperature-reading-) reading. The two CMDs carry the same `{temp1, temp2}` field layout; the only practical difference is the **not-connected encoding**:

- CMD `0x16` reports a sensor that is not connected as `0x00` (the same byte as a genuine 0°C reading).
- CMD `0x31` reports a sensor that is not connected as a high byte, treated as `>= 0x80`. The value is not fixed: observed values range from `0xA6` to `0xB9`, varying between installs and from cycle to cycle. Real readings observed so far are all below `0x20`.

Confirmed by paired captures: across 3,862 pairs, a connected `0x31` byte always equals the `0x16` byte in the same broadcast cycle, and whenever a `0x31` byte reads as not connected, the `0x16` byte reads `0x00`. Neither changes when the display scale is switched to Fahrenheit — both are always °C.

**Pattern:** `02 00 62 FF FF 80 00 31 0E 21`

**Example:**

```
02 00 62 FF FF 80 00 31 0E 21 1E A6 C4 03
                              ^^ Current water temperature 1 (0x1E = 30°C)
                                 ^^ Current water temperature 2 (0xA6 = not connected)
```

**Data Fields:**

- Byte 10: Current water temperature 1 in °C (`>= 0x80` = not connected)
- Byte 11: Current water temperature 2 in °C (`>= 0x80` = not connected)
- Byte 12: Data checksum (sum of bytes 10–11)

**Notes:**

- Both `0x16` and `0x31` are routed through the same `handle_temp_reading()` (dispatched on the CMD byte). `0x16` is the canonical source — it updates the source device's temperatures and publishes to MQTT. `0x31` is not published, to avoid dual MQTT updates for the same reading (the Connect 10 broadcasts `0x16` first and `0x31` ~70 ms later); its bytes are kept to tell a `0x16` zero that means "not connected" from a genuine 0°C.
- Byte 10 has been observed decreasing as pool water cools (30→25°C), confirming it as the current temperature.
- **Why "unclamped" (theory):** both CMDs appear to carry the output of the same thermistor-to-°C conversion — not a raw thermistor value, since a connected reading matches `0x16` exactly across 14–30°C, which raw counts from a non-linear NTC thermistor would not. They differ only in how an out-of-range result is handled. An open-circuit (unwired) thermistor has near-infinite resistance, which converts to an extremely cold temperature. Read as a signed byte, the `0x31` not-connected values are about −90 to −71°C, consistent with that conversion passed through unclamped, wandering with electrical noise; `0x16` clamps the same result to a floor of `0x00`. This fits all captures but is unconfirmed: a genuine sub-zero reading (signed negative in `0x31`, `0x00` in `0x16`) or a shorted sensor would confirm or rule it out.

---

### 0x36 — Internet Gateway Info Request ✅

Sent by the Touchscreen (`0x0050`) directly to the Internet Gateway (`0x00F0`) from the Touchscreen's Gateway pages. Byte 10 selects the item. Items `0x01`, `0x02` and `0x04` ask for one item of gateway information, and the Gateway answers with the [0x37](#0x37--internet-gateway-info-️) variant whose byte 10 is the same value. The reply is broadcast, not addressed back to the Touchscreen, and usually arrives 0.35–0.9 s later. Item `0x03` is a command: it tells the Gateway to reconnect to its server, and gets no reply.

**Pattern:** `02 00 50 00 F0 80 00 36`

**Examples:**

```
02 00 50 00 F0 80 00 36 0D 05 04 04 03        Request serial number
02 00 50 00 F0 80 00 36 0D 05 02 02 03        Request comms status
02 00 50 00 F0 80 00 36 0E 06 01 00 01 03     Request network config, interface 0 (Wired)
02 00 50 00 F0 80 00 36 0E 06 01 01 02 03     Request network config, interface 1 (WiFi)
02 00 50 00 F0 80 00 36 0D 05 03 03 03        Reconnect to server
02 00 50 00 F0 80 00 36 0D 05 05 05 03        Request firmware version
                              ^^ Item
                                 ^^ Interface index (item 0x01 only)
```

**Data Fields:**

- Byte 10: Item (`0x01`–`0x05`; `0x03` = Reconnect)
- Byte 11: Interface index, item `0x01` only (`0x00` = Wired, `0x01` = WiFi)
- Last byte before END: Data checksum (sum of bytes 10 onwards)

**Items:**

| Byte 10 | Extra bytes          | Reply ([0x37](#0x37--internet-gateway-info-️))                                                        |
|---------|----------------------|-------------------------------------------------------------------------------------------------------|
| `0x01`  | Interface index      | [Network Config](#network-config-len-0x15-️) for that interface, with the index echoed in byte 11      |
| `0x02`  | —                    | [Communications Status](#communications-status-len-0x0f-️)                                          |
| `0x03`  | —                    | None — Reconnect command (see notes)                                                                  |
| `0x04`  | —                    | [Serial Number](#serial-number-len-0x11-️)                                                           |
| `0x05`  | —                    | [Firmware Version](#firmware-version-item-0x05-)                                                    |

**Notes:**

- **Touchscreen pages**: each Gateway page asks only for what it shows, once when it opens and again on each press of its Refresh button. Confirmed by capture while working through the pages:

  | Touchscreen action | `0x36` sent |
  |---|---|
  | Open the Gateway menu | `0x04` serial number |
  | Network status page, open or Refresh | `0x01 0x00` + `0x01 0x01` (Wired, then WiFi, ~120 ms apart) |
  | Server Connection status page, open | `0x02` comms status + `0x04` serial number |
  | Server Connection status page, Refresh | `0x02` comms status, sometimes with `0x04` |
  | Server Connection status page, Reconnect | `0x03`, one per press |

  The same requests appear while the Gateway's WiFi is being changed from the Touchscreen, with the Touchscreen repeating them every few seconds while the Gateway reconnects. Outside these pages, a single serial-number request occasionally appears with no visible trigger.
- **Interfaces**: `0x00` is the Gateway's wired (Ethernet) interface and `0x01` its WiFi. On the captured install the Gateway runs on WiFi, so interface `0x00` has only ever reported IP `0.0.0.0`.
- **Item `0x03` (Reconnect)**: sent once for each press of the Server Connection status page's Reconnect button. No `0x37` with byte 10 = `0x03` appears in any capture; the Gateway answers only through its normal comms-status broadcasts, about every 10 s. The only capture of the button is of a Gateway that was already failing to connect and retrying every 10 s. Two presses left that cycle unchanged, so what a reconnect looks like on the bus from a connected Gateway is not yet known.
- **Item `0x05` (Firmware Version)**: not seen from the Touchscreen in any capture; found by injecting the request. Item `0x06`, injected the same way, got no reply. Whether it is an unsupported query or a command with no visible effect is unknown.
- While the Gateway is restarting the requests go unanswered.
- Decoded in code by `handle_gateway_info_request` — log-only, no `pool_state` update. The reply goes through the existing `0x37` handlers.

---

### 0x37 — Internet Gateway Info ⚠️

Broadcast by the Internet Gateway (`0x00F0`) reporting gateway-level information. Four variants share the same CMD `0x37` and source, distinguished by byte 10, the item ID. The LENGTH byte alone is not enough: Communications Status and Firmware Version are both LEN `0x0F`. The Gateway broadcasts them on its own, and also sends one in reply to a [0x36](#0x36--internet-gateway-info-request-) request from the Touchscreen for the same item ID.

| LENGTH | Byte 10 | Variant                                                           | Purpose                       |
|--------|---------|-------------------------------------------------------------------|-------------------------------|
| `0x11` | `0x04`  | [Serial Number](#serial-number-len-0x11-️)                         | Gateway module serial         |
| `0x15` | `0x01`  | [Network Config](#network-config-len-0x15-️)                       | IP address + WiFi signal      |
| `0x0F` | `0x02`  | [Communications Status](#communications-status-len-0x0f-️)         | Internet connection state     |
| `0x0F` | `0x05`  | [Firmware Version](#firmware-version-item-0x05-)                   | Gateway firmware version      |

---

#### Serial Number (LEN `0x11`) ⚠️

Serial number of the internet gateway module.

**Pattern:** `02 00 F0 FF FF 80 00 37 11 B8`

**Example:**

```
02 00 F0 FF FF 80 00 37 11 B8 04 A3 15 21 00 DD 03
                              ^^ Item ID (0x04)
                                 ^^ ^^ ^^ ^^ Serial number (little endian)
                                               0x002115A3 = 2168227
```

**Data Fields:**

- Byte 10: Item ID, always `0x04`
- Bytes 11-14: Serial number (32-bit little endian)
- Byte 15: Data checksum (sum of bytes 10–14)

---

#### Network Config (LEN `0x15`) ⚠️

State, IP address and signal strength of one of the Gateway's network interfaces. This is what the Touchscreen's Network status page shows, one column per interface: Enabled, Initialised, Linked, IP Address and Strength.

**Pattern:** `02 00 F0 FF FF 80 00 37 15 BC`

**Example (WiFi enabled and initialised, not linked, on startup or while reconnecting):**

```
02 00 F0 FF FF 80 00 37 15 BC 01 01 01 03 00 00 00 00 00 06 03
```

**Example (WiFi linked, with an IP address):**

```
02 00 F0 FF FF 80 00 37 15 BC 01 01 01 07 C0 A8 00 17 2B B4 03
                              ^^ Item ID (0x01)
                                 ^^ Interface index
                                    ^^ Unknown
                                       ^^ Status flags (0x07 = enabled, initialised, linked)
                                          ^^ ^^ ^^ ^^ IP address (192.168.0.23)
                                                      ^^ Signal level (43)
```

**Example (Wired interface enabled and initialised, not linked, in reply to a `0x36` request for it):**

```
02 00 F0 FF FF 80 00 37 15 BC 01 00 00 03 00 00 00 00 00 04 03
```

**Data Fields:**

- Byte 10: Item ID, always `0x01`
- Byte 11: Interface index — `0x00` = Wired, `0x01` = WiFi. On the captured (WiFi) install the Gateway's own broadcasts are always the WiFi interface; the wired interface is only seen in reply to a [0x36](#0x36--internet-gateway-info-request-) request for it
- Byte 12: Unknown — has so far always equalled byte 11
- Byte 13: Status flags, the Network status page's first three rows:
  - Bit 0 (`0x01`): Enabled
  - Bit 1 (`0x02`): Initialised
  - Bit 2 (`0x04`): Linked — the interface is connected to a network. Independent of the IP address: when the WiFi lost its network, the flag cleared while the old IP was still reported for about 10 s, before it changed to `0.0.0.0`. The comms status went to No suitable interfaces ready (`256`) at the same moment
  - Bits 3–7: only ever `0`
  - Observed: `0x07` (WiFi linked) and `0x03` (WiFi or Wired not linked), matching the screen's Yes/No rows
- Bytes 14-17: IP address (4 bytes, standard order)
- Byte 18: WiFi signal level (0-100). Reads `0x00` on the wired interface, which the Touchscreen shows as N/A
- Byte 19: Data checksum (sum of bytes 10–18)

---

#### Communications Status (LEN `0x0F`) ⚠️

Status of the gateway's internet connection.

**Pattern:** `02 00 F0 FF FF 80 00 37 0F B6`

**Example (Communicating with server):**

```
02 00 F0 FF FF 80 00 37 0F B6 02 01 80 83 03
                              ^^ Item ID (0x02)
                                 ^^ ^^ Status code (little endian)
                                          0x8001 = 32769: Communicating with server
```

**Data Fields:**

- Byte 10: Item ID, always `0x02`
- Bytes 11-12: Communications status code (little endian)
- Byte 13: Data checksum (sum of bytes 10–12)

**Status Codes:**

- `0x0000`: `0` Idle
- `0x0100`: `256` No suitable interfaces ready
- `0x0201`: `513` DNS resolve error
- `0x0301`: `769` Internal error creating local socket
- `0x0400`: `1024` Connecting to server
- `0x0401`: `1025` Failed to connect
- `0x8000`: `32768` Connection open
- `0x8001`: `32769` Communicating with server
- `0xF000`: `61440` Connection closed
- `0xF001`: `61441` Communication error with server
- `0xF002`: `61442` Communication error with server
- `0xF003`: `61443` Communication error with server
- `0xF004`: `61444` Communication error with server

---

#### Firmware Version (item `0x05`) ✅

The Gateway's firmware version, the same value it broadcasts in [0x0A](#0x0a--firmware-version-) and [0x12](#0x12--device-status-️). Only seen in reply to a [0x36](#0x36--internet-gateway-info-request-) request for item `0x05`. It has the same LENGTH (`0x0F`) and header checksum as [Communications Status](#communications-status-len-0x0f-️), so it can only be told apart by byte 10.

**Pattern:** `02 00 F0 FF FF 80 00 37 0F B6 05`

**Example:**

```
02 00 F0 FF FF 80 00 37 0F B6 05 05 01 0B 03
                              ^^ Item ID (0x05)
                                 ^^ Major version (5)
                                    ^^ Minor version (1) → firmware 5.1
```

**Data Fields:**

- Byte 10: Item ID, always `0x05`
- Byte 11: Major version
- Byte 12: Minor version
- Byte 13: Data checksum (sum of bytes 10–12)

---

### 0x38 — Register Data ⚠️

The controller uses a unified register-based system for configuration and state. Usually broadcast by the Touchscreen (`0x0050`), whose register messages share the base pattern `02 00 50 FF FF 80 00 38` — only the register ID, slot, and data payload vary. **The Touchscreen is not the only responder**: the Genus (`0x0070`), HiNRG (`0x0072`) and ICI (`0x0074`) heaters have been observed answering Heater 1 registers themselves (see [Non-Touchscreen Responders](#non-touchscreen-responders-️) below), so the source address varies while the payload layout does not.

> See [Appendix A](#appendix-a-register-dispatch-table) for the full register dispatch table, examples by register type, register ID mappings, and the firmware dispatch implementation.

**Pattern:** `02 00 50 FF FF 80 00 38`

**Frame Layout:**

```
02 00 50 FF FF 80 00 38 [LENGTH] [HEADER_CHECKSUM] [REG_ID] [SLOT] [DATA...] [DATA_CHECKSUM] 03
                                 ^^^^^^^^^^^^^^^^
                                 sum(bytes 0–8) & 0xFF
                                 For this base pattern, bytes 0–7 sum to 776 ≡ 8 (mod 256),
                                 so HEADER_CHECKSUM = LENGTH + 8
```

**Example:**

```
02 00 50 FF FF 80 00 38 0F 17 C0 01 00 C1 03
                        ^^ LENGTH (0x0F = 15 bytes total)
                           ^^ HEADER_CHECKSUM (0x17 = 0x0F + 8, since bytes 0–7 sum to 8 mod 256)
                              ^^ Register ID (0xC0)
                                 ^^ Slot/Data Type (0x01)
                                    ^^ Data (Light state: 0=Off)
```

**Data Fields:**

- Byte 8 (LENGTH): Total message length in bytes (including `0x02` start and `0x03` end)
- Byte 9 (HEADER_CHECKSUM): Sum of bytes 0–8, masked to 8 bits
- Byte 10 (REG_ID): Register identifier (which setting/channel/zone)
- Byte 11 (SLOT): Data slot — defines data type and format
- Byte 12+: Data payload (varies by register and slot)
- Last byte before END (DATA_CHECKSUM): Sum of bytes 10 onwards, masked to 8 bits

**Notes:**

- The header checksum formula `HEADER_CHECKSUM = LENGTH + 8` holds for register messages **from the Touchscreen**, because bytes 0–7 (`02 00 50 FF FF 80 00 38`) always sum to 776 ≡ 8 (mod 256). This is a consequence of that base pattern, not a separate rule — the general rule is `HEADER_CHECKSUM = LENGTH + (sum(bytes 0–7) & 0xFF)`, and the offset changes with the source address (for the ICI Gas Heater's `02 00 74 FF FF 80 00 38`, bytes 0–7 sum to 812 ≡ `0x2C`, giving `HEADER_CHECKSUM = LENGTH + 0x2C`).

#### Non-Touchscreen Responders ⚠️

A heater device can answer the [0x39](#0x39--register-read-request-) read requests for heater registers itself, with the Touchscreen silent. On an install with an ICI Gas Heater (`0x0074`):

```
02 00 F0 FF FF 80 00 39 0E B7 E7 00 E7 03      Gateway asks for 0xE7 (Heater 1 Pool setpoint)
02 00 74 FF FF 80 00 38 0F 3B E7 00 11 F8 03   ICI Gas Heater answers: 17°C
02 00 F0 FF FF 80 00 39 0E B7 E8 00 E8 03      Gateway asks for 0xE8 (Heater 1 Spa setpoint)
02 00 74 FF FF 80 00 38 0F 3B E8 00 1D 05 03   ICI Gas Heater answers: 29°C
```

Both responses are well-formed `0x38` frames for the `0x0074` source: header checksum `0x3B` = `0x0F` + `0x2C`, and data checksums `0xF8` = `0xE7 + 0x00 + 0x11` and `0x05` = (`0xE8 + 0x00 + 0x1D`) & `0xFF`.

A HiNRG Gas Heater (`0x0072`) on another install (skymuster) does the same. It answered a Gateway read of the Heater 1 register `0xC9`:

```
02 00 F0 FF FF 80 00 39 0E B7 C9 00 C9 03      Gateway asks for 0xC9 (Unknown, Heater 1)
02 00 72 FF FF 80 00 38 0F 39 C9 00 00 C9 03   HiNRG Gas Heater answers: 0x00
```

and sent the Heater 1 Spa setpoint register after the Gateway changed the spa setpoint (`test/samples/temperature.txt`; the excerpt is trimmed, so whether a `0x39` read came in between is not shown):

```
02 00 F0 FF FF 80 00 19 0F 98 02 24 24 4A 03   Gateway: set Spa to 36°C
02 00 72 FF FF 80 00 38 0F 39 E8 00 24 0C 03   HiNRG Gas Heater: 0xE8 (Heater 1 Spa setpoint) = 36°C
```

The Genus Heater (`0x0070`) on ninkasi answers the same Heater 1 registers (`samples/round12-zagnuts/ninkasi.txt`, `ninkasi02.txt`, `ninkasi04.txt`). Its slot-`0x00` replies have header checksum `0x37`. The Touchscreen sent no slot-`0x00` reply for `0xC9` or `0xE6`–`0xE8` in any of those captures:

```
02 00 F0 FF FF 80 00 39 0E B7 E6 00 E6 03      Gateway asks for 0xE6 (Heater 1 State)
02 00 70 FF FF 80 00 38 0F 37 E6 00 01 E7 03   Genus Heater answers: On
02 00 F0 FF FF 80 00 39 0E B7 E7 00 E7 03      Gateway asks for 0xE7 (Heater 1 Pool setpoint)
02 00 70 FF FF 80 00 38 0F 37 E7 00 1B 02 03   Genus Heater answers: 27°C
02 00 F0 FF FF 80 00 39 0E B7 E8 00 E8 03      Gateway asks for 0xE8 (Heater 1 Spa setpoint)
02 00 70 FF FF 80 00 38 0F 37 E8 00 18 00 03   Genus Heater answers: 24°C
```

`0xC9` is answered the same way (`02 00 70 FF FF 80 00 38 0F 37 C9 00 00 C9 03`). The `0xE7`/`0xE8` values match the Pool and Spa bytes of the Genus's own [0x17](#0x17--temperature-settings-) broadcast in the same capture (`18 1B` = Spa 24°C, Pool 27°C).

It also answers the Heater Water Temperature register, in slot `0x01`:

```
02 00 F0 FF FF 80 00 39 0E B7 2C 01 2D 03         Gateway asks for 0x2C/0x01 (Heater Water Temperature)
02 00 70 FF FF 80 00 38 10 38 2C 01 18 00 45 03   Genus Heater answers: 24°C
```

**Notes:**

- **The register ID still identifies the data.** `(register, slot)` means the same thing whoever sends it, so a response needs no source-specific handling — `0xE7`/`0xE8` are Heater 1's setpoints and `0xEA`/`0xEB` are Heater 2's regardless of which device answers. The firmware already dispatches CMD `0x38` source-agnostically on `(reg_id, slot)`, so these frames decode correctly as-is.
- **Which device answers is install-dependent and not yet understood.** The mechanism by which a heater knows to respond has not been identified. In the ICI capture nothing answered the Heater 2 requests (`0xEA`/`0xEB`) at all, which is indistinguishable from Heater 2 not being configured.
- Whether the Touchscreen responds for heater setpoints on other installs is unconfirmed — more captures wanted (see [issue #101](https://github.com/marklynch/pool-controller-code/issues/101)).

#### Timer Registers (Slot `0x04`) ⚠️

Timer schedule configuration. Each timer has a start time, stop time, and a days-of-week bitmask. Up to 16 timers are supported (registers `0x08`–`0x17`).

**Pattern:** `02 00 50 FF FF 80 00 38 13 1B` (LENGTH=0x13=19 bytes, HEADER_CHECKSUM=0x1B)

**Examples:**

```
02 00 50 FF FF 80 00 38 13 1B 08 04 08 00 0C 00 7F 9F 03
                              ^^ Timer 1 (reg 0x08)
                                 ^^ Slot 0x04
                                    ^^ Start hour  (08 = 08:00)
                                       ^^ Start minute
                                          ^^ Stop hour  (0C = 12:00)
                                             ^^ Stop minute
                                                ^^ Days bitmask (0x7F = every day)

02 00 50 FF FF 80 00 38 13 1B 09 04 0F 00 13 00 7F AE 03   # Timer 2: 15:00-19:00 every day
02 00 50 FF FF 80 00 38 13 1B 0A 04 00 00 00 00 00 0E 03   # Timer 3: not configured
```

**Data Fields:**

- Byte 10: Register ID (`0x08` = Timer 1, `0x09` = Timer 2, … `0x17` = Timer 16)
- Byte 11: Slot (`0x04`)
- Byte 12: Start hour (0–23, 24-hour format)
- Byte 13: Start minute (0–59)
- Byte 14: Stop hour (0–23, 24-hour format)
- Byte 15: Stop minute (0–59)
- Byte 16: Days bitmask
  - Bit 0: Monday
  - Bit 1: Tuesday
  - Bit 2: Wednesday
  - Bit 3: Thursday
  - Bit 4: Friday
  - Bit 5: Saturday
  - Bit 6: Sunday
  - `0x7F` = every day (all 7 bits set)
  - `0x00` = disabled / not configured
- Byte 17: Data checksum (sum of bytes 10–16)

**Timer Register Mapping:**

| Register | Timer |
|----------|-------|
| `0x08`   | 1     |
| `0x09`   | 2     |
| `0x0A`   | 3     |
| …        | …     |
| `0x17`   | 16    |

**Notes:**

- Timers with all-zero payload (`start=00:00 stop=00:00 days=0x00`) are not configured. Each timer also has a configured flag in slot `0x03` (`0xE8`=Timer 1 … `0xF7`=Timer 16) — see [Timer Configured](#dispatch-table). Disabling a timer at the Touchscreen clears both.
- **Each timer drives its own set of outputs**, but which ones is not in these registers and has not been found on the bus yet. Confirmed on one install, with Filter and Cleaner both in Auto: Timer 1 was set to run both and the `0x0B` active flags showed both running in its window, while in Timers 2 and 3's windows only the Filter ran. On that install, with a light zone added to a timer, a `0x39` read of these registers all returned `0x00`: slot `0x04` `0x00`–`0x07`, slot `0x03` `0xEA`–`0xFF`, slot `0x02` `0xE0`–`0xE7` and slot `0x01` `0xE8`–`0xEF`. The assignment may be held only in the Touchscreen, which runs the timers itself.
- **Read-only over the bus** — the controller ignores [`0x3A`](#0x3a--register-write--control-) writes to slot `0x04`. Confirmed by injecting a Gateway-sourced write of Timer 2 (`09 04 06 1E 09 2D 1F`, 06:30–09:45 weekdays): the touchscreen sent no reply and no rebroadcast, and a read-back of `0x09`/`0x04` still returned the unconfigured all-zero payload. Timers are configured at the touchscreen only; the Gateway only ever reads them.
- Timers are not broadcast by the Touchscreen: they are not in its periodic register dump, and nothing is sent when a timer is edited at the Touchscreen. Disabling a timer with no Gateway present sent no frame for the schedule (`0x08`–`0x17`) or the Timer Configured flag (`0xE8`–`0xF7`, slot `0x03`). A [0x39](#0x39--register-read-request-) read is the only way to learn of the change; the Internet Gateway polls all 16 regularly.
- Assumption of 16 timers based on how the gateway calls it — but potentially could be 8 as can only verify 8 timers on existing touchscreen.

#### Label Registers (Slot `0x02`/`0x03`) ✅

Assigns human-readable names to channels, lighting zones, and valves as null-terminated ASCII strings.

**Pattern:** `02 00 50 FF FF 80 00 38 1A 22` (LENGTH=0x1A=26, for longer names) or `38 16 1E` (LENGTH=0x16=22, for shorter names / valve labels)

**Example (Channel Name):**

```
02 00 50 FF FF 80 00 38 1A 22 7C 02 46 69 6C 74 65 72 20 50 75 6D 70 00 A6 03
                              ^^ Register ID (0x7C)
                                 ^^ Slot ID
                                    F  i  l  t  e  r     P  u  m  p  (null terminated)
```

**Example (Valve 1):**

```
02 00 50 FF FF 80 00 38 16 1E D0 02 56 61 6C 76 65 20 31 00 21 03
                              ^^ Register ID (0xD0 Slot 2 = Valve 1)
                                 ^^ Slot ID
                                    V  a  l  v  e     1  \0  (null-terminated ASCII string)
```

**Example (Valve 2):**

```
02 00 50 FF FF 80 00 38 16 1E D1 02 56 61 6C 76 65 20 32 00 23 03
                              ^^ Register ID (0xD1 Slot 2 = Valve 2)
                                 ^^ Slot ID
                                    V  a  l  v  e     2  \0  (null-terminated ASCII string)
```

**Data Fields:**

- Byte 10: Register ID (e.g. `0x7C`–`0x83` for channels 1–8; `0xD0`–`0xD7` for valves 1–8)
- Byte 11: Slot ID
- Byte 12+: Null-terminated ASCII string
- Last byte before END: Data checksum (sum of bytes 10 onwards)

**Notes:**

- Registers `0xD0`–`0xD7` are reused across slots: slot `0x01` is Light Zone Color, slot `0x02` is Valve Label
- Maximum string length appears to be limited by message size constraints

---

### 0x39 — Register Read Request ✅

Sent to poll a single controller register; the Touchscreen (`0x0050`) usually replies with the matching [0x38 Register Data](#0x38--register-data-️) response — though it is not always the responder, and the Genus (`0x0070`), HiNRG (`0x0072`) and ICI (`0x0074`) heaters have been observed answering for their own registers (see [Non-Touchscreen Responders](#non-touchscreen-responders-️)). Primarily emitted by the Internet Gateway (`0x00F0`), but the Genus Heater (`0x0070`) has also been observed sending the same `{reg_id, slot_id}` request — the decoder handles CMD `0x39` source-agnostically.

**Pattern:** `02 00 F0 FF FF 80 00 39 0E B7`

**Example (Request for register 0x88):**

```
02 00 F0 FF FF 80 00 39 0E B7 88 02 8A 03
                              ^^ Register ID (0x88)
                                 ^^ Slot ID
```

**Data Fields:**

- Byte 10: Register ID to read
- Byte 11: Slot ID
- Byte 12: Data checksum (sum of bytes 10–11)

**Observed Behaviour:**

- Gateway sends sequential requests (e.g. `0x88`, `0x89`, `0x8A`, `0x8B`).
- Controller responds ~120 ms after each request via [0x38](#0x38--register-data-️).
- Next request sent ~780 ms after previous response.
- Used for periodic status polling and cloud synchronisation.

**Notes:**

- Both request and response are broadcast (destination `0xFFFF`).
- The gateway appears to scan ranges of registers systematically.
- The Touchscreen does not check the source address: on Touchscreen firmware 2.8 it acts on this command sent from the Pool Controller ESP32's own address `0xAC1D` (`02 AC 1D FF FF 80 00 39 0E 90`). Our firmware sends it from `0xAC1D`.

---

### 0x3A — Register Write / Control ✅

Writes a single controller register. This is the write counterpart to the [0x39 Register Read Request](#0x39--register-read-request-) and is used to actuate equipment that exposes its state via a register (light zones, heater, heater setpoints). Sent by the Internet Gateway (`0x00F0`) for remote control, and by the Viron Chlorinator (`0x0084`), whose own app issues the same writes (light zone state and color observed). The payload is identical from either source; the target equipment is identified by `(register, slot)` exactly as in the `0x38` data broadcasts. The Touchscreen (`0x0050`) also uses `0x3A`, addressed directly to the Internet Gateway, to push the Gateway's WiFi credentials (slot `0x07`, see below).

**Patterns:**

- Gateway: `02 00 F0 FF FF 80 00 3A 0F B9`
- Viron Chlorinator: `02 00 84 FF FF 80 00 3A 0F 4D`
- Touchscreen → Gateway (WiFi config): `02 00 50 00 F0 80 00 3A` — length and header checksum vary with the string length

| Register   | Slot   | Purpose                | Sub-section                                                 |
|------------|--------|------------------------|-------------------------------------------------------------|
| `0xC0`–`0xC7` | `0x01` | Light Zone state    | [Light Zone Control](#light-zone-control-register-0xc00xc7-slot-0x01-) |
| `0xD0`–`0xD7` | `0x01` | Light Zone color    | [Light Zone Color Control](#light-zone-color-control-register-0xd00xd7-slot-0x01-️) |
| `0xE6`     | `0x00` | Heater 1 on/off        | [Heater Control](#heater-control-register-0xe6-slot-0x00-)   |
| `0xE9`     | `0x00` | Heater 2 on/off        | [Appendix A](#appendix-a-register-dispatch-table) Heater 2 trio note |
| `0xEA`     | `0x00` | Heater 2 pool setpoint | [Appendix A](#appendix-a-register-dispatch-table) Heater 2 trio note |
| `0xEB`     | `0x00` | Heater 2 spa setpoint  | [Appendix A](#appendix-a-register-dispatch-table) Heater 2 trio note |
| `0xD0`     | `0x07` | Internet Gateway WiFi SSID     | [Internet Gateway WiFi Credentials](#internet-gateway-wifi-credentials-register-0xd00xd1-slot-0x07-) |
| `0xD1`     | `0x07` | Internet Gateway WiFi password | [Internet Gateway WiFi Credentials](#internet-gateway-wifi-credentials-register-0xd00xd1-slot-0x07-) |

**Data Fields:**

- Byte 10: Register ID
- Byte 11: Slot
- Byte 12: Value to write (1 byte for equipment registers; a variable-length string for the slot `0x07` WiFi credentials)
- Last byte before END: Data checksum (sum of bytes 10 onwards)

**Notes:**

- Distinguished from the Touchscreen's `0x38` register-data broadcast by the CMD byte (`0x3A` here, `0x38` for broadcasts).
- Not every register that can be read via [0x39](#0x39--register-read-request-) can be written. Writes to Timer registers (`0x08`–`0x17`, slot `0x04`) and Channel State (`0x8C`–`0x93`, slot `0x02`) are ignored silently — no reply, no rebroadcast, and the register keeps its previous value.
- The controller applies the write and then re-broadcasts the new state via the matching `0x38` register update or a device-specific status message (e.g. [0x12 Device Status](#0x12--device-status-️) for the heater).
- The Touchscreen does not check the source address: on Touchscreen firmware 2.8 it acts on this command sent from the Pool Controller ESP32's own address `0xAC1D` (`02 AC 1D FF FF 80 00 3A 0F 92`). Our firmware sends it from `0xAC1D`.
- Decoded in code by `handle_register_write_request` — dispatched on the CMD byte alone (source-agnostic), log-only, no `pool_state` update (state comes from the follow-up `0x38` rebroadcast or device-specific status).

---

#### Light Zone Control (Register `0xC0`–`0xC7`, Slot `0x01`) ✅

Sets a light zone's state (Off/Auto/On).

**Example (Turn ON spa light, Zone 2):**

```
02 00 F0 FF FF 80 00 3A 0F B9 C1 01 02 C4 03
                              ^^ Register ID (0xC1 = Zone 2)
                                 ^^ Slot (0x01 = State)
                                    ^^ State (0x02 = On)
                                       ^^ Checksum (0xC1 + 0x01 + 0x02 = 0xC4)
```

**Example (Turn OFF spa light, Zone 2):**

```
02 00 F0 FF FF 80 00 3A 0F B9 C1 01 00 C2 03
                              ^^ Register ID (0xC1 = Zone 2)
                                 ^^ Slot (0x01 = State)
                                    ^^ State (0x00 = Off)
                                       ^^ Checksum (0xC1 + 0x01 + 0x00 = 0xC2)
```

**Register IDs:**

- `0xC0`: Light Zone 1
- `0xC1`: Light Zone 2 (Spa)
- `0xC2`: Light Zone 3
- `0xC3`: Light Zone 4
- `0xC4`: Light Zone 5
- `0xC5`: Light Zone 6
- `0xC6`: Light Zone 7
- `0xC7`: Light Zone 8

**Values (byte 12):** `0x00` = Off, `0x01` = Auto, `0x02` = On

---

#### Light Zone Color Control (Register `0xD0`–`0xD7`, Slot `0x01`) ⚠️

Sets a light zone's color — a write to the same Light Zone Color register that the Touchscreen reports via [`0x38` broadcasts](#appendix-a-register-dispatch-table). Observed from the Viron Chlorinator (`0x0084`) when a color is picked in the chlorinator's app; also confirmed working when injected with the Gateway source address (`0x00F0`) — the controller applies the write and the touchscreen updates to the new color.

**Example (Set Zone 1 to Blue, Gateway-sourced, Delta light type, confirmed by injection):**

```
02 00 F0 FF FF 80 00 3A 0F B9 D0 01 05 D6 03
                              ^^ Register ID (0xD0 = Zone 1)
                                 ^^ Slot (0x01 = Color)
                                    ^^ Color code (0x05 = Blue on a Delta install)
                                       ^^ Checksum (0xD0 + 0x01 + 0x05 = 0xD6)
```

**Example (Set Zone 1 to Magenta, Chlorinator-sourced):**

```
02 00 84 FF FF 80 00 3A 0F 4D D0 01 0D DE 03
                              ^^ Register ID (0xD0 = Zone 1)
                                 ^^ Slot (0x01 = Color)
                                    ^^ Color code (0x0D = Magenta)
                                       ^^ Checksum (0xD0 + 0x01 + 0x0D = 0xDE)
```

**Color codes** — all light models share a single color value space; each model exposes a subset of it, selected by the [Multicolor Light Type register (`0xF0`)](#dispatch-table). Confirmed by cycling every color at the touchscreen on a Delta and an SLX install:

| Code   | Color   | Delta | SLX |
|--------|---------|:-----:|:---:|
| `0x01` | Red     | ✓     | ✓   |
| `0x02` | Orange  | ✓     | ✓   |
| `0x03` | Yellow  | ✓     | —   |
| `0x04` | Green   | ✓     | ✓   |
| `0x05` | Blue    | ✓     | ✓   |
| `0x06` | Purple  | ✓     | —   |
| `0x07` | White   | ✓     | ✓   |
| `0x08` | User 1  | ✓     | ✓   |
| `0x09` | User 2  | ✓     | —   |
| `0x0A` | Disco   | ✓     | ✓   |
| `0x0B` | Smooth  | ✓     | —   |
| `0x0C` | Fade    | ✓     | —   |
| `0x0D` | Magenta | —     | ✓   |
| `0x0E` | Cyan    | —     | ✓   |
| `0x0F` | Pattern | —     | ✓ (shown as "Custom" in the UI) |
| `0x10` | Rainbow | —     | ✓   |
| `0x11` | Ocean   | —     | ✓   |

These are the values carried by the `0x38` register broadcasts, [CMD 0x07](#0x07--lighting-zone-color-broadcast-️), and `0x3A` writes regardless of source (write confirmed on Delta: writing `0x05` sets Blue and updates the touchscreen). The firmware's `LIGHTING_COLOR_NAMES` table indexes this same space.

---

#### Heater Control (Register `0xE6`, Slot `0x00`) ✅

Turns Heater 1 on or off (register `0xE6`). Heater 2 uses the analogous register `0xE9` — see [Appendix A](#appendix-a-register-dispatch-table) for the full Heater 2 register set (`0xE9` state, `0xEA` pool setpoint, `0xEB` spa setpoint).

**Example (Turn Heater On):**

```
02 00 F0 FF FF 80 00 3A 0F B9 E6 00 01 E7 03
                              ^^ Register ID (0xE6 = Heater)
                                 ^^ Slot (0x00)
                                    ^^ State (0x01 = On)
                                       ^^ Checksum (0xE6 + 0x00 + 0x01 = 0xE7)
```

**Example (Turn Heater Off):**

```
02 00 F0 FF FF 80 00 3A 0F B9 E6 00 00 E6 03
                              ^^ Register ID (0xE6 = Heater)
                                 ^^ Slot (0x00)
                                    ^^ State (0x00 = Off)
                                       ^^ Checksum (0xE6 + 0x00 + 0x00 = 0xE6)
```

**Values (byte 12):** `0x00` = Off, `0x01` = On

**Notes:**

- Unlike light zones (slot `0x01`), the heater uses slot `0x00`.
- The controller will respond with an updated heater state via the Connect 10 Controller variant of [0x12 — Device Status](#0x12--device-status-️).
- An ICI gas heater (`0x0074`) answers [0x39](#0x39--register-read-request-) reads of `0xE6` itself. The Touchscreen's [0x1A Heater Toggle Command](#0x1a--heater-toggle-command-) also changes the value.

#### Internet Gateway WiFi Credentials (Register `0xD0`–`0xD1`, Slot `0x07`) ✅

When the Gateway's WiFi network is changed from the Touchscreen, the Touchscreen (`0x0050`) sends two `0x3A` writes addressed directly to the Internet Gateway (`0x00F0`) rather than broadcast: first the SSID (`0xD0`), then the password (`0xD1`).

| Register | Slot   | Value                 |
|----------|--------|-----------------------|
| `0xD0`   | `0x07` | WiFi SSID (ASCII)     |
| `0xD1`   | `0x07` | WiFi password (ASCII) |

**Example (Set SSID to `ssidname`):**

```
02 00 50 00 F0 80 00 3A 16 12 D0 07 73 73 69 64 6E 61 6D 65 2B 03
                     ^^ CMD (0x3A)
                        ^^ Length (0x16 = 14 + 8 string bytes)
                              ^^ Register ID (0xD0 = SSID)
                                 ^^ Slot (0x07)
                                    ^^^^^^^^^^^^^^^^^^^^^^^ "ssidname"
                                                            ^^ Checksum (sum of bytes 10–19)
```

**Example (Set password to `ssidpwd`):**

```
02 00 50 00 F0 80 00 3A 15 11 D1 07 73 73 69 64 70 77 64 D6 03
                     ^^ CMD (0x3A)
                        ^^ Length (0x15 = 14 + 7 string bytes)
                              ^^ Register ID (0xD1 = password)
                                 ^^ Slot (0x07)
                                    ^^^^^^^^^^^^^^^^^^^^ "ssidpwd"
                                                         ^^ Checksum (sum of bytes 10–18)
```

**Notes:**

- The string fills the whole value field. It has no length prefix and no null terminator, so its length comes from the message length byte (length − 14). Every byte up to the data checksum belongs to the string, including any trailing digits.
- The password is sent in plaintext on the bus.
- No `0x38` rebroadcast of either register was seen.
- Decoded in code by `handle_register_write_request`, which logs the SSID and a masked password showing only its length (log-only, no `pool_state` update).

---

### 0x3B — Pump Speed Telemetry ✅

Speed telemetry broadcast by the Viron XT Variable Speed Pump (`0x00A0`). Emitted every ~60 seconds while the pump is running.

**Patterns:**
- Version 1 (14-byte): `02 00 A0 FF FF 80 00 3B 0E 69`
- Version 2 (16-byte): `02 00 A0 FF FF 80 00 3B 10 6B`

**Example (V1 14-byte):**
Observed in pump reporting firmware v1.9.

```
02 00 A0 FF FF 80 00 3B 0E 69 04 65 69 03
                              ^^^^^ Speed in RPM (big-endian uint16)
                                    ^^ Data checksum (sum of bytes 10–11)
```

**Example (V2 16-byte):**
Observed in pump reporting firmware v5.1.

```
02 00 A0 FF FF 80 00 3B 10 6B 04 7E 00 D9 5B 03
                              ^^^^^ Speed in RPM (big-endian uint16)
                                    ^^^^^ Power in Watts (big-endian uint16)
                                          ^^ Data checksum
```

**Data Fields:**

- Bytes 10–11: Pump speed in RPM, **big-endian** `uint16` (e.g. `04 65` = 0x0465 = 1125 RPM)
- Bytes 12–13 (V2 only): Pump power in Watts, **big-endian** `uint16` (e.g. `00 D9` = 0x00D9 = 217 W)
- Byte 12 (V1) / Byte 14 (V2): Data checksum (sum of bytes 10–11 / 10–13)

**Values (bytes 10–11):**

| Bytes 10–11 | RPM  | Notes                         |
|-------------|------|-------------------------------|
| `00 00`     | 0    | Pump stopped (transitioning)  |
| `04 65`     | 1125 | LOW Preset                    |
| `05 46`     | 1350 | MED Preset                    |
| `05 F5`     | 1525 | Manual adjustment (via DOWN)  |
| `05 DC`     | 1500 | —                             |
| `06 40`     | 1600 | HIGH Preset                   |
| `08 02`     | 2050 | Priming / Manual ON           |

**Notes:**

- Encoding is **big-endian** (most-significant byte first), unlike the little-endian convention used elsewhere in this protocol. This likely reflects the pump's own native encoding.
- Published to MQTT as `pool/{device_id}/pump/state` with JSON payload `{"speed_rpm": <value>, "power_watts": <value>}`.
- Decoded in code by `handle_pump_speed`; values stored in `pool_state.pump_speed` and `pool_state.pump_power_watts` (and their `_valid` flags).
- When buttons are pressed on the pump panel, [CMD `0x1B`](#0x1b--pump-button-activity-) bursts are emitted first; the next `0x3B` after the ~60 s interval reflects the newly committed speed.

---

### 0x3C — Light Resync Command ⚠️

Resynchronizes a light zone's light. Broadcast by the Touchscreen (`0x0050`); observed during light configuration sessions and color operations (one capture shows a zone-1 resync a few seconds before the zone's color-change rebroadcast).

**Pattern:** `02 00 50 FF FF 80 00 3C 0D 19`

**Examples:**

```
02 00 50 FF FF 80 00 3C 0D 19 00 00 03
                              ^^ Zone index (0x00 = Light 1)

02 00 50 FF FF 80 00 3C 0D 19 01 01 03
                              ^^ Zone index (0x01 = Light 2)
```

**Data Fields:**

- Byte 10: Zone index (`0x00` to `0x07` for zones 1-8, matching [CMD 0x06](#0x06--lighting-zone-configuration-))
- Byte 11: Data checksum (equals byte 10, the only payload byte)

**Notes:**

- ⚠️ Exactly what the resync does at the light hardware (e.g. a power-cycle color resync) is not yet confirmed; the zone-index reading of byte 10 is based on resyncs observed for zones 1 and 2.
- The Touchscreen does not check the source address: on Touchscreen firmware 2.8 it acts on this command sent from the Pool Controller ESP32's own address `0xAC1D` (`02 AC 1D FF FF 80 00 3C 0D 92`). Our firmware sends it from `0xAC1D`.
- Decoded in code by `handle_light_resync` — dispatched on the CMD byte alone (source-agnostic), log-only, no `pool_state` update. The firmware can also send it: multicolor light zones get a per-zone Resync button in Home Assistant.

---

### 0x41 — Heater Target State ⚠️

Unicast from the Touchscreen (`0x0050`) to All Heaters (`0x007F`), sent ~120 ms after every [0x1A Heater Toggle Command](#0x1a--heater-toggle-command-) the Touchscreen sends, and ~120 ms before the [0x18 Pump Speed Command](#0x18--pump-speed-command-). Byte 10 has always matched the state the accompanying toggle produced, i.e. the state the Touchscreen expects the heater to end up in. What it does is unknown: nothing has been seen acting on it. Handled in `message_decoder.c` (`handle_heater_target_state`) as a log-only message.

**Pattern:** `02 00 50 00 7F 80 00 41 0E A0`

**Examples:**

```
02 00 50 00 7F 80 00 41 0E A0 01 01 02 03   After a toggle that switched the heater on
02 00 50 00 7F 80 00 41 0E A0 00 01 01 03   After a toggle that switched the heater off
                              ^^ Heater state (0x00 = Off, 0x01 = On)
                                 ^^ Heater number? (0x01 in every observed frame)
                                    ^^ Data checksum (bytes 10 + 11)
```

**Data Fields:**

- Byte 10: Heater state — `0x00` = Off, `0x01` = On. Always the state the preceding `0x1A` produced
- Byte 11: `0x01` in every frame the Touchscreen has sent. Read as the heater number, by analogy with Heater 1/Heater 2, but no install with two heaters has been captured sending it ⚠️
- Byte 12: Data checksum (sum of bytes 10–11)

**Notes:**

- **An ICI gas heater ignores it.** On the install used for [0x1A](#0x1a--heater-toggle-command-), injected `0x41`s produced no `0x12` status and no change to the [Heater 1 State register](#heater-control-register-0xe6-slot-0x00-). That held for both state values, repeated frames, the heater on or off, and byte 11 = `0x02`. Another heater model may obey it as a set, or it may only announce the new state ⚠️
- **It does not drive the pool/spa valves**, as earlier revisions of this file claimed when it was named the Valve Actuator Command. Those actuators follow the [0x14](#0x14--mode-spapool-) mode broadcast. Injecting `0x41` moved no valve and clicked no relay.
- **Not tied to a mode change.** On another install (Genus heat pump, `0x0070`), each `0x1A` was followed by a `0x41` with no `0x14`/`0x15` on the bus.
- Sent only together with a `0x1A`, which is why a mode change carries it in one direction but not the other on a spa-heater install: only the switch that changes the heater needs one.

### 0xFD — Controller Day/Time/Clock ✅

Current time from the Touchscreen's (`0x0050`) internal clock. Broadcast periodically for device time synchronisation.

**Pattern:** `02 00 50 FF FF 80 00 FD 0F DC`

**Example:**

```
02 00 50 FF FF 80 00 FD 0F DC 39 08 05 46 03
                              ^^ Minutes (57)
                                 ^^ Hours (8)
                                    ^^ Day of Week (5)
                                       → 08:57 on Saturday
```

**Example (Minute rollover):**

```
02 00 50 FF FF 80 00 FD 0F DC 3B 08 05 48 03  → 05:08:59
02 00 50 FF FF 80 00 FD 0F DC 00 09 05 0E 03  → 05:09:00
```

**Data Fields:**

- Byte 10: Minutes (0–59)
- Byte 11: Hours (0–23, 24-hour format)
- Byte 12: Day of Week (`0` = Monday → `6` = Sunday)
- Byte 13: Data checksum (sum of bytes 10–12)

**Notes:**

- Used by connected devices (touchscreen, internet gateway) to maintain consistent time
- Appears to be sent every minute

---

## Appendix A: Register Dispatch Table

The register ID and slot together determine the message meaning. The slot distinguishes different data aspects of the same register. Used by the universal register message format ([0x38](#0x38--register-data-️)).

### Dispatch Table

| Register Range  | Slot   | Purpose                | Data Format                                      |
|-----------------|--------|------------------------|--------------------------------------------------|
| `0x00`–`0x07` ⚠️| `0x04` | Unknown                | 1-byte, only `0x00` observed — including on installs that have timers configured. Polled by the Internet Gateway in the same contiguous slot-`0x04` scan as the timers, and answered by the touchscreen. |
| `0x08`–`0x17`  | `0x04` | Timers 1–16            | start/stop time + days bitmask — read-only; writes ignored by controller (see [0x38 Timer Registers](#timer-registers-slot-0x04-️))   |
| `0x20`         | `0x03` | Active Favourite       | CMD `0x2A` value of the active favourite (`0x00`=Pool … `0x07`=Favourite 6); `0xFF` = none active — see note below |
| `0x21`–`0x28`  | `0x03` | Favourite Enable       | 1-byte flag (`0x01`=enabled, `0x00`=disabled). Maps to CMD `0x2A` values `0x00`–`0x07` in order. Pool (`0x21`) and Spa (`0x22`) follow the separate pool/spa modes setting (`0x64`): `0x01` with it on, `0x00` with it off. |
| `0x26`–`0x2D`  | `0x02` | Valve Configured       | 1-byte flag (`0x01`=valve zone configured, `0x00`=not configured). `0x26`=Valve 1 … `0x2D`=Valve 8 — see note below |
| `0x2C` ⚠️      | `0x01` | Heater Water Temperature | 2-byte `{temp °C, 0x00}`: the heater's own reading, answered by the heater — see note below |
| `0x30`         | `0x01` | Current Water Temperature | 2-byte `{temp °C, 0x00}` mirror of the controller's [0x16](#0x16--water-temperature-reading-) reading — see note below |
| `0x30` ⚠️      | `0x03` | Unknown                | 1-byte, only `0x00` observed. Polled by the Internet Gateway. Sits immediately before the Favourite Labels block, as `0x20` does the Enable block. |
| `0x31`–`0x38`  | `0x03` | Favourite Labels       | Null-terminated ASCII string. Maps to CMD `0x2A` values `0x00`–`0x07` in order. `0x31`=Pool, `0x32`=Spa, `0x33`–`0x38`=user Favourites 1–6. |
| `0x3A`         | `0x01` | Solar Setpoint         | 1-byte °C value — see note below                 |
| `0x64`         | `0x00` | Separate Pool/Spa Modes | 1-byte flag: the Touchscreen's "Use separate pool and spa modes" setting (`0x00`=No, `0x01`=Yes). Repeats ~every 8 minutes — see note below |
| `0x65`         | `0x00` | Mode                   | 1-byte Pool/Spa mode, same encoding as [0x14](#0x14--mode-spapool-) (`0x00`=Spa, `0x01`=Pool) — see note below |
| `0x6C`–`0x73`  | `0x02` | Channel Types          | 1-byte type code (see [0x0B](#0x0b--channel-status-) channel types)    |
| `0x7C`–`0x83`  | `0x02` | Channel Names          | Null-terminated ASCII string                     |
| `0x8C`–`0x93`  | `0x02` | Channel State          | 1-byte value (0=Off, 1=Auto, 2=On, 3=Low, 4=Med, 5=High) — same code space as [0x0B](#0x0b--channel-status-) Channel States; read-only, writes ignored by controller |
| `0x90`–`0x97`  | `0x01` | Light Zone Enabled     | 1-byte flag (`0x01`=zone configured, `0x00`=not configured) — see note below |
| `0xA0`–`0xA7`  | `0x01` | Light Zone Multicolor  | 1-byte flag (`0x00`=No, `0x01`=Yes)              |
| `0xAC`–`0xB3`  | `0x0D` | Channel Light Zone     | 1-byte 0-based light zone driven by the channel (`0x00`=Zone 1 … `0x07`=Zone 8), `0xFF` = not a light channel. `0xAC`=Channel 1 … `0xB3`=Channel 8. Repeats ~every 8 minutes — see note below |
| `0xB0`–`0xB7`  | `0x01` | Light Zone Name        | 1-byte preset name code (see [name codes table](#examples-by-register-type)) |
| `0xB8`–`0xB9` ⚠️| `0x0B` | Unknown               | 1-byte. `0x01` on most installs, but `0x00` on one (a Connect 10 with an ICI gas heater), in Pool and Spa alike. Answered by the Touchscreen, unlike the rest of slot `0x0B`. Repeats ~every 8 minutes, and polled by the Internet Gateway. |
| `0xBC`–`0xC3` ⚠️| `0x0D` | Unknown (per channel)  | 1-byte, one per channel (`0xBC`=Channel 1 … `0xC3`=Channel 8). `0x00` everywhere except `0xBE` = `0x01` on one install. Repeats ~every 8 minutes — see note below |
| `0xC0`–`0xC7`  | `0x01` | Light Zone State       | 1-byte value (0=Off, 1=Auto, 2=On)               |
| `0xC8` ⚠️      | `0x00` | Heater 1 Type          | 1-byte: `0x00`=none, `0x01`=Genus (Gas), `0x03`=Connect Inbuilt — see note below |
| `0xC9` ⚠️      | `0x00` | Unknown (Heater 1)     | 1-byte, only `0x00` observed. Not answered with no heater configured, or with Genus selected and no Genus heater on the bus |
| `0xCA` ⚠️      | `0x00` | Heater 1 Power Channel | 2-byte `{0x00, channel}`: 0-based index of the controller channel powering a Connect Inbuilt Heater 1. Answered only while Heater 1 is Connect Inbuilt — see note below |
| `0xCC`         | `0x00` | Heater 2 Configured    | 1-byte flag (`0x01`=second heater configured, `0x00`=not). Selects which heater trio the Touchscreen broadcasts — see note below |
| `0xCD` ⚠️      | `0x00` | Heater 2 Power Channel | 3-byte `{0x00, channel, 0x00}`: 0-based index of the controller channel powering Heater 2, `0xFF` = none assigned. Answered only while Heater 2 is configured — see note below |
| `0xD0`–`0xD7`  | `0x01` | Light Zone Color       | 1-byte color code — writable via CMD `0x3A`; one shared code space across light models, each model exposing a subset selected by register `0xF0` — full table in [Light Zone Color Control](#light-zone-color-control-register-0xd00xd7-slot-0x01-️) |
| `0xD0`–`0xD7`  | `0x02` | Valve Labels           | Null-terminated ASCII string. `0xD0`=Valve 1 … `0xD7`=Valve 8 — see note below |
| `0xD0`–`0xD1`  | `0x07` | Internet Gateway WiFi SSID / password | Unterminated ASCII string, written by the Touchscreen to the Gateway via CMD `0x3A` — see [Internet Gateway WiFi Credentials](#internet-gateway-wifi-credentials-register-0xd00xd1-slot-0x07-) |
| `0xE0`–`0xE7`  | `0x01` | Light Zone Active      | 1-byte binary (`0x00`=Inactive, `0x01`=Active)   |
| `0xE0`–`0xE7`  | `0x02` | Valve State            | 1-byte (`0x00`=Off, `0x01`=Auto, `0x02`=On), the state byte of the valve's [0x27](#0x27--valve-state-broadcast-) slot. `0xE0`=Valve 1 … `0xE7`=Valve 8 — see note below |
| `0xE0`         | `0x0B` | Cell Running Time (Chlorinator) | 4-byte little-endian hours (`84 09 00 00` = 2436 h), answered by the Viron Chlorinator — see note below |
| `0xE1`         | `0x0B` | Low Salt Cell Running Time (Chlorinator) | 4-byte little-endian hours (`3F 04 00 00` = 1087 h), answered by the Viron Chlorinator — see note below |
| `0xE2`         | `0x0B` | Lowest pH Measured (Chlorinator)  | 2-byte little-endian pH × 10 (`2A 00` = 4.2), answered by the Viron Chlorinator — see note below |
| `0xE3`         | `0x0B` | Highest pH Measured (Chlorinator) | 2-byte little-endian pH × 10 (`60 00` = 9.6), answered by the Viron Chlorinator — see note below |
| `0xE4`         | `0x0B` | Lowest ORP Measured (Chlorinator)  | 2-byte little-endian mV (`64 00` = 100 mV), answered by the Viron Chlorinator — see note below |
| `0xE5`         | `0x0B` | Highest ORP Measured (Chlorinator) | 2-byte little-endian mV (`41 03` = 833 mV), answered by the Viron Chlorinator — see note below |
| `0xE6`         | `0x00` | Heater State (Heater 1)   | 1-byte (`0x00`=Off, `0x01`=On)                |
| `0xE6`         | `0x0B` | Previous Day Cell Load (Chlorinator) | 1-byte % (`21` = 33%), answered by the Viron Chlorinator — see note below |
| `0xE7`         | `0x00` | Pool Temperature Setpoint (Heater 1) | 1-byte °C value                    |
| `0xE8`         | `0x00` | Spa Temperature Setpoint (Heater 1)  | 1-byte °C value                    |
| `0xE8`–`0xF7`  | `0x03` | Timer Configured       | 1-byte flag (`0x01`=timer configured, `0x00`=not configured). `0xE8`=Timer 1 … `0xF7`=Timer 16 — see note below |
| `0xE9`         | `0x00` | Heater 2 State         | 1-byte (`0x00`=Off, `0x01`=On) — writable via gateway CMD `0x3A`. See note below. |
| `0xE9` ⚠️      | `0x0B` | Unknown Countdown (Chlorinator) | 2-byte little-endian countdown + 2 unknown bytes (always `00 00`); 300 units = 1 minute — see note below |
| `0xEA`         | `0x00` | Heater 2 Pool Setpoint | 1-byte °C value — writable via gateway CMD `0x3A`. See note below. |
| `0xEA` ⚠️      | `0x0B` | Unknown (Chlorinator)  | 2-byte little-endian value + 2 unknown bytes (always `00 00`), answered by the Viron Chlorinator — see note below |
| `0xEB`         | `0x00` | Heater 2 Spa Setpoint  | 1-byte °C value — writable via gateway CMD `0x3A`. See note below.   |
| `0xEC` ⚠️       | `0x00` | Unknown                | Only `0x01` observed. Repeats ~every 8 minutes |
| `0xF0`         | `0x01` | Multicolor Light Type  | 1-byte system-wide light model index: `0x00`=SLX, `0x01`=Delta, `0xFF`=none selected — see note below |
| `0xF4`         | `0x01` | Channel Count          | 1-byte total number of channels in the system    |
| `0xF5`–`0xFC`  | `0x01` | Channel Category       | 1-byte category code (`0x01`=Pool equipment, `0x02`=Light, `0x03`=Controlled Heater Power, `0x05`=Secondary Heater) — see note below |
| `0xF8`–`0xFF` ⚠️| `0x03` | Unknown               | 1-byte, only `0x00` observed. Polled by the Internet Gateway in the same scan as Timer Configured. |

**Notes:**

- Register ranges can overlap (e.g., `0xD0`–`0xD7`) but are distinguished by the slot value
- The same slot value (e.g., `0x02`) can represent different data formats depending on the register
- Slot values appear to be context-dependent rather than globally defining a data type
- **`0x30`/slot `0x01` (Current Water Temperature) — confirmed ✅**: 2-byte payload `{temp, 0x00}` mirroring the water temperature the controller broadcasts via [0x16](#0x16--water-temperature-reading-) (same two bytes as that message's `{temp1, temp2}` payload). Tracks the controller's own sensor, not a heater's — observed reading 17°C while the heat pump's `0x16` said 18°C — and follows changes: a 16→17°C rise in the controller reading appeared in the next `0x30` broadcast ~23 s later. Polled by the Internet Gateway every cycle via [0x39](#0x39--register-read-request-) and also rebroadcast unsolicited by the touchscreen roughly every 2 minutes. On an install whose controller has no temperature sensor (its `0x16` reads `00 00`), the touchscreen never answers the Gateway's `0x30`/`0x01` polls.
- **`0x2C`/slot `0x01` (Heater Water Temperature) ⚠️**: the heater's own water temperature in °C, in the same `{temp, 0x00}` shape as the controller's `0x30`/slot `0x01`. Answered by the Genus Heater (`0x0070`), in reply to the Internet Gateway's [0x39](#0x39--register-read-request-) poll. In all four replies compared, it matched the heater's latest [0x16](#0x16--water-temperature-reading-) broadcast (18°C twice on one capture, 24°C twice on another), while the controller read 17°C and 21–22°C. Values from 17°C to 28°C have been seen. The second byte has only read `0x00`, and its meaning is unknown. Nothing answers this poll on the reference install. Whether other heater models answer it is untested. As it repeats the `0x16` reading only when polled, `0x16` remains the source of the heater's temperature.
- **`0x65` (Mode) — confirmed ✅**: the Pool/Spa mode, with the same encoding as the [0x14 Mode](#0x14--mode-spapool-) broadcast. On one install, each of ten broadcasts in the ~8-minute register cycle, captured over two days in both modes, matched the mode at the time. Read back with [0x39](#0x39--register-read-request-) either side of a [0x15](#0x15--mode-toggle-command-spapool-) switch, it went from `0x01` to `0x00` within 5 s of a switch to Spa. Earlier captures only saw `0x01`, because those installs were in Pool mode whenever it was broadcast. `0x14` is sent every ~60 s and on every change, so it remains the main source. The firmware reads `0x65` once at startup, so it knows the mode without waiting up to a minute for the next `0x14`, and the decoder takes the mode from either. Its neighbour `0x64`/slot `0x00` (Separate Pool/Spa Modes, below) stayed at `0x01` through every mode change. A sweep of 60 registers, read either side of a switch to Spa, found only `0x65` and the [Active Favourite](#appendix-a-register-dispatch-table) `0x20` changing with the mode.
- **`0x64`/slot `0x00` (Separate Pool/Spa Modes) — confirmed ✅**: the Touchscreen's "Use separate pool and spa modes" setting, answered by the Touchscreen. Read with [0x39](#0x39--register-read-request-) on the reference install, it was `0x01` with the setting on Yes and `0x00` with it on No. It is a setting, not the mode: it does not change on a Pool/Spa switch (the mode itself is [`0x65`](#appendix-a-register-dispatch-table)). Installs with Pool/Spa switching read `0x01`. One install without it reads `0x00`, and in three captures there it never broadcast [0x14 Mode](#0x14--mode-spapool-) or sent [0x15](#0x15--mode-toggle-command-spapool-). Whether setting `0x00` on its own stops the `0x14` broadcasts is untested. ⚠️
- **`0x3A` (Solar Setpoint) — confirmed ✅**: 1-byte solar temperature setpoint in °C. Confirmed by UI experiment: changing the solar setpoint to 23°C rebroadcast `3A 01 17`. Polled by the Internet Gateway every cycle via [0x39](#0x39--register-read-request-) (never appears in the touchscreen's spontaneous ~8-minute dump); on installs where the setting is untouched it reads the `0x19` (25°C) default. Setpoint changes are also announced via the dedicated [0x2D Solar Setpoint Broadcast](#0x2d--solar-setpoint-broadcast-).
- **`0xE9`/`0xEA`/`0xEB` (Heater 2 trio) — confirmed ✅**: Slot `0x00` holds the Heater 1 trio at `0xE6` (state), `0xE7` (Pool setpoint), `0xE8` (Spa setpoint), and `0xE9`/`0xEA`/`0xEB` are the analogous trio for the second heater: `0xE9` = state (`0x00`=Off, `0x01`=On), `0xEA` = Pool setpoint, `0xEB` = Spa setpoint (1-byte °C). All three are writable via the gateway register-write command (CMD `0x3A` / second-byte `0xB9`). `0xEA` was confirmed by UI capture — changing the setpoint in the UI sends a `0x3A` write to `0xEA`/slot `0x00` and the touchscreen rebroadcasts the new value via CMD `0x38` (observed 21°C `EA 00 15`, 22°C `EA 00 16`, 27°C `EA 00 1B`; the 27°C value matched the **H2** value in the heater's `0x0070` CMD `0x17` broadcast). `0xE9` and `0xEB` are confirmed as Heater 2 state and spa setpoint respectively. (On the test install the second heater is a heat pump; "Heater 2" is kept as the generic name since another install's second heater may be a different type.)
- **Mutually exclusive broadcast**: the touchscreen's periodic dump carries *either* the `E6/E7/E8` trio *or* the `E9/EA/EB` trio in slot `0x00`, never both. Which one is set by `0xCC` (Heater 2 Configured, below): while it is `0x01` the dump sends `0xCC` followed by the `E9/EA/EB` trio; while it is `0x00` it sends the `E6/E7/E8` trio. The Gateway can still poll either trio directly.
- **`0xCC`/slot `0x00` (Heater 2 Configured) — confirmed ✅**: 1-byte flag, `0x01` while a second heater is configured, `0x00` otherwise. Across three installs it reads `0x01` exactly when the channel list has a Secondary Heater channel (type `0xFB`, category `0x05`). Seen to change on the reference install: removing the second heater at the Touchscreen took it from `0x01` to `0x00` within seconds, and the channel's `0xFB` tuple left [0x0B](#0x0b--channel-status-) in the next cycle; with a second heater added on Channel 8 it read `0x01`. [0x26](#0x26--configuration-️) byte 10 stayed `0x01` through both changes. It is a plain flag rather than a type code like Heater 1's `0xC8`, as the Touchscreen only offers Connect Inbuilt for a second heater. `0xCD` belongs to the same heater: the dump sends it straight after `0xCC` = `0x01`, and it is never answered while `0xCC` = `0x00`.
- **`0xC8`/slot `0x00` (Heater 1 Type) ⚠️**: the type of the first heater as set at the Touchscreen: `0x00` = none, `0x01` = Genus (Gas), `0x03` = Connect Inbuilt. All three values were seen changing on the reference install as the setting was switched, and installs with a bus-controlled heater (a Genus heater at `0x0070`, a HiNRG gas heater at `0x0072`) read `0x01`. Whether it is a type code or a bitmask (bit 0 = heater configured, bit 1 = Connect Inbuilt) is unknown, as is whether it follows the heater type or the Touchscreen's separate control-mode setting ("Display and control (Genus and Connect Inbuilt)").
- **Heater channels**: a Connect Inbuilt heater takes a controller channel, whose power the controller switches: the Heater channel type `0xFD` with category `0x03` (Controlled Heater Power), and for a second heater the Secondary Heater type `0xFB` with category `0x05`. A Genus heater, or no heater, leaves the channel unused: on the reference install, switching Heater 1 to Genus or removing it took Channel 7 from `0xFD` to unused in [0x0B](#0x0b--channel-status-), and switching back to Connect Inbuilt restored it.
- **`0xCA` / `0xCD` (Heater 1 / Heater 2 Power Channel) ⚠️**: the controller channel each Connect Inbuilt heater is wired to, as a 0-based channel index in byte 11 (`0x00` = Channel 1 … `0x07` = Channel 8). `0xCA` is 2 bytes (`{0x00, channel}`) and `0xCD` is 3 bytes (`{0x00, channel, 0x00}`). The `0x00` bytes have only ever read `0x00`, and why Heater 2's register has a third byte is unknown. The channel byte matches the heater's channel in [0x0B](#0x0b--channel-status-) on every capture:

  | Install | Register | Value | Heater channel in `0x0B` |
  |---|---|---|---|
  | Reference (40+ captures) | `0xCA` | `00 06` | Channel 7, Heater (`0xFD`) |
  | Reference, second heater on Channel 8 | `0xCD` | `00 07 00` | Channel 8, Secondary Heater (`0xFB`) |
  | zagnuts | `0xCD` | `00 03 00` | Channel 4, Secondary Heater (`0xFB`) |
  | Reference, second heater configured with no channel | `0xCD` | `00 FF 00` | no `0xFB` channel |

  Both are answered only while their heater uses a channel: `0xCA` only while Heater 1 is Connect Inbuilt (not with Genus or no heater), and `0xCD` only while `0xCC` = `0x01`, since a second heater is always Connect Inbuilt. `0xFF` means a heater configured without a channel assigned yet. The channel has not yet been seen to change as a heater is moved to another channel.
- **Unanswered heater registers**: with no heater configured, or with Genus selected and no Genus heater on the bus, the Touchscreen stopped answering `0xC9`, `0xCA` and the `0xE6`–`0xEB` setpoint and state registers, though `0xC8` still answers. On installs with a bus-controlled heater, the heater itself can answer some of these (see [Non-Touchscreen Responders](#non-touchscreen-responders-️)).
- **`0xEB` default**: when the second heater isn't plumbed to spa, `0xEB` reads `0x0A` (10°C) — an unused default at the minimum setpoint rather than a live value.
- **`0xE0`–`0xE6`/slot `0x0B` (chlorinator statistics)**: a contiguous block of the chlorinator's own statistics, answered by the Viron Chlorinator (`0x0084`) in response to the Internet Gateway's [0x39](#0x39--register-read-request-) poll. All values are little-endian, at three widths:

  | Register | Width | Value | Unit |
  |----------|-------|-------|------|
  | `0xE0` | 4 bytes | Cell running time | hours |
  | `0xE1` | 4 bytes | Low salt cell running time | hours |
  | `0xE2` | 2 bytes | Lowest pH measured | pH × 10 |
  | `0xE3` | 2 bytes | Highest pH measured | pH × 10 |
  | `0xE4` | 2 bytes | Lowest ORP measured | mV |
  | `0xE5` | 2 bytes | Highest ORP measured | mV |
  | `0xE6` | 1 byte  | Previous day cell load | % |

  pH uses the same × 10 scaling as [0x1D](#0x1d--chlorinator-setpoint-️) and [0x1F](#0x1f--chlorinator-reading-). Matched against the chlorinator's own statistics on the zagnuts install: `84 09 00 00` = 2436 h, `3F 04 00 00` = 1087 h, `2A 00` = 4.2, `60 00` = 9.6, `64 00` = 100 mV, `41 03` = 833 mV and `21` = 33%, the values it reported for each field. Across an overnight capture the pH and ORP extremes stayed static. Both running-time counters ticked up by one hour during the morning pump run (`0xE0` 2436 → 2437, `0xE1` 1087 → 1088) and held still while the pump was off. `0xE6` changed once, from 33% to 41%, between 23:40 and 08:48 local time, which spans local midnight as a previous-day value should. The chlorinator has a Reset Statistics action, but how these registers respond to it has not been captured.
- **`0xE9`/slot `0x0B` — tentative ⚠️**: a 2-byte little-endian value followed by 2 bytes that have only ever read `00 00`. Answered by the Viron Chlorinator (`0x0084`) rather than the Touchscreen, in response to the Internet Gateway's [0x39](#0x39--register-read-request-) poll. The value is a linear countdown in units of 1/5 second — **300 units = 1 minute**. Measured across 13 consecutive reads in one capture: 12700 → 5500 over 24 minutes, a rate of 298 units/minute with a residual spread of only 275 units (55 s), which is the one-minute quantisation expected from a value the chlorinator refreshes once a minute. Extrapolating the zero-crossing and cross-referencing the Touchscreen clock ([0xFD](#0xfd--controller-daytimeclock-)) shows the countdown targeting a fixed wall-clock time (~10:45 in that capture). What it counts down *to* is unknown — that install's only configured timer runs 09:00–13:00 daily, so it is not the timer's stop time. A separate capture from the same install reads `00 00 00 00` at 15:36–15:40, outside the timer window, consistent with the counter only running while the equipment does. On the other install the Gateway polls this register every cycle but the chlorinator never answers it.
- **`0xEA`/slot `0x0B` — tentative ⚠️**: same payload shape and source as `0xE9`/slot `0x0B` above — a 2-byte little-endian value followed by 2 bytes that have only ever read `00 00`, answered by the Viron Chlorinator (`0x0084`) in response to the Gateway's [0x39](#0x39--register-read-request-) poll (`02 00 F0 FF FF 80 00 39 0E B7 EA 0B F5 03`). Two installs report different but entirely static values: `94 11 00 00` = 4500 (141 responses over ~18.5 hours) and `28 23 00 00` = 9000 (18 responses across three captures). It reads as a stored setting rather than a live measurement — 4500 would be a plausible salt level in ppm, but 9000 is high for the same units, so the meaning is unconfirmed. The Gateway polls it back-to-back with `0xE9` (~1.5 s apart, every cycle), but the two are not related as total and remaining: `0xEA` held at 9000 while `0xE9` swept 12700 → 0, including passing straight through 9000 with no effect.
- **`0x20` (Active Favourite) — confirmed ✅**: slot `0x03` is the Favourite slot, and `0x20` sits immediately before the Favourite Enable block (`0x21`–`0x28`). Reports which favourite is currently active, using the same value space as CMD [`0x2A`](#0x2a--favourite-control-command-): `0x00`=Pool, `0x01`=Spa, `0x02`–`0x07`=user Favourites 1–6; `0xFF` = no favourite active. The All Off/All Auto command values (`0x80`/`0x81`) never appear here — the controller does not remember them as states: All Off reports as `0x00` (it is implemented as Pool mode with all channels off; the accompanying [0x14 Mode](#0x14--mode-spapool-) broadcast also says Pool) and All Auto reports as `0xFF`. Broadcast ~1 s after a gateway-commanded activation ([0x2A](#0x2a--favourite-control-command-)), when an active favourite is knocked out by a manual channel change, and in the periodic ~8-minute register dump — but **not** when a favourite is activated at the touchscreen itself (the new value then only appears in the next dump). A [0x15 Mode Toggle](#0x15--mode-toggle-command-spapool-) counts as activating the Pool or Spa favourite: read back 5–10 s later, it set `0x20` to `0x01` on a switch to Spa and `0x00` on a switch to Pool. Switching the heater outside a mode change knocks the favourite out just as a channel change does: in Spa, an injected [0x1A heater toggle](#0x1a--heater-toggle-command-) that switched the heater off took `0x20` from `0x01` to `0xFF` (see `test/samples/active_favourite.txt`).
- **`0x21`–`0x28` / `0x31`–`0x38` (Favourite Enable / Labels)**: not in the Touchscreen's periodic dump, and not sent when a favourite is enabled or disabled at the Touchscreen. With no Gateway polling them, only a [0x39](#0x39--register-read-request-) read picks up the change.
- **`0xF0` (Multicolor Light Type) — confirmed ✅**: system-wide multicolor light model selection from the touchscreen's light setup. Confirmed by UI experiment: setting the light type to SLX multicolor rebroadcasts `0x00`, Delta rebroadcasts `0x01`, and with no multicolor light configured the register reads `0xFF` (none selected — same sentinel convention as Active Favourite `0x20`). A single global register, not per-zone (no `0xF1`–`0xF3` siblings exist, and the Gateway's periodic polling requests `0xF0` only), sitting at the front of the slot-`0x01` system-config block (`0xF4` channel count, `0xF5`–`0xFC` channel categories). Only the SLX and Delta indexes have been mapped; other models in the setup list presumably take further values. The selected model determines which subset of the shared color code table applies to the Light Zone Color registers and [CMD 0x07](#0x07--lighting-zone-color-broadcast-️) — full table in [Light Zone Color Control](#light-zone-color-control-register-0xd00xd7-slot-0x01-️).
- **Light zone families — 8 zones confirmed ✅**: the six slot-`0x01` per-zone blocks (`0x90` enabled, `0xA0` multicolor, `0xB0` name, `0xC0` state, `0xD0` color, `0xE0` active) each span 8 zones. An install with more than four light zones exercises the upper half: its Touchscreen reports `0xC4`–`0xC7` (state, all `0x00`) and `0xD4`–`0xD7` (color, all `0x05`) for zones 5–8, and its Internet Gateway polls the upper-half siblings `0x96`, `0xA5` and `0xB5`–`0xB7` via [0x39](#0x39--register-read-request-) in the same cycle as the lower four. Responses to those enabled/multicolor/name polls have not themselves been captured yet, so only the state and color blocks are directly confirmed across zones 5–8.
- **`0x26`–`0x2D` (Valve Configured) — confirmed ✅**: per-valve-zone counterpart of Light Zone Enabled (`0x90`–`0x97`), matching the configured flag of each slot in the [0x27 Valve State Broadcast](#0x27--valve-state-broadcast-). Every install with no valve zones reads `0x00` for all eight. On an install with only Valve 1 configured, `0x26` reads `0x01` and `0x27` reads `0x00`; with both configured, `0x26` and `0x27` both read `0x01`. In the capture where the second valve was configured, both were rebroadcast as `0x01` about 60 s later, in the same burst as the Valve Labels (`0xD0`–`0xD7`, slot `0x02`). The block is 8 registers wide, and the Internet Gateway polls all eight, but CMD `0x27` only ever carries two slots, so `0x28`–`0x2D` (Valves 3–8) have only been seen as `0x00`. `0x26`–`0x28` overlap the slot-`0x03` Favourite Enable range and are told apart by slot as usual.
- **`0xE8`–`0xF7` / slot `0x03` (Timer Configured) — confirmed ✅**: one flag per timer, the counterpart of the [Timer Registers](#timer-registers-slot-0x04-️) (`0x08`–`0x17`, slot `0x04`) in the same order: `0x01` while the timer is configured, `0x00` when it is not. Across installs it reads `0x01` for exactly the timers with a non-zero schedule, including a gap (Timers 1 and 3 configured, `0xE8`=`0x01`, `0xE9`=`0x00`, `0xEA`=`0x01`). Confirmed by experiment: with Timer 1 configured a `0x39` read of `0xE8` returned `0x01`; after disabling Timer 1 at the Touchscreen it returned `0x00`, and Timer 1's schedule (`0x08`/`0x04`) read back as all zeros. The Touchscreen's periodic dump only includes the configured timers; the Internet Gateway polls the whole `0xE8`–`0xFF` block and gets `0x00` for the rest. The flag says nothing about which outputs a timer drives: timers that switch different channels both read `0x01`. Overlaps the slot-`0x00` heater registers (`0xE8`–`0xEB`), told apart by slot as usual.
- **`0xE0`–`0xE7` / slot `0x02` (Valve State) — confirmed ✅**: one register per valve zone, holding the same Off/Auto/On value as the state byte of that valve's slot in the [0x27 Valve State Broadcast](#0x27--valve-state-broadcast-). Confirmed by experiment on the reference install with two valve zones, reading `0xE0` and `0xE1` after each change at the Touchscreen: both Off read `00`/`00`; Valve 1 Auto `01`/`00`; Valve 1 On `02`/`00`; Valve 2 On `02`/`02`; Valve 1 Off (Valve 2 already Off) `00`. Each register changed as soon as its own valve did, and only for that valve. The Touchscreen answers all eight even while no valve zone is configured, and the value is not cleared then: installs with no valves read `01`/`01` (zagnuts, ninkasi, skymuster, and the reference install in rounds 1–4) or `00`/`00`, and on the reference install `0xE1` once changed from `00` to `01` while no valve was configured. Whether a configured valve keeps its state when it is unconfigured has not been tested. CMD `0x27` only ever carries two slots, so `0xE2`–`0xE7` (Valves 3–8) have only been seen as `0x00`. Overlaps the slot-`0x01` Light Zone Active range (`0xE0`–`0xE7`), told apart by slot as usual.
- **`0xD0`–`0xD7` / slot `0x02` (Valve Labels)**: an 8-register block, the same width as Valve Configured (`0x26`–`0x2D`). The Internet Gateway polls exactly `0xD0`–`0xD7` (never `0xCF` or `0xD8`) and the Touchscreen answers all eight on every install. `0xD0`/`0xD1` always hold a label, even with no valve zones configured: the defaults `Valve 1`/`Valve 2`, or the user's names. `0xD2`–`0xD7` have only ever returned a single `0x00` byte, read as an empty string for Valves 3–8. No capture has a non-empty one, and CMD `0x27` only ever carries two slots. Not in the Touchscreen's periodic dump, but sent once after a label is edited at the Touchscreen: renaming a valve in Setup broadcast `0xD0`/`0xD1` about a minute later, appended to the per-minute status block, after Valve Configured (`0x26`/`0x27`).
- **`0x90`–`0x97` (Light Zone Enabled)**: 1-byte flag reporting whether the light zone is configured in the controller: `0x01` = configured/present, `0x00` = not configured. Sits in the same slot-`0x01` per-zone register family as the other light-zone blocks (`0xA0` multicolor, `0xB0` name, `0xC0` state, `0xD0` color, `0xE0` active). Enabled zones are rebroadcast regularly; disabled zones are only broadcast at startup or after a configuration change. `0x90`–`0x93` overlaps the slot-`0x02` Channel State range — distinguished by slot as usual.
- **`0xAC`–`0xB3` / slot `0x0D` (Channel Light Zone) — confirmed ✅**: one register per controller channel (`0xAC` = Channel 1 … `0xB3` = Channel 8) holding the 0-based light zone that channel drives, or `0xFF` for a channel that is not a light. Every Light Zone channel (type `0xFE`) maps to a zone and every other channel reads `0xFF`, matching Light Zone Enabled (`0x90`–`0x97`) on two installs:

  | Install | Light channels (type `0xFE`) | Zones enabled | `0xAC`–`0xB3` |
  |---|---|---|---|
  | Reference | Channels 3, 4 | 1, 2 | `FF FF 00 01 FF FF FF FF` |
  | zagnuts | Channel 3 (Channel 4 is Secondary Heater `0xFB`) | 1 | `FF FF 00 FF FF FF FF FF` |

  Static across ~430 dumps on each install. `0xB0`–`0xB3` overlaps the slot-`0x01` Light Zone Name range — distinguished by slot as usual.
- **`0xBC`–`0xC3` / slot `0x0D` (Unknown, per channel) ⚠️**: the 8-register block right after Channel Light Zone, so probably also one register per channel (`0xBC` = Channel 1 … `0xC3` = Channel 8). It reads `0x00` for every channel except `0xBE` (Channel 3) = `0x01` on zagnuts. Both installs have a multicolor light (`0xA0` = `0x01`) on Channel 3 with the same Multicolor Light Type (`0xF0` = `0x00`), and the reference install reads `0x00` for its multicolor lights on Channels 3 and 4, so it is not a multicolor flag.
- **`0xF5`–`0xFC` (Channel Category) — confirmed ✅**: per-channel category code following the Channel Count register (`0xF4`): `0xF5` = Channel 1, `0xF6` = Channel 2, … `0xFC` = Channel 8. Values: `0x01` = Pool equipment, `0x02` = Light, `0x03` = Controlled Heater Power, `0x05` = Secondary Heater. `0x03` goes with the Heater channel type (`0xFD`) and `0x05` with the Secondary Heater channel type (`0xFB`): two installs with a Secondary Heater channel (one on Channel 4, one on Channel 8) both report `0x05` for it. `0x04` has not been observed. Registers for unused channels are not broadcast. This is a coarser classification than the per-channel [Channel Type](#0x0b--channel-status-) codes at `0x6C`–`0x73`.

### Examples by Register Type

**Channel Type Configuration (`0x6C`–`0x73`, Slot `0x02`):**

```
02 00 50 FF FF 80 00 38 0F 17 6C 02 01 6F 03
                              ^^ Channel 1 (0x6C)
                                 ^^ Slot 0x02 (Type)
                                    ^^ Type code: 0x01 = Filter
```

**Channel Name (`0x7C`–`0x83`, Slot `0x02`):**

```
02 00 50 FF FF 80 00 38 15 1D 7C 02 46 69 6C 74 65 72 00 E4 03
                              ^^ Channel 1 (0x7C)
                                 ^^ Slot 0x02 (Name)
                                    F  i  l  t  e  r  \0
```

**Channel State (`0x8C`–`0x93`, Slot `0x02`):**

```
02 00 50 FF FF 80 00 38 0F 17 8C 02 02 90 03
                              ^^ Channel 1 (0x8C)
                                 ^^ Slot 0x02 (State)
                                    ^^ Value: 0x02 = On

02 00 50 FF FF 80 00 38 0F 17 8C 02 05 93 03
                                    ^^ Value: 0x05 = On, High Speed (multi-speed channel)
```

State values: `0x00` = Off, `0x01` = Auto, `0x02` = On, `0x03` = On/Low, `0x04` = On/Medium, `0x05` = On/High.
Identical to the [0x0B Channel States](#0x0b--channel-status-) code space — a channel driving a multi-speed pump reports `0x03`–`0x05` here in place of the plain `0x02`.

> Read-only — write commands (`0x3A`) targeting these registers are silently ignored.

**Channel Category (`0xF5`–`0xFC`, Slot `0x01`):**

```
02 00 50 FF FF 80 00 38 0F 17 F7 01 02 FA 03
                              ^^ Channel 3 (0xF7)
                                 ^^ Slot 0x01 (Category)
                                    ^^ Category: 0x02 = Light
```

Category codes: `0x01` = Pool equipment, `0x02` = Light, `0x03` = Controlled Heater Power, `0x05` = Secondary Heater. Registers for unused channels are not broadcast.

**Light Zone Enabled (`0x90`–`0x97`, Slot `0x01`):**

```
02 00 50 FF FF 80 00 38 0F 17 90 01 01 92 03
                              ^^ Light Zone 1 (0x90)
                                 ^^ Slot 0x01 (Enabled)
                                    ^^ Value: 0x01 = zone configured

02 00 50 FF FF 80 00 38 0F 17 92 01 00 93 03
                              ^^ Light Zone 3 (0x92)
                                 ^^ Slot 0x01 (Enabled)
                                    ^^ Value: 0x00 = zone not configured
```

Configured zones are rebroadcast regularly; unconfigured zones are only broadcast at startup or after a configuration change.

**Light Zone State (`0xC0`–`0xC7`, Slot `0x01`):**

```
02 00 50 FF FF 80 00 38 0F 17 C0 01 02 C3 03
                              ^^ Light Zone 1 (0xC0)
                                 ^^ Slot 0x01 (State)
                                    ^^ Value: 0x02 = On
```

**Light Zone Multicolor Capability (`0xA0`–`0xA7`, Slot `0x01`):**

```
02 00 50 FF FF 80 00 38 0F 17 A0 01 01 A2 03
                              ^^ Light Zone 1 (0xA0)
                                 ^^ Slot 0x01 (Multicolor)
                                    ^^ Value: 0x01 = Multicolor capable

02 00 50 FF FF 80 00 38 0F 17 A1 01 00 A2 03
                              ^^ Light Zone 2 (0xA1)
                                 ^^ Slot 0x01 (Multicolor)
                                    ^^ Value: 0x00 = Not multicolor capable
```

**Light Zone Name (`0xB0`–`0xB7`, Slot `0x01`):**

```
02 00 50 FF FF 80 00 38 0F 17 B0 01 00 B1 03
                              ^^ Light Zone 1 (0xB0)
                                 ^^ Slot 0x01 (Name)
                                    ^^ Name code: 0x00 = Pool
```

**Light Zone Name Codes:**

| Code   | Name       |
|--------|------------|
| `0x00` | Pool       |
| `0x01` | Spa        |
| `0x02` | Pool & Spa |
| `0x03` | Waterfall 1|
| `0x04` | Waterfall 2|
| `0x05` | Waterfall 3|

**Light Zone Color (`0xD0`–`0xD7`, Slot `0x01`):**

```
02 00 50 FF FF 80 00 38 0F 17 D0 01 05 D6 03
                              ^^ Light Zone 1 (0xD0)
                                 ^^ Slot 0x01 (Color)
                                    ^^ Color code: 0x05 = Blue
```

**Valve Label (`0xD0`–`0xD7`, Slot `0x02`):**

```
02 00 50 FF FF 80 00 38 16 1E D0 02 56 61 6C 76 65 20 31 00 21 03
                              ^^ Valve 1 (0xD0) - same register as Light Zone 1!
                                 ^^ Slot 0x02 (Label)
                                    V  a  l  v  e     1  \0

02 00 50 FF FF 80 00 38 0F 17 D2 02 00 D4 03
                              ^^ Valve 3 (0xD2)
                                    ^^ Empty string (all of 0xD2–0xD7 read this way)
```

**Note:** Register `0xD0` serves dual purpose:
- With slot `0x01`: Light zone 1 color (numeric)
- With slot `0x02`: Valve 1 label (text)

**Light Zone Active (`0xE0`–`0xE7`, Slot `0x01`):**

```
02 00 50 FF FF 80 00 38 0F 17 E0 01 01 E2 03
                              ^^ Light Zone 1 (0xE0)
                                 ^^ Slot 0x01 (Active flag)
                                    ^^ Value: 0x01 = Active
```

### Register ID Mappings

**Channels:**

| Register | Channel | Type (`0x02`) | Name (`0x02`) | State (`0x02`) |
|----------|---------|---------------|---------------|----------------|
| `0x6C`   | 1       | ✅            | —             | —              |
| `0x6D`   | 2       | ✅            | —             | —              |
| …        | …       | ✅            | —             | —              |
| `0x73`   | 8       | ✅            | —             | —              |
| `0x7C`   | 1       | —             | ✅            | —              |
| …        | …       | —             | ✅            | —              |
| `0x83`   | 8       | —             | ✅            | —              |
| `0x8C`   | 1       | —             | —             | ✅ read-only   |
| `0x8D`   | 2       | —             | —             | ✅ read-only   |
| …        | …       | —             | —             | ✅ read-only   |
| `0x93`   | 8       | —             | —             | ✅ read-only   |

> Channel state is **read-only** via the register system. To change channel state, use the [Channel Toggle Command (0x10)](#0x10--channel-toggle-command-).

Channel Category (`0xF5`–`0xFC`, slot `0x01`): `0xF5` = Channel 1, `0xF6` = Channel 2, … `0xFC` = Channel 8.

**Lighting Zones:**

- Multicolor (`0xA0`–`0xA7`): `0xA0` = Zone 1, `0xA1` = Zone 2, etc.
- Name (`0xB0`–`0xB7`): `0xB0` = Zone 1, `0xB1` = Zone 2, etc.
- State (`0xC0`–`0xC7`): `0xC0` = Zone 1, `0xC1` = Zone 2, etc.
- Color (`0xD0`–`0xD7`): `0xD0` = Zone 1, `0xD1` = Zone 2, etc.
- Active (`0xE0`–`0xE7`): `0xE0` = Zone 1, `0xE1` = Zone 2, etc.

### Implementation

The firmware routes `0x38` register messages through the `REGISTER_HANDLERS` table in `message_decoder.c`. Each entry is `{reg_start, reg_end, slot, handler, name}`. The current table, in code order, with the `REG_ID_*` constants from `message_decoder.h` resolved to hex:

```c
static const register_handler_t REGISTER_HANDLERS[] = {
    {0x08, 0x17, 0x04, handle_timer,                   "Timer"},
    {0xE8, 0xF7, 0x03, handle_timer_configured,        "Timer Configured"},

    {0x6C, 0x73, 0x02, handle_channel_type,            "Channel Type"},
    {0x7C, 0x83, 0x02, handle_channel_name,            "Channel Name"},
    {0x8C, 0x93, 0x02, handle_channel_state,           "Channel State"},
    {0xAC, 0xB3, 0x0D, handle_channel_light_zone,      "Channel Light Zone"},

    {0x90, 0x97, 0x01, handle_light_zone_enabled,      "Light Zone Enabled"},
    {0xA0, 0xA7, 0x01, handle_light_zone_multicolor,   "Light Zone Multicolor"},
    {0xB0, 0xB7, 0x01, handle_light_zone_name,         "Light Zone Name"},
    {0xC0, 0xC7, 0x01, handle_light_zone_state,        "Light Zone State"},
    {0xD0, 0xD7, 0x01, handle_light_zone_color,        "Light Zone Color"},
    {0xE0, 0xE7, 0x01, handle_light_zone_active,       "Light Zone Active"},

    {0xD0, 0xD7, 0x02, handle_valve_label,             "Valve Label"},
    {0x26, 0x2D, 0x02, handle_valve_configured,        "Valve Configured"},
    {0xE0, 0xE7, 0x02, handle_valve_state_register,    "Valve State"},

    {0x20, 0x20, 0x03, handle_active_favourite,        "Active Favourite"},
    {0x21, 0x28, 0x03, handle_favourite_enable,        "Favourite Enable"},
    {0x30, 0x30, 0x01, handle_water_temp_register,     "Water Temperature"},
    {0x31, 0x38, 0x03, handle_favourite_label,         "Favourite Label"},
    {0x3A, 0x3A, 0x01, handle_solar_setpoint,          "Solar Setpoint"},
    {0x64, 0x64, 0x00, handle_separate_pool_spa_modes, "Separate Pool/Spa Modes"},
    {0x65, 0x65, 0x00, handle_mode_register,           "Mode"},

    {0xE6, 0xE6, 0x00, handle_heater1_state,           "Heater 1 State"},
    {0xE7, 0xE8, 0x00, handle_temp_setpoint,           "Heater 1 Setpoint"},
    {0xE9, 0xE9, 0x00, handle_heater2_state,           "Heater 2 State"},
    {0xC8, 0xC8, 0x00, handle_heater1_type,            "Heater 1 Type"},
    {0xCC, 0xCC, 0x00, handle_heater2_configured,      "Heater 2 Configured"},
    {0xCA, 0xCA, 0x00, handle_heater_power_channel,    "Heater 1 Power Channel"},
    {0xCD, 0xCD, 0x00, handle_heater_power_channel,    "Heater 2 Power Channel"},
    {0xEA, 0xEB, 0x00, handle_temp_setpoint,           "Heater 2 Setpoint"},

    {0xE0, 0xE0, 0x0B, handle_chlor_statistic,         "Cell Running Time"},
    {0xE1, 0xE1, 0x0B, handle_chlor_statistic,         "Low Salt Cell Running Time"},
    {0xE2, 0xE2, 0x0B, handle_chlor_statistic,         "Lowest pH Measured"},
    {0xE3, 0xE3, 0x0B, handle_chlor_statistic,         "Highest pH Measured"},
    {0xE4, 0xE4, 0x0B, handle_chlor_statistic,         "Lowest ORP Measured"},
    {0xE5, 0xE5, 0x0B, handle_chlor_statistic,         "Highest ORP Measured"},
    {0xE6, 0xE6, 0x0B, handle_chlor_statistic,         "Previous Day Cell Load"},
    {0xE9, 0xE9, 0x0B, handle_chlor_unknown_countdown, "Unknown Countdown"},
    {0xEA, 0xEA, 0x0B, handle_chlor_unknown_value,     "Unknown Value"},

    {0xF0, 0xF0, 0x01, handle_multicolor_light_type,   "Multicolor Light Type"},
    {0xF4, 0xF4, 0x01, handle_channel_count,           "Channel Count"},
    {0xF5, 0xFC, 0x01, handle_channel_category,        "Channel Category"},
};
```

The dispatcher:

1. Receives a frame the framer has already validated (header checksum, frame type, length, END byte, data checksum)
2. Extracts the register ID (byte 10) and slot (byte 11)
3. Looks up the first entry whose register range and slot both match. No two entries overlap once the slot is taken into account, so the order does not matter
4. Routes to that handler, or logs `Unhandled register` with the full payload. ⚠️ Unknown rows of the [dispatch table](#dispatch-table) have no entry and end up here

The [0x39 read request](#0x39--register-read-request-) handler uses the same table to name the register being requested (e.g. `Channel Name 1`), falling back to `0xRR/0xSS` for registers with no entry.

---

## Implementation Notes

### Message Validation

All messages should be validated before processing. This is the order `framing.c` uses. On any failure it drops one byte and scans forward for the next `0x02`:

1. **Start byte:** Must be `0x02`
2. **Header checksum:** Byte 9 must equal `sum(bytes 0–8) & 0xFF`. Checking this before anything else in the header means a corrupt LENGTH byte is only trusted if the checksum happens to match as well
3. **Frame type:** Bytes 5–6 must be `80 00` (frame with data) or `00 00` (frame with no data) — see [Frame Types](#frame-types)
4. **Length:** Exactly `0x0B` (11) for a frame with no data; at least `0x0C` (12) for a frame with data
5. **End byte:** Byte `LENGTH − 1` must be `0x03`
6. **Data checksum** (frames with data only): Byte `LENGTH − 2` must equal the sum of bytes 10 to `LENGTH − 3`, masked to 8 bits

`0x02` and `0x03` are not escaped inside frames, so either can appear in the header or payload (e.g. a temperature of 2°C or 3°C, or a checksum of `0x03`). A parser must find the END byte from LENGTH rather than by scanning for `0x03`, and a stray `0x02` mid-frame is only treated as a start byte after the frame it sits in has failed validation.

### Thread Safety

When implementing a decoder:

- Protect shared state with mutexes/semaphores
- Use snapshots for publishing to avoid holding locks during I/O
- Validate all array indices before access

### UART Configuration

The Connect 10 bus uses:

- **Baud rate:** 9600
- **Data bits:** 8
- **Parity:** None
- **Stop bits:** 1
- **TX inversion:** May be required depending on interface hardware

## Example: Complete Message Decode

```
02 00 50 FF FF 80 00 14 0D F1 01 01 03
^^ Start byte
   ^^^^^  Source: 0x0050 (Touchscreen)
         ^^^^^  Destination: 0xFFFF (Broadcast)
               ^^^^^  Frame type: 80 00 (frame with data)
                     ^^^^^^^^  Command: Mode message pattern
                              ^^ Data: 0x01 = Pool mode
                                 ^^ Checksum: 0x01 (sum of byte 10)
                                    ^^ End byte
```

**Decoded:** Touchscreen broadcasts Pool mode to all devices.
