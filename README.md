# Pool Controller

  [![Build](https://github.com/marklynch/pool-controller-code/actions/workflows/build.yml/badge.svg)](https://github.com/marklynch/pool-controller-code/actions/workflows/build.yml
  )
  [![OpenSSF Scorecard](https://api.scorecard.dev/projects/github.com/marklynch/pool-controller-code/badge)](https://scorecard.dev/viewer/?uri=github.com/marklynch/pool-controller-code)
  [![Release](https://img.shields.io/github/v/release/marklynch/pool-controller-code)](https://github.com/marklynch/pool-controller-code/releases)
  [![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
  [![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.5.5+-red)](https://github.com/espressif/esp-idf)
  [![Platform](https://img.shields.io/badge/platform-ESP32--C6-blue)](https://core-electronics.com.au/esp32-c6-mini-development-board-wifi6-bluetooth5.html)

Code to listen on and control a Connect 10 pool controller.  I created it as a learning project and happy to collaborate with people who find it useful.
This has been created by listening to the communications on the control bus, and decoding the instructions by trial and error.

An ESP32-C6 daisy-chains into the Connect 10's RJ12 bus, decodes the traffic, and bridges it to Home Assistant over MQTT — giving you the pool's state and controls alongside the rest of your home automation.

**Note** this is **not an official product** and does not come with support or any warranty and it is NOT connected to or supported by Fluidra.

## Contents

- [What It Does](#what-it-does)
- [Hardware](#hardware)
- [Setup](#setup) — connect, provision WiFi, connect Home Assistant
- [Filter Pump Speed](#filter-pump-speed)
- [Power and Energy Monitoring](#power-and-energy-monitoring)
- [Web Interface](#web-interface)
- [Usage Reporting](#usage-reporting) — what the anonymous daily report contains, and how to turn it off
- [Bus Debugging](#bus-debugging) — TCP port, decoder testing, message counters
- [Architecture](#architecture)
- [Development](#development) — building, tests, releases, website
- [Related Documentation](#related-documentation)

## What It Does

Tested as working:

**Reads from the bus**
- Water temperature ✅
- Channel, light and heater configuration ✅
- Timers ✅
- ORP/pH settings ✅
- Config/state for the Internet Gateway ✅
- Touchscreen and Internet Gateway firmware versions ✅
- Pump speed and power from a Viron XT variable-speed pump ✅
- Auto-requests missing timer and light config when the Internet Gateway is absent ✅

**Controls**
- Lights — state, colour, zone name, multicolor capability ✅
- Channels — toggle On/Auto/Off ✅
- Filter pump — set the speed directly, without stepping through the toggle cycle ✅
- Heater on/off ✅
- Temperature set points for pool and spa ✅
- Pool/Spa mode ✅
- Valves ✅

**Beyond the bus**
- Home Assistant integration over MQTT, with auto-discovery ✅
- [Power and energy tracking](#power-and-energy-monitoring) per channel, for Home Assistant's Energy dashboard ✅
- Over-the-air firmware updates from GitHub releases ✅

## Hardware

1. [Controller code (this repo)](https://github.com/marklynch/pool-controller-code)
2. [Circuit and PCB design](https://github.com/marklynch/pool-controller-pcb)
3. ESP32-C6 - It's been designed around the [Waveshare ESP32-C6 Mini Development Board ](https://core-electronics.com.au/esp32-c6-mini-development-board-wifi6-bluetooth5.html)
4. [Case for Pool Controller](https://github.com/marklynch/pool-controller-case)

The assembled device has three connectors:

- **2 × RJ12 sockets** — for the pool control bus. Use a standard flat RJ12 cable to connect either socket to your Connect 10 system; this also powers the device. The two sockets are wired in parallel, so the second one can be used to daisy-chain another device (e.g. another controller, gateway, or accessory) on the same bus.
- **1 × USB-C socket** — for manually flashing firmware and serial monitoring from a computer. It is **not** required for normal operation.

## Setup

### 1. Connect and power the device

If the device hasn't been flashed yet, the quickest route is the [web installer](https://poolcontrol.io/install/) — plug the board into a computer over USB-C and flash the latest release from Chrome or Edge, no toolchain needed. After that, updates arrive over-the-air.

Then plug a flat RJ12 cable from the Connect 10 into either RJ12 socket. This both connects the device to the pool bus and powers it. Wait for the LED to turn **purple**, which means it's in provisioning mode and ready for WiFi setup.

### 2. Provision WiFi

1. When the LED is **purple**, the device is in provisioning mode.
2. On your phone, connect to the WiFi network named **`POOL_AABBCC`** (e.g. `POOL_A1B2C3`) — the `AABBCC` suffix is the last 3 bytes of the device's MAC address, unique to each device. The password is **`poolsetup`**.
3. In your phone's browser navigate to **http://192.168.4.1** and choose your WiFi network, enter its password, and choose a [device password](#device-password).
4. The device will save the credentials to the device and restart. The LED will turn white then green once connected.

Once on your network the device is accessible at **`http://poolcontrol-AABBCC.local`** — the same `AABBCC` suffix as the AP you provisioned through, so `POOL_A1B2C3` becomes `http://poolcontrol-A1B2C3.local`. That hostname is used throughout the rest of this document.

**Note:** If the wrong password is entered the device will retry for about 30 seconds then return to provisioning mode.

**Note:** To re-provision, change the network on the **WiFi** page, or erase the flash ("Erase Flash Memory from device" in your IDE) to clear the saved credentials.

#### Device password

The device password protects the settings, firmware updates and the debug log. The dashboard, `/status` and Home Assistant work without it.

- **New device:** you choose it along with the WiFi network.
- **Device updated from a version without one:** the dashboard asks you to set it. Everything keeps running until you do, but the settings pages can't be used. Set it soon after updating, since anyone on your network could set it first.
- **Changing it or signing out:** on the **Device** page. A login lasts 30 days in each browser.
- **Forgotten it:** connect the device to a computer over USB and erase its saved settings. This keeps the firmware but clears everything else, including the WiFi and MQTT settings, so you set the device up again afterwards:

  ```bash
  esptool.py --chip esp32c6 erase_region 0x9000 0x6000
  ```

The web UI uses plain HTTP, so use a password you don't use anywhere else.

**Scripts** log in once and send the cookie with later requests:

```bash
curl -c cookies.txt -H 'Content-Type: application/json' -d '{"password":"..."}' http://poolcontrol-AABBCC.local/login
curl -b cookies.txt -X POST http://poolcontrol-AABBCC.local/reboot
```

### 3. Connect Home Assistant

Home Assistant is the main interface to the device. Point it at your MQTT broker:

1. Browse to **`http://poolcontrol-AABBCC.local/mqtt_config`**.
2. Tick **Enable MQTT**, then fill in **Broker Host/IP** and **Port** (1883 unless you've changed it). **Username** and **Password** are optional — leave them empty if your broker doesn't require them. An empty password keeps the saved one, unless you change the broker or port, which clears it.
3. Save. The LED turns **green** once the broker connects.

The device publishes Home Assistant MQTT discovery configs on every connect, so the entities appear by themselves — no YAML. You'll get the pool's temperatures, channels, lights, heaters, valves and chlorinator readings, plus buttons for reboot, firmware update and entity reset.

The device also reports on its own health, in the **Diagnostic** section of the device page:

| Entity | What it shows |
|--------|---------------|
| **System: Last Boot** | When the device last started, shown as e.g. "3 days ago". Appears once the device has the time from NTP |
| **System: WiFi Signal** | The signal strength of the WiFi connection, in dBm |
| **System: Free Heap** | Free memory, in KiB |
| **System: Min Free Heap** | The lowest free memory since boot. One that keeps falling over days points to a memory leak |

The signal and memory figures are updated every 5 minutes. With them in Home Assistant you can graph their history, or set up an alert on an unexpected reboot or a weak signal.

Two things are worth doing next:

- Enter wattages for your equipment so the power and energy sensors come to life — see [Power and Energy Monitoring](#power-and-energy-monitoring).
- Check the **Firmware** update entity, which offers over-the-air updates straight from GitHub releases — see [OTA_UPDATE.md](OTA_UPDATE.md).

### LED status reference

**Persistent states (solid colors)**

- **Blue** - Startup (brief, during boot)
- **Purple** - Unconfigured (no WiFi credentials, provisioning mode active)
- **White** - WiFi connected, waiting for MQTT connection
- **Green** - Fully operational (WiFi + MQTT connected) ✅
- **Orange** - MQTT disconnected (WiFi ok, MQTT issue)

**Activity indicators (brief flashes)**

- **Cyan flash** - RJ12 data received (RX)
- **Magenta flash** - RJ12 data transmitted (TX)

**Boot flow examples**

| First boot (no WiFi) | Normal boot | MQTT connection issue |
|---|---|---|
| Blue (startup) | Blue (startup) | Blue (startup) |
| Purple (connect to AP) | White (WiFi connected) | White (WiFi connected) |
| Configure WiFi → restart | Green (MQTT connected) ✅ | Orange (MQTT failed) |

## Filter Pump Speed

The Filter channel gets a **`<name> Mode`** select in Home Assistant, which sets the state directly instead of stepping around the toggle button's fixed ring (Off → Auto → Low → Med → High → Off).

The bus doesn't say whether your filter pump is multi-speed, so the options start as **Off / Auto / On**. Picking `On`, or one full cycle of the toggle button, settles it; a multi-speed pump then offers Low / Medium / High instead. The answer is remembered across reboots.

Also available over MQTT: publish an option string to `pool/<device_id>/channel/<N>/mode/set`.

## Chlorinator Setpoints

With a chemistry chlorinator (RolaChem or Viron) on the bus, the **`pH Setpoint`** and **`ORP Setpoint`** entities can be changed from Home Assistant. Home Assistant accepts pH 7.0–8.0 in steps of 0.1, and ORP 300–800 mV in steps of 5 (a value in between, e.g. from an automation, is rounded to the nearest 5 mV). These limits are tighter than the Touchscreen's (pH 4.0–10.0, ORP 200–900 mV), so a mistyped value or a misbehaving automation can't set an extreme target. Values outside them can still be set at the Touchscreen.

The chlorinator doesn't confirm a change straight away. It reports its setpoints about once a minute, so a new value can take up to a minute to show in Home Assistant. Until then the entity keeps showing the old one. Changes made at the Touchscreen or on the chlorinator itself show up the same way.

Also available over MQTT: publish a number to `pool/<device_id>/chlorinator/ph_setpoint/set` (e.g. `7.4`) or `pool/<device_id>/chlorinator/orp_setpoint/set` (e.g. `670`).

## Power and Energy Monitoring

The Connect 10 doesn't meter power. The one exception is a Viron XT variable-speed pump, which broadcasts its real wattage on the bus — everything else (lights, heaters, blowers, cleaners) draws whatever it draws with nothing on the bus to say so.

So the device works from **wattage estimates you enter**, one per channel, plus a system baseline. From those it derives a live power sensor and a cumulative energy sensor per channel, which can be added to Home Assistant's Energy dashboard under **Individual devices**. The pump reports itself, through its own pair of sensors.

### Configuring wattages

Everything is configured from Home Assistant — there's no power configuration in the device's web UI. The number entities appear in the **Configuration** section of the device page:

| Entity | Sets |
|--------|------|
| `Power: <channel name>` | That channel's estimated draw while it's active, e.g. `Power: Filter`, `Power: Jets` |
| `Power: System` | The always-on baseline that belongs to no channel — the controller itself, chlorinator standby, and so on |

Values are in Watts (0–10000). Wattages are saved to NVS, so they survive reboots and firmware updates.

**0 means unset.** A channel with no configured wattage has no way to report anything, so its power and energy sensors aren't created at all — the number entity is all you'll see. Enter a wattage and the pair appears; set it back to 0 and they're removed again. The same applies to the system baseline.

Look at the equipment's nameplate for a figure, or measure it with a plug-in energy meter if you want better than a nameplate rating.

### How power is resolved

A channel reports **its configured estimate, gated on the channel's active state**: active → the configured figure; inactive → 0 W. A channel in Auto that a timer hasn't switched on reads 0 W.

The system baseline has no active state to gate on: if a baseline is configured, it's drawing, so it reports its configured figure continuously.

**The pump is separate.** A Viron XT variable-speed pump reports its own measured watts through `Pump Power` and `Pump Energy`, not through the Filter channel that switches it. So `Power: Filter` covers only the rest of what's wired to that channel — a chlorinator, say — while the pump's real reading comes through on its own. The two never overlap, so both can be used at once. If nothing else shares the channel, leave `Power: Filter` at 0.

### Entities

Created per channel once it has a configured wattage, for the system baseline once one is configured, and for the pump once it broadcasts a wattage:

| Entity | Type | Notes |
|--------|------|-------|
| `<name> Power` | Sensor, W | Live draw as resolved above. `device_class: power`, `state_class: measurement` |
| `<name> Energy` | Sensor, kWh | Cumulative total, integrated on-device. `device_class: energy`, `state_class: total_increasing` |
| `Pump Power` | Sensor, W | The pump's own metered draw, straight off the bus — no estimate involved |
| `Pump Energy` | Sensor, kWh | Cumulative total, integrated on-device from the above |

Entity IDs follow the usual scheme — `number.pool_control_<mac>_channel_5_configured_power`, `sensor.pool_control_<mac>_channel_5_power`, `sensor.pool_control_<mac>_channel_5_energy`, `system_configured_power` / `system_power` / `system_energy` for the baseline, and `pump_power` / `pump_energy` for the pump.

Wattages can also be set over MQTT directly, by publishing a number to `pool/<device_id>/channel/<N>/power/set` or `pool/<device_id>/system/power/set`.

### Energy accumulation

The device integrates each channel's effective power — and the pump's reported watts — into a running kWh total itself, rather than leaving it to a Home Assistant Riemann sum helper. The accumulator samples every **10 seconds** and publishes every **5 minutes**, plus one final value on the sample where a channel stops drawing so a run's total lands in the right time bucket. Sampling and publishing are deliberately separate: 10 seconds keeps a channel toggling mid-interval from skewing the total, while publishing that fast would flood HA's event log and recorder database with rows carrying no new information.

Two things worth knowing:

- **Don't add a Riemann sum helper over the Power sensors.** The Energy sensors already integrate the same readings, and feeding both to the Energy dashboard double-counts.
- **Totals reset to 0 on reboot.** The accumulator lives in RAM only. `state_class: total_increasing` tells Home Assistant to treat the drop as a meter reset rather than negative consumption, so long-term statistics stay intact — history before the reboot is kept, and accumulation resumes from zero.

Accuracy is only as good as the numbers entered. The pump's figures are exact, since they come from the pump itself; everything else is a nameplate rating multiplied by the time the channel was active.

## Web Interface

The device serves a small web UI and JSON API at `http://poolcontrol-AABBCC.local`. It answers to that name and to its IP address only; any other name, such as one from your router's DNS, is refused with a 403 as a protection against malicious websites. Everything except `/`, `/status`, `/status_view` and `/update/check` needs the [device password](#device-password).

| Path | What it is |
|------|------------|
| `/` | Home page — system summary, hostname, message counters |
| `/status_view` | Human-readable pool state |
| `/status` | The same state as JSON, plus firmware version and [message counters](#message-counters) |
| `/login`, `/logout`, `/password` | Log in, sign out, and set or change the [device password](#device-password) |
| `/mqtt_config` | Broker settings — see [Setup step 3](#3-connect-home-assistant) |
| `/update` | Firmware update — check/install from GitHub, or upload a `.bin` manually |
| `/unknown_msgs_view` | Bus messages the decoder has no handler for, with a button to clear the buffer |
| `/unknown_msgs` | The same buffer as JSON |
| `/log_view` | Live debug log with a Download button — see [Debug Log page](#debug-log-page) |
| `/reboot`, `/ha-reset` | POST endpoints behind the Reboot and Reset entities buttons on the update page |
| `/update/auto_check?enabled=0\|1` | POST endpoint behind the update page's **Automatically check for new releases** checkbox |
| `/usage_report?enabled=0\|1` | POST endpoint behind the update page's usage reporting checkbox — see [Usage Reporting](#usage-reporting) |

`/wifi`, `/scan` and `/provision` set up the WiFi, and are covered by [Setup step 2](#2-provision-wifi).

## Usage Reporting

To see how many devices are in use and which firmware versions they run, each device sends a small anonymous report twice a day. It is **on by default** and takes one click to turn off.

**What the device sends**, as an HTTPS `POST` to `https://api.poolcontrol.io/v1/usage`:

```json
{"id":"9f3a1c0b7e2d4a58","v":"1.8.2"}
```

- `id` — a random install ID, made before the first report and kept in flash. It is not derived from the MAC address, serial number or anything else about the hardware. It survives reboots and firmware updates; erasing the flash (a factory reset) makes a new one.
- `v` — the running firmware version.

**What the server adds:** the country and continent, which Cloudflare works out from the connection. Nothing finer.

**What is not collected:** anything about the pool, the bus or the device's configuration; IP addresses, city or region, network names or ISP. The server doesn't keep request logs.

**How often:** about 30 seconds after boot, then every 12 hours. A failed report is dropped, not retried, so an unreachable server never affects the device.

**Turning it off:** untick **Participate in anonymous usage reporting** on the `/update` page. It takes effect immediately and is remembered across reboots and updates. The device then asks the server to delete everything it holds for this install, and keeps asking until the server confirms; if the device is offline, that happens once it's back. After that nothing is sent while reporting is off.

The server code and the queries run against the data are in [`api/`](api/).

## Bus Debugging

### Debug Log page

The easiest way to capture a log, for example to attach to a bug report, is the **Debug Log** page in the web UI (`http://poolcontrol-A1B2C3.local/log_view`). It works in any browser, including on a phone, and needs no extra tools.

The page shows the device's log live as it is written, including an `RX MSG` line for every bus message. It keeps everything received since it was opened, and **Download** saves that as a `.txt` file in the same format as the TCP port below. **Pause** freezes the view while capture carries on, **Clear** starts a fresh capture, and the filter box narrows what is shown without affecting the download.

The downloaded file starts with a short summary, with each line beginning with `#`. It gives the capture period, the firmware version, uptime, free memory and WiFi signal strength (marked `(weak)` below -75 dBm, where dropouts become likely), and the system configuration: the number of heaters, whether solar is installed, and whether separate pool and spa modes are enabled. It also lists every device seen on the bus, with its firmware version and its decoded and unknown message counts, followed by the overall message and resync counters. It ends with every unknown-message signature from the Unknown Messages page except broken frames, most hits first, so each capture carries its own summary of the bus traffic the firmware doesn't decode yet. The WiFi network name, IP addresses and serial numbers are left out, so the file can be attached to a public issue.

The capture lives only in the open browser tab: reloading or closing the page discards it, and nothing is stored on the device. The page keeps the most recent 50,000 lines. A gap in the log is marked with a `--- N lines dropped ---` or `--- reconnected ---` line.

To send a message to the bus for testing, type it as hex (e.g. `02 00 50 FF FF 03`) in the **Send to bus** box and press **Send**. It goes out exactly as entered, with no checksum or framing checks, the same as the TCP port. The send and its result appear in the log, followed by the message's echo, decoded as an `RX MSG` line. The text stays in the box so you can send it again.

The page only accepts connections opened by the device's own web UI, so a web page from another site open in your browser can't read the log or send to the bus through it.

### TCP debug port 7373

The device exposes a raw TCP server on port 7373 that mirrors the device's log output and forwards any bytes you send back onto the bus, so you can monitor activity without a USB cable. Each bus message appears as an `RX MSG` log line in hex, followed by its decoded meaning.

The port has no password, so it is **off by default**. Turn it on with **Enable TCP bridge** on the web UI's **Device** page. It takes effect straight away, no restart needed, and the device advertises the port over mDNS (`_pool-bridge._tcp`) only while it is on. Turning it off drops any connected client.

Connect to it at the device's hostname — `poolcontrol-A1B2C3.local` for a device provisioned via `POOL_A1B2C3`.

**Mac / Linux** — use `nc` (netcat), which is installed by default:

```bash
nc poolcontrol-A1B2C3.local 7373
```

Example session:
```
Connected to pool control bus bridge.
Bus messages will be shown here as RX MSG log lines in hex,
followed by their decoded meaning.
Send hex strings (e.g., '02 00 50 FF FF 03') to transmit to the bus.

I (02:56:34.163) MSG_DECODER: RX MSG: 02 00 50 FF FF 80 00 38 0F 17 C0 0D 00 CD 03
W (02:56:34.165) MSG_DECODER: [Touch Screen -> Broadcast] Unhandled register - Reg=0xC0, Slot=0x0D, Payload[3]: C0 0D 00
```

To send a raw command to the bus, type the bytes as a hex string and press Enter:
```
02 00 F0 00 50 80 00 39 0F 0E E7 01 00 00 03
```

**Windows** — three options:

1. **PuTTY (recommended)** — [download it](https://www.chiark.greenend.org.uk/~sgtatham/putty/latest.html), set **Connection type** to **Raw**, enter `poolcontrol-A1B2C3.local` as the host and `7373` as the port, then click **Open**.
2. **Telnet** — if the client is enabled (Control Panel → Programs → Turn Windows features on/off → Telnet Client): `telnet poolcontrol-A1B2C3.local 7373`
3. **WSL** — use `nc` exactly as on Mac/Linux.

### Message counters

The device counts all bus traffic. The totals are shown in the **Messages** and **Resyncs** rows of the home page, and in the `/status` JSON:

```json
"message_counts": {
  "decoded": 12345,
  "unknown": 67
},
"resyncs": {
  "total": 3,
  "no_start": 1,
  "header_checksum": 2,
  "bad_frame_type": 0,
  "bad_length": 0,
  "bad_end": 0,
  "data_checksum": 0,
  "buffer_overflow": 0
}
```

`message_counts` counts complete, valid frames that reached the decoder:

- **decoded**: frames the decoder recognised and handled
- **unknown**: valid frames the decoder has no handler for. They are listed on the Unknown Messages page

Each device in the `/status` `devices` array has its own `message_counts` with the same two fields, counted by the frame's source address.

`resyncs` counts the times frame reassembly found bytes that didn't form a valid frame, discarded them and looked for the next frame. Those bytes never reach the decoder, so they don't appear in `message_counts`. `total` is the sum of the types below:

| Type | Meaning |
|------|---------|
| `no_start` | No START byte (`0x02`) in the buffer; all buffered bytes discarded |
| `header_checksum` | Header checksum (byte 9) didn't match the sum of bytes 0–8; resynced by one byte |
| `bad_frame_type` | Frame type bytes (5–6) weren't `80 00` or `00 00`; resynced by one byte |
| `bad_length` | Length field (byte 8) out of range: not 11 for a frame with no data, or not 12–256 for a frame with data; resynced by one byte |
| `bad_end` | No END byte (`0x03`) at the position the length field gives; resynced by one byte |
| `data_checksum` | Data checksum didn't match; resynced by one byte |
| `buffer_overflow` | The reassembly buffer filled without a complete frame; buffer cleared |

Resyncs count recovery *events*, not messages. One corrupt stretch of bytes can add one resync for each byte stepped over, while a single short glitch usually costs one. Treat them as signs of bus corruption rather than exact message counts. The discarded bytes are also captured on the Unknown Messages page, labelled with the resync type.

## Architecture

```mermaid
flowchart TD

    Pool[fa:fa-life-ring Pool Connect 10]

    subgraph ESP32-C6[fa:fa-microchip ESP32-C6 Pool Controller]
        subgraph Transport[Transport Layer]
            Bus[Bus Interface<br/>UART 9600 baud]
            TCP[TCP Bridge<br/>Port 7373]
            RegReq[Register Requester<br/>Auto-polls when GW absent]
        end

        subgraph Protocol[Protocol Layer]
            Decoder[Message Decoder<br/>Register Dispatch Table]
        end

        subgraph State[State Management]
            PoolState[Pool State<br/>Mutex Protected]
        end

        subgraph Network[Network Layer]
            WiFi[WiFi Provisioning<br/>SoftAP + mDNS]
        end

        subgraph Application[Application Layer]
            WebAPI[Web Handlers<br/>HTTP Endpoints]

            subgraph MQTTSub[MQTT Subsystem]
                MQTTClient[MQTT Client]
                MQTTPub[MQTT Publish]
                MQTTDisc[MQTT Discovery]
                MQTTCmd[MQTT Commands]
            end
        end

        subgraph Status[Status Indication]
            LED[LED Helper<br/>WS2812 RGB]
        end

        Bus <--> TCP
        Bus --> Decoder
        Decoder --> PoolState
        Decoder -.->|notify on new zone| RegReq
        RegReq --> PoolState
        RegReq -->|CMD 0x39 requests| Bus
        PoolState --> MQTTPub
        PoolState --> WebAPI
        MQTTCmd --> PoolState
        WiFi -.-> WebAPI
        WiFi -.-> MQTTClient
        MQTTClient --> MQTTPub
        MQTTClient --> MQTTDisc
        MQTTClient --> MQTTCmd
        MQTTPub --> MQTTSub
        MQTTDisc --> MQTTSub
        MQTTCmd --> MQTTSub
        PoolState -.-> LED
        WiFi -.-> LED
    end

    Clients[Network Clients<br/>nc, telnet, custom]
    Browser[Web Browser]
    HA[Home Assistant]

    Pool <-->|RJ12 Serial Bus| Bus
    TCP <-->|TCP/IP Port 7373| Clients
    WebAPI <-->|HTTP Port 80<br/>poolcontrol-AABBCC.local| Browser
    MQTTSub <-->|MQTT over WiFi| HA
```

An ESP32-C6 module daisy-chains into an existing Connect 10 system over RJ12, which both carries the bus and powers it. The bus interface hands raw UART bytes to the message decoder, which updates a mutex-protected pool state; that state is what the MQTT publishers and web handlers read from. Commands travel the other way — from Home Assistant or a TCP client — back onto the bus.

Each box in the diagram is a module in `main/`, named after it — `bus.c`, `message_decoder.c`, `pool_state.c`, `tcp_bridge.c`, `register_requester.c`, `web_handlers.c`, `led_helper.c`, and the `mqtt_*.c` set.

## Development

### Building and flashing

This project uses ESP-IDF v5.5.5+ with the environment sourced (`. $IDF_PATH/export.sh`).

```bash
idf.py build          # Build the project
idf.py flash monitor  # Flash to device and monitor output
```

### Tests

The decoder is tested on the host — no device required — by replaying captured bus logs through `message_decoder.c` and diffing the output, alongside conventional unit tests:

```bash
bash test/run_tests.sh
```

`test/fuzz/run_fuzz.sh` fuzzes the decoder and framing layer with libFuzzer. See [docs/testing.md](docs/testing.md) for the VS Code tasks, fuzzing, how to add a regression sample, blessing goldens after an intentional decoder change, and the frame-parser tests.

### Releases

Releases are produced by a GitHub Actions workflow (`.github/workflows/build.yml`) that fires on any tag matching `v*`. To cut a release:

1. In a pull request, move the `[Unreleased]` entries in `CHANGELOG.md` under a new `## [1.0.0] - YYYY-MM-DD` heading, leaving `[Unreleased]` with its empty subheadings, and merge it.
2. Tag the merged commit on `main`. The tag must match the changelog heading, with a `v` in front:

```bash
git tag -a v1.0.0 -m "Release v1.0.0"
git push origin v1.0.0
```

The workflow will:

1. Take the release notes from the tag's section of `CHANGELOG.md` (`.github/scripts/release_notes.py`). If the section is missing or empty the run fails here, before building anything: delete the tag, merge the changelog, and tag again.
2. Build the firmware with `PROJECT_VER` set to the tag name (embedded into the binary and visible via the device's `/status` page).
3. Create a draft GitHub Release with the changelog section as its notes, followed by GitHub's generated list of merged pull requests.
4. Attach two assets:
   - `pool-controller-update-v1.0.0.bin` — app-only binary, used by both the `/update` upload flow and the GitHub auto-update (the device downloads this asset by name).
   - `pool-controller-full-v1.0.0.bin` — merged bootloader + partition table + otadata + app, for first-time flashing via `esptool.py --chip esp32c6 write_flash 0x0 pool-controller-full-v1.0.0.bin`.
5. Publish the draft.

The published release appears at `https://github.com/marklynch/pool-controller-code/releases/tag/v1.0.0`.

To re-test the workflow without cutting a real release, run it manually from the Actions tab (Build & Release → Run workflow). Manual runs build the firmware and upload it as a workflow artifact but do not create a GitHub Release.

Steps 3–5 run in a separate `release` job, which runs only for `v*` tags and downloads the build job's artifacts. It is the only job with write access to the repository: builds of PRs and branches get a read-only token.

### Workflow security

Every workflow sets its own `permissions:`, read-only unless a job needs more, and grants write access per job (the release job, and the component update workflow's two jobs, which open PRs and issues). Every action, GitHub's own included, is pinned to a full commit SHA, with the release it matches in a comment, so a moved tag can't change what runs with the repository's token or the Cloudflare secrets; Dependabot's weekly GitHub Actions updates bump the SHA and the comment together. Context values such as the tag name reach `run:` scripts through `env:`, never spliced into the script.

### Static analysis

`.github/workflows/codeql.yml` runs GitHub's [CodeQL](https://codeql.github.com) on every PR and push to `main`, and weekly. The firmware's C is analysed from a real build: the job runs in the ESP-IDF image, the same version the release build uses, and CodeQL watches `idf.py build`. Findings in the managed components (`managed_components/`, Espressif's code) are dropped before upload. The JavaScript (web UI scripts, API Worker, site), the Python helpers and the workflows themselves are analysed without a build. Findings are in the Security tab under Code scanning, and on the PR that introduces them. Leave GitHub's code scanning "default setup" off: while it is on, results from this workflow are rejected.

### Vulnerability scanning

`.github/workflows/sbom.yml` builds the firmware and uses Espressif's [esp-idf-sbom](https://github.com/espressif/esp-idf-sbom) to generate an SPDX SBOM of everything linked into it: ESP-IDF and its bundled libraries (mbedTLS, lwIP, esp-mqtt and others) and the managed components in `dependencies.lock`. It then checks the SBOM against the NVD for known CVEs. It runs when the dependencies or the build configuration change, weekly (new CVEs are published against unchanged code), and on demand from the Actions tab. A run fails when the scan finds a vulnerability. The report is in the run summary, and the SBOM and report are in the run's artifacts. To scan faster, add a free NVD API key as an `NVDAPIKEY` repository secret.

A CVE that has been reviewed and doesn't affect this firmware (for example, one in a library function the firmware never calls) is recorded in `.github/sbom-vex.json`, an [OpenVEX](https://openvex.dev) document, with its justification. The scan then reports it as excluded rather than failing. Each statement names the package version it was reviewed against (by CPE), so it stops applying when that package is upgraded.

To run the same scan locally after `idf.py build`:

```bash
pip install esp-idf-sbom
esp-idf-sbom create -o build/pool-controller.spdx build/project_description.json
esp-idf-sbom check --vex .github/sbom-vex.json build/pool-controller.spdx
```

### Component updates

Dependabot doesn't read `main/idf_component.yml`, so `.github/workflows/components.yml` keeps the ESP-IDF managed components current. Weekly on Fridays, and on demand from the Actions tab, it runs `idf.py update-dependencies`. If `dependencies.lock` changes, it builds the firmware with the new lock and, if that succeeds, opens or updates a PR from the `deps/esp-components` branch listing the version changes. It then starts Build & Release, the host tests, CodeQL and the SBOM scan on that branch, because a PR opened by GitHub Actions doesn't trigger them itself. Only versions within the manifest's caret ranges are picked up; a new major version is a manual change.

The same workflow checks for a newer patch release in the ESP-IDF series that `build.yml` builds with, and opens an issue when there is one, saying whether CI's Docker image for it is published yet. It also warns when `build.yml`, `sbom.yml` and `components.yml` name different ESP-IDF versions.

For the PR step to work, "Allow GitHub Actions to create and approve pull requests" must be on in Settings → Actions → General.

### Website and web installer

<https://poolcontrol.io> is the project website, and <https://poolcontrol.io/install/> flashes the latest release onto an ESP32-C6 from desktop Chrome or Edge, with no toolchain. The source is in `website/`, but the published site is assembled by `website/build-site.sh` rather than served as-is.

See [docs/website.md](docs/website.md) for how the site is built and deployed, the custom domain setup, why ESP Web Tools is vendored rather than loaded from a CDN, and how to preview it locally.

## Related Documentation

### [PROTOCOL.md](PROTOCOL.md) — Bus Protocol Reference

Documents the proprietary serial protocol used by the Connect 10, reverse-engineered by sniffing bus traffic. Covers:

- **Message framing** — `START (0x02) | SRC | DST | FRAME_TYPE | CMD | LEN | HEADER_CHECKSUM | DATA | DATA_CHECKSUM | END (0x03)`; frames with no data (`FRAME_TYPE 00 00`) omit DATA and DATA_CHECKSUM
- **Device addresses** — Touch screen (`0x0050`), controller (`0x006F`), chlorinator (`0x0090`), internet gateway (`0x00F0`)
- **30+ decoded message types** — temperatures, channel states, lighting zones (state, colour, name, multicolor capability), chlorinator pH/ORP, controller clock, firmware versions, gateway network status, and more
- **Register system** — A unified register/slot dispatch mechanism used for channel names, types, lighting colors, and labels
- **Control commands** — How to toggle channels, set temperature setpoints, control lighting zones, switch pool/spa mode, control the heater, and set chlorinator pH/ORP setpoints (all sent from the firmware's own bus address `0xAC1D`)
- **Checksum algorithm** and message validation rules

### [OTA_UPDATE.md](OTA_UPDATE.md) — Over-The-Air Firmware Updates

Describes the OTA update system. Covers:

- **Update from GitHub** — The device checks the GitHub *latest release* on a schedule and can download/install it on demand from the `/update` page or the Home Assistant `update` entity — no local file handling
- **Home Assistant update entity** — A "Firmware" update entity shows installed/latest versions and installs with the HA *Install* button, reporting download progress
- **Manual upload** — Build the `.bin`, navigate to `http://<device-ip>/update`, upload via the web form
- **Dual-partition layout** — Updates alternate between `ota_0` and `ota_1`, with automatic rollback if the new firmware fails to boot
- **Safety** — Image validation before write, boot confirmation required by new firmware, rollback after 3 failed boots
- **Version information** — Version string generated from `git describe` (e.g. `v1.0.0-5-g870d65b`)
- **Security notes** — Updating from the web UI needs the [device password](#device-password); see the doc for recommended production hardening

### Also in this repo

- [docs/testing.md](docs/testing.md) — running and extending the host-based test suite
- [docs/website.md](docs/website.md) — how the website and web installer are built, vendored and deployed
- [CHANGELOG.md](CHANGELOG.md) — release history
