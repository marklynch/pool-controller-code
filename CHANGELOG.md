Version 1.1.0
# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]
### Added
- Added a device password for the web UI. The settings, firmware update, unknown messages and debug log pages, and every request that changes something, now need a login; the dashboard, `/status` and Home Assistant don't. A new device asks for a password during WiFi setup. **After updating an existing device, open its dashboard and set one**: until then its settings pages can't be used, and anyone on your network could set it first. A login lasts 30 days in each browser and survives restarts; change the password or sign out on the Device page. Repeated wrong passwords are refused for a time. A forgotten password is cleared by erasing the saved settings over USB (see the README) (#52)
### Changed
- Scripts that change settings, upload firmware, or read `/unknown_msgs` or `/ws/log` must log in first: `POST /login` with `{"password":"..."}`, then send the cookie it returns. See the README for an example
### Fixed
- The Debug log page no longer disconnects, losing log lines, when a batch of the log ends part-way through a character such as `°`
- The Debug log page no longer slides the text you have scrolled back to as new lines arrive, once it holds more than 2000 lines
### Removed
### Deprecated
### Security
- The web UI's pages and `/status` now answer only when opened by the device's IP address or its `.local` name, as settings changes already did. A malicious website could point its own domain at the device (DNS rebinding) and read the WiFi name, MQTT broker and username, and pool state. If you open the device by another name, such as one set in your router's DNS, use the IP address or the `.local` name instead, including in scripts that read `/status`. The rescue portal is unaffected

## [2.6.0] - 2026-12-29
### Added
- Added a **Cell Running** binary sensor in Home Assistant for the Viron Chlorinator, also shown on the dashboard and as `cell_running` in `/status`. It is on while register `0xE8`, slot `0x0B` is non-zero. The bridge only listens for this register, so it needs an Internet Gateway polling it, and follows the cell to within about 3 minutes
- Decoded the Viron Chlorinator's pH and ORP setpoint registers (`0xC3` and `0xC4`, slot `0x0B`), which it sends when a setpoint changes. They carry the same values as CMD `0x1D` and update the same setpoints, instead of being logged as unhandled registers
### Changed
- GitHub releases now take their notes from the version's section of this changelog, followed by the generated list of pull requests. A tag with no changelog section fails before anything is built
### Fixed
- Fixed the web UI freezing for 10 seconds or more when a browser showing the Debug Log stopped receiving, for example on weak WiFi or when its computer went to sleep. Other pages stalled, and a log downloaded at that moment could say `unavailable (Timed out)` instead of the device summary. The device now holds log lines until the browser has room, marks any it has to drop, and disconnects a browser that stays stuck for 5 seconds; the page reconnects by itself
- Fixed the web UI being able to refuse new connections while MQTT was connected, once 6 browser connections were open. The device's socket limit is raised from 10 to 16, and connections from browsers that disappeared without closing them are now dropped after about 45 seconds
- Fixed the Heater 1 switch in Home Assistant, and the dashboard, showing a Connect Inbuilt heater as On for up to several minutes after a switch between Pool and Spa turned it off. The Touchscreen doesn't send the on/off register (`0xE6`) at that point, so the state now also follows the heater bit in its configuration broadcast (CMD `0x26`), sent within a second of the change and every minute
### Security
- Changing the MQTT broker or port without entering a password now clears the saved password. It was kept before, so anyone on the network could point the device at their own broker and read the old broker's password from the login. The MQTT page says so under the password field
- Fixed the Internet Gateway's WiFi password being shown in the logs, the TCP bridge, the Debug Log and the Unknown messages page when the Touchscreen's write of it was damaged on the bus. The password was masked only in an intact frame. It is now recognised as the bytes arrive, so it stays masked when any one byte of the frame is wrong, and is replaced with `2A` bytes before a damaged frame is captured
- The device's pages can no longer be shown inside a frame on another page. Another website could load one invisibly and line up a switch, such as **Enable TCP bridge**, under something the user clicks, getting past the cross-site check. This also stops the pages being embedded in a Home Assistant dashboard (the Webpage card); link to them instead
- Fixed a small request body of deeply nested JSON to `/provision` or `/mqtt_config` being able to crash the device by overflowing the web server's stack. JSON nested more than 16 levels is now rejected. `/mqtt_config` also refuses a body that isn't a JSON object, instead of saving the settings unchanged and restarting
- Fixed four problems with uploading a firmware file. A client that kept sending slowly could hold the web server past the 2-minute limit, for as long as it liked; the limit now applies to every upload. A request with an invalid size erased the previous firmware, which is kept for rolling back, before being refused. So did a file that isn't firmware, or is the release's `-full-` image; the start of the file is now checked before anything is erased. An upload could also write over a GitHub update in progress; it is now refused while an update or release check is running

## [2.5.0] - 2026-12-26
### Added
- Added a **Heater 1 Action** sensor in Home Assistant for a Connect Inbuilt heater, showing **Heating** while the controller is powering the heater and **Idle** while it isn't, such as at the setpoint (CMD `0x12` bit 0 from the Connect 8/10). The Heater 1 switch carries the same value as an `action` attribute, so a tile card on the switch can show it with `state_content`. The dashboard shows Heating or Idle next to a heater that is On
- Added a Touchscreen clock chip to the dashboard, showing the time the Touchscreen keeps (CMD `0xFD`). It turns amber with the difference, e.g. "1 h slow", when that clock is 5 minutes or more away from the bridge's network time in the browser's time zone, such as after a missed daylight-saving change. `/status` now carries the clock as `controller_clock`
- The dashboard marks a timer **Running** while the Touchscreen's clock is inside its window; a window past midnight counts from the day it starts on. Which outputs a timer drives is still unknown, so this says only that the timer is in its window
- Decoded the RolaChem's Pump Toggle Request (CMD `0x11`) and the Valve Control Command (CMD `0x28`). They are now logged as `Pump toggle request` and `Valve control command - Valve 1 -> On` instead of as unhandled commands, so the bridge's own valve commands no longer count as unknown frames when their echo comes back
### Changed
- The dashboard shows a channel or valve in Auto as **Auto · Running** or **Auto · Idle**, from whether it is active now, instead of just Auto
- The dashboard's "Bus updated" note turns amber once nothing has been decoded from the bus for 60 seconds. `/status` now also carries that age as a number, `last_update_age_s`
### Fixed
- Fixed the Heater 1 switch turning off in Home Assistant whenever a Connect Inbuilt heater reached its setpoint, and back on when it started heating again. The switch now follows the heater's on/off setting (register `0xE6`). Each configured heater's on/off setting (`0xE6`, `0xE9`) is now read at startup when no Internet Gateway is present, since how often the Touchscreen sends it unprompted varies by install (as rarely as every 8 minutes or so), and a two-heater install's register cycle leaves out Heater 1's; the Connect 8/10's heater bit, which it followed before, says whether the heater is powered and now drives the Heater 1 Action sensor. PROTOCOL.md now describes that bit, and the CMD `0x26` heater bit, accordingly
- Fixed the "Bus updated … ago" age on the dashboard and in `/status` going wrong after about 49.7 days of uptime
- Fixed a Viron XT pump that reports only its speed (the 14-byte CMD `0x3B`, seen on pump firmware v1.9) getting **Pump Power** and **Pump Energy** entities in Home Assistant once the Filter channel turned off, with the power stuck at 0 W while the pump ran. Entities already created this way are removed at the pump's next speed report (#239)

## [2.4.0] - 2026-12-13
### Added
- Decoded the chlorinator's Change Notice (CMD `0x13`), a frame with no data that the VX 11S v3 sends as it boots and the RolaChem sends at the start of the status burst after a setup change is saved at its screen. It is now logged (`Chlorinator change notice`) instead of as an unhandled command; a `0x13` frame that carries data is still reported as unhandled
- Added an OpenSSF Scorecard workflow, which scores the repository's security practices on every push to `main`, when the branch rules change and weekly, and a Scorecard badge in the README. Its findings appear under code scanning in the Security tab
- Added a security policy (`SECURITY.md`): how to report a vulnerability privately, which releases get fixes, what is in scope, and the documented limitations of a device built for a trusted home network
- Added CodeQL static analysis of the firmware's C, the JavaScript (web UI, API Worker, site), the Python helpers and the GitHub Actions workflows, on every PR and push to `main` and weekly. The C is analysed from a real ESP-IDF build, so CodeQL sees the ESP-IDF headers and the build configuration; findings in the managed components (Espressif's `led_strip` and `mdns`) are left out. Findings appear under code scanning in the Security tab
- Added fuzzing of the message decoder: two libFuzzer harnesses in `test/fuzz/`, one feeding repaired frames straight to the decoder and one feeding raw bus bytes through the framing layer, built with AddressSanitizer and UBSan and seeded from the replay samples. `test/fuzz/run_fuzz.sh` runs them; CI fuzzes for 2 minutes per harness on PRs that touch the decoder or framing, and 15 minutes weekly
- Added a sanitizer run of the host tests: `SANITIZE=1 test/run_tests.sh` builds the suite with AddressSanitizer and UndefinedBehaviorSanitizer, so an out-of-bounds read, a use after free, a memory leak (on Linux) or undefined arithmetic in the decoder fails the tests, with the line reported. CI runs it after the plain suite
- Added a weekly (Friday) GitHub Actions workflow that updates the ESP-IDF managed components (`led_strip`, `mdns`) within the ranges in `main/idf_component.yml`, which Dependabot can't read. When `dependencies.lock` changes, it builds the firmware and opens a PR, then runs the build, host tests, CodeQL and SBOM scan on it. It also opens an issue when a newer ESP-IDF patch release is out in the series CI builds with
- Added Home Assistant diagnostic sensors for the device itself: **System: Last Boot** (a timestamp, which Home Assistant shows as e.g. "3 days ago"), **System: WiFi Signal** (dBm), **System: Free Heap** and **System: Min Free Heap** (KiB). They let Home Assistant keep a history of the figures and alert on a reboot, a weak signal or a slow memory leak. The signal and heap figures are published every 5 minutes along with the existing heap log line, and on each MQTT connect. The last boot time is published once the device has the time from NTP, and again on each MQTT connect. The heap monitor task becomes the `device_diagnostics` task, which publishes them
- Added Dependabot weekly (Friday) update PRs for the npm dependencies of the API Worker (`api/`) and the website (`website/`). The website's Wrangler and ESP Web Tools versions are now pinned in `website/package.json` and its lock file, instead of in the deploy workflow and the build script, so Dependabot can propose upgrades. ESP Web Tools' integrity hash is checked by `npm ci` against the lock file instead of by hand. ESP Web Tools upgrades come as PRs of their own, to be flash-tested before merging. Building the site now needs Node.js and npm. The existing GitHub Actions updates also move from monthly to weekly on Fridays, and the weekly SBOM vulnerability scan moves from Monday to Friday
- Added a GitHub Actions workflow that generates an SBOM of the firmware (ESP-IDF, its bundled libraries and the managed components) with Espressif's esp-idf-sbom and checks it for known CVEs, weekly and whenever the dependencies or build configuration change. CVEs reviewed and found not to affect the firmware are recorded, with the reason, in an OpenVEX file (`.github/sbom-vex.json`): four in cJSON 1.7.19, in functions the firmware doesn't use or needing input it can't receive
### Changed
- Changed the mDNS component from 1.11.1 to 1.15.1, and turned off its service browsing (optional since 1.12.0), which the firmware never uses: it only advertises. That drops the browse and cache code and the mDNS task's once-a-second cache wakeup
- Changed the web UI page scripts to share their helpers (`$`, `mkEl` and `fetchJson`, which rejects on an HTTP error status) from `app.js`, wrapped each page's script whole so none adds globals, bound every event handler with `addEventListener` instead of inline, and made their callbacks consistent. An error reply from the device now shows its HTTP status, where some pages showed a JSON syntax error, and an HTTP error from the Device page's entity reset shows as an error instead of being taken for a restart
- Changed a batch of small internal cleanups: removed the TCP bridge's unused stop code and an unused buffer size, made the shared name tables read-only (moving them from RAM to flash), declared the light color table once, used the configured device name in Home Assistant discovery, relabelled CMD `0x3A` as Register Write / Control, and fixed stale comments
- Changed the minimum ESP-IDF version for building the firmware to 5.5.5. From 5.5.5 the HTTP server answers the WebSocket handshake itself, so the Debug log page's origin check and viewer registration now run in its pre- and post-handshake callbacks, which `sdkconfig.defaults` turns on. A build without them fails rather than producing a Debug log that never shows anything
- Changed the status page, Home Assistant discovery and the energy meter to stop copying the whole pool state onto their task stacks, which let the energy meter's stack shrink from 8 KB to 4 KB, and moved every task's stack size and priority into the configuration header, with an error logged if a task can't be started
### Fixed
- Fixed the Firmware page's Install button showing nothing when the install request failed (an HTTP error or the device unreachable); it now shows the error
- Fixed the Device page's Restart button counting down to a reload even when the device answered with an HTTP error; it now shows the error. A network error still counts down, since it means the device restarted before replying
- Fixed undefined behaviour reading a 32-bit value whose top byte is 0x80 or more (`UINT32_LE`, used for the Internet Gateway's serial number): the byte was shifted into a signed `int`'s sign bit. Found by the new decoder fuzzer. The same fix applies to the rescue portal's DNS server, which converted its own address the same way on every start
- Fixed hex frames sent from the Debug log page or the TCP bridge being cut off without a word past 256 bytes, and a `+` sign being accepted as part of a hex byte: both are now rejected with an error
### Security
- Fixed the Unknown messages page showing the Internet Gateway's WiFi password. When the Touchscreen's write of the password reached the unknown-message buffer (a frame with a bad checksum, or bytes caught during a resync), the page showed it in hex. It now masks the value as the logs, the TCP bridge and the Debug log already do, including when the frame is longer than the 64 bytes the buffer keeps. The page also builds its hex with the same bounded formatter, which CodeQL had flagged
- Changed the MQTT chlorinator and pump state publishers to build their JSON with a bounded append, so a payload that outgrew its buffer would be logged as an error and not published, rather than written past the end of the buffer. Today's longest chlorinator payload is about 300 of its 512 bytes; CodeQL flagged the pattern
- Hardened the GitHub Actions workflows: every action, GitHub's own (`actions/checkout` and the others) as well as the third-party ones (`espressif/esp-idf-ci-action`, `cloudflare/wrangler-action`, `softprops/action-gh-release`), is pinned to a commit SHA, so a moved tag can't change code that runs with the repository's token or the Cloudflare secrets; publishing a release moves into its own job, the only one with write access, so PR builds run with a read-only token; the host-test workflow declares read-only permissions; and the build passes the tag name to its scripts through the environment rather than splicing it in
- Changed release builds to use ESP-IDF v5.5.6. They had been built on 5.5.0 (the `v5.5` image tag never moves past it), whose mbedTLS 3.6.3 has known CVEs, some critical; the new SBOM scan found this
- Changed the release build to merge the full flash image with the esptool that ships in the ESP-IDF build container, rather than installing whatever esptool version PyPI served at build time; flagged by the OpenSSF Scorecard

## [2.3.0] - 2026-12-11
### Added
- Decoded the VX 11S v3 chlorinator's Safety Backwash broadcast (CMD `0x1C`), which it repeats every minute while a backwash run started from its panel is in progress. It is now logged (e.g. `Safety backwash - active (0x01)`) instead of as an unknown command. A new Home Assistant binary sensor, "Safety Backwash" (also `backwash` in `/status`), turns on as soon as a backwash starts, and off when the chlorinator reports the end (`0x1C 00`) or, for runs where it doesn't, 150 s after its last `0x1C`, so automations can hold off while a backwash runs. The sensor appears once the chlorinator has been heard. PROTOCOL.md documents it, along with what the chlorinator's Pool, Spa and Safety Backwash buttons do and don't send on the bus. The `chlorinator.txt` replay test covers it
### Changed
- Changed the decoder to dispatch every command on its command byte, through one table that holds each command's name and handler, instead of matching fixed message headers. Frames the old headers rejected now decode: CMD `0x0D`, `0x1A` and `0x41` sent to other addresses, these commands sent from another device such as the bridge itself, and heater setpoint broadcasts (CMD `0x17`) from heater models that had no header of their own. Documented commands that aren't decoded yet (`0x11`, `0x13`, `0x28`) are now named in the unhandled-message log instead of shown as "Unknown CMD"
- Changed every frame the device sends (Home Assistant commands, register reads and its firmware version broadcast) to be built by one shared function that fills in the length and checksums, instead of each sender working them out by hand. The bytes sent are unchanged
- Changed a frame typed into the TCP bridge to be decoded once, from its echo on the bus, as frames from Home Assistant and the Debug Log page already are, instead of being decoded from the typed text and its echo hidden. The client now sees the echo as an ordinary `RX MSG` line rather than `RX LOOPBACK`, and the TX LED flashes once per send instead of twice
- Changed MQTT commands to be subscribed to and dispatched from one table of command topics, so a new command is added in one place instead of three, and to build every state and command topic with one shared helper. Command topics must now match exactly, with a plain-digit index (e.g. `mode/setx` or `channel/+1/set` are no longer taken as `mode/set` or channel 1). The subscribed topics are unchanged
- Changed every Home Assistant discovery config to be built by one shared start and finish step, which adds the fields every entity shares, instead of each entity repeating them, removing about 600 lines. The published configs are unchanged. A config that fails to build now skips only that entity rather than the ones after it, and the info-level log lines that printed each entity's full config are gone
- **Breaking (HTTP):** changed the frame resync reasons to come from one list, instead of being mapped by hand from the frame parser to the bridge, the status counters and the Unknown Messages page. The `/status` JSON drops `resyncs.unexpected`, which could never be non-zero, and the `/unknown_msgs` JSON's `reason` values now use underscores (`no_start`, `header_checksum`, `bad_framing`); the Unknown Messages page still shows them with spaces, and its "overflow" tag now reads "buffer overflow"
- Changed each web UI page's script to be served as a file of its own, instead of being written into the firmware as C strings, so the scripts can be edited and checked as normal JavaScript and the browser caches them until the next firmware update
- Changed bus device addresses to be named in one place instead of written as bare numbers, so the decoder's routing by source, the commands the device sends and the device name list all use the same names (e.g. Touchscreen, Internet Gateway, Broadcast)
### Fixed
- Fixed the timer register's "extra unknown byte(s)" warning showing only the first 20 or so extra bytes; it now shows them all
- Fixed Home Assistant entities sometimes never appearing, or showing a stale state, after the device started or the MQTT broker connection dropped. Anything decoded before MQTT connected, or changed while it was down, had its discovery message and state dropped but still counted as sent, so it wasn't sent again until the value next changed. After every MQTT connect the device now republishes discovery and state for everything it knows
### Removed
- Removed the `checkdata.py` and `check_byte_relationship.py` capture-analysis scripts, which were built on an early, incorrect reading of the frame layout (bytes 8 and 9 are LEN and the header checksum) and are superseded by the decoder's unhandled-message log and the replay tests

## [2.2.1] - 2026-12-02
### Fixed
- Fixed the ORP set range to be 300 to 800 as targets as low as 350 are recommended when using CYA (cyanuric acid)

## [2.2.0] - 2026-12-01
### Added
- Added Home Assistant control of the chlorinator's pH and ORP setpoints. The `pH Setpoint` and `ORP Setpoint` entities are now numbers, replacing the read-only sensors, so they change entity ID from `sensor.…` to `number.…` and dashboards or automations using the old IDs need updating. Home Assistant accepts pH 7.0–8.0 and ORP 600–800 mV (rounded to the Touchscreen's 5 mV steps), narrower than the Touchscreen's pH 4.0–10.0 and ORP 200–900 mV, so a mistyped or automated value can't set an extreme target. A new value shows once the chlorinator confirms it in its next report, up to a minute later
- Added decoding of the chlorinator setpoint request (CMD `0x1E`) the Touchscreen sends when a pH or ORP setpoint is changed on its screen, so it shows in the log as e.g. "Chlorinator pH setpoint request - 7.4" instead of an unknown message
### Changed
- Reduced the bus decoder's stack use by about 2.5 KB per message by publishing state changes straight from the live pool state instead of copying the whole state first, leaving more headroom on the bus task's 8 KB stack

## [2.1.0] - 2026-12-01
### Security
- Changed the TCP debug port 7373 to be off by default, since it has no password and lets anyone on the LAN read the device log and write to the bus. Turn it on with the new **Enable TCP bridge** switch on the Device page; it takes effect without a restart, and the `_pool-bridge._tcp` mDNS service is advertised only while it is on. Bus monitoring, MQTT and the web UI are unaffected
- Fixed other web pages open in a browser on the LAN being able to change settings, install firmware or restart the device through the web UI, including by DNS rebinding. Every POST and the Debug log WebSocket now reject a browser request whose `Origin` doesn't match its `Host`, or whose `Host` isn't an IP address or the device's `.local` name (any name is accepted while the rescue portal is up). As a result these no longer work through a custom DNS name or a reverse proxy that rewrites `Host`

## [2.0.0] - 2026-11-25
### Added
- Added a per-device table to the web UI Device page's Bus and memory card, showing each device's name, address, and decoded and unknown message counts
### Changed
- Removed the divider before the Clear button on the Unknown messages and Debug log pages, so it sits in line with the other header buttons
- Updated the web UI Device page to lay its cards out in two wider columns, dropping to one on narrow screens

## [2.0.0-rc1] - 2026-11-22
### Added
- Added a web UI dashboard as the home page, with cards for temperature, water chemistry, equipment, lighting, timers and the devices seen on the bus, plus WiFi, MQTT, uptime and firmware status chips. It refreshes every 15 seconds while the tab is visible (#164)
- Added a Device page to the web UI with the system details, bus and memory counts, usage reporting, reboot and the Home Assistant entity reset, which move there from the Firmware page (#164)
- Added a weak WiFi signal warning to the web UI: below -75 dBm the dashboard WiFi chip turns amber and reads "(weak)", the WiFi page shows a warning and marks weak networks in its list, and the Device page notes it beside the signal strength (#164)
### Changed
- Redesigned the web UI with a pool-blue theme that follows the system light/dark setting, and grouped the navigation into Dashboard, Settings and Diagnostics. Buttons follow one scheme, and Status JSON and Unknown messages now download their JSON as a timestamped file instead of opening it (#164)
- Updated the web UI to show dates and times in one format on every page (e.g. `22/11/2026, 13:00:54 GMT+11`), and the Device page and the Debug log download header to describe message counts and resyncs the same way. Resyncs now list every non-zero reason, including unexpected ones, and buffer overflows read "buffer-overflow" (#164)
- Updated every web UI action that restarts the device (WiFi connect, MQTT save, firmware install and upload, restart, Home Assistant entity reset) to say so in its description, ask for confirmation first, and then count down 15 seconds before reloading. The Device page's Reboot button is now named Restart (#164)
### Fixed
- Fixed the firmware update check offering a release candidate (e.g. `v2.0.0-rc1`) as the latest release on the Firmware page, the dashboard and the Home Assistant update entity, and treating it as the same version as its final release (#166). Only stable releases are now offered, unless a release candidate is installed, in which case newer release candidates are offered too, ordered `v2.0.0-rc1 < v2.0.0-rc2 < v2.0.0`. Release candidates can still be installed from the Firmware page's version list, where they are marked "(pre-release)", and "(latest)" now marks the offered release rather than the first entry
- Fixed a firmware built from an untagged commit whose hash starts with digits (e.g. `8d0e5f1`) reading those digits as its major version (8.0.0). It was never offered updates, and announced itself on the bus as firmware 8.0. A version now needs the full `major.minor.patch` form; anything else counts as 0.0.0
- Fixed the web UI header logo sometimes failing to load on first visit (#164)
- Fixed timer and favourite changes made at the Touchscreen never reaching Home Assistant or the web UI on installs without an Internet Gateway, until the bridge restarted (#155). The Touchscreen doesn't announce these edits on the bus, so with no gateway present the bridge now re-reads those registers every 20 minutes
- Fixed the web UI WiFi page saying "Connected!" before the device had joined the new network; it now opens the device by its `.local` name once it has restarted, since its address may change. Saving MQTT settings no longer reloads the page after 2 seconds, usually before the device was back (#164)
### Removed
- Removed the Oat JavaScript library from the web UI, which only the narrow-screen menu button used; that now lives in the project's own script, saving 5.6 KB of flash and a request on first page load (#164)
- Removed the `/api/test_decode` HTTP endpoint, which ran a POSTed hex frame through the live decoder and so could change the real pool state and publish it to MQTT. To try a frame, send it to the bus from the Debug Log page or the TCP port (#167)


## [1.22.1] - 2026-11-20
### Changed
- Updated the Touchscreen status log line to say its value's meaning is unknown (e.g. `Touchscreen status - 0x05 (meaning unknown)`) instead of showing a guessed bit field (`bits 3-2 = 1`). Its unexpected-value warning now names the bytes as byte 10 and byte 11, matching PROTOCOL.md
### Fixed
- The bridge's own transmissions (e.g. its periodic firmware version broadcast) no longer cut into other devices' frames. Before sending, it used to wait for just 5 ms of silence, which some devices (notably the Viron Heater) leave between bytes partway through a frame. It now needs that 5 ms only after a frame's `0x03` end byte, and 50 ms of silence otherwise. The damaged frames showed up as header-checksum and bad-end-byte errors on the Debug Log page, mixed with fragments of the bridge's own frame

## [1.22.0] - 2026-11-14
### Added
- Decoded the Heater Water Temperature register (`0x2C`, slot `0x01`), which a Genus Heater answers with the same reading as its CMD `0x16` broadcast. It is now logged (e.g. `Heater water temperature (CMD 0x38) - 24°C`) instead of as an unhandled register, and PROTOCOL.md documents it. A decoder replay test (`heater_water_temperature.txt`) covers it
- Decoded the Viron Chlorinator's statistics registers (`0xE0`–`0xE6`, slot `0x0B`): cell running time, low salt cell running time, the lowest and highest pH and ORP it has measured, and the previous day's cell load. They are logged (e.g. `Chlorinator cell running time - 2436 h`) instead of as unhandled registers, published as Home Assistant sensors (Cell Running Time, Low Salt Cell Running Time, Lowest/Highest pH Measured, Lowest/Highest ORP Measured, Previous Day Cell Load), shown on the home page, and documented in PROTOCOL.md. A decoder replay test (`chlorinator_statistics.txt`) covers them
### Changed
- Updated the favourite log lines to name favourites consistently: label and enable lines now number registers 1–8, matching their read requests (e.g. `Favourite 1 label (0x31) - "Pool"`), and the active favourite and control command lines show the favourite's label, or its default name until the label arrives (e.g. `Active favourite - filter and heatpump (0x03)`)
- Updated the light zone color log lines to read the same from both sources, naming the command each came from (e.g. `Lighting zone 1 color (CMD 0x07) - 0x0E - Cyan (14)`), and a CMD `0x07` color outside the known table is now flagged as undocumented, as the color register already was
### Fixed
- Fixed choosing a user favourite in the Home Assistant Favourite select doing nothing while its label hadn't arrived yet. The select offers it as e.g. `Favourite 3`, but the command handler only recognised received labels
- Corrected PROTOCOL.md's description of the Pool and Spa favourite enable registers (`0x21`, `0x22`): they read `0x01` with "Use separate pool and spa modes" on and `0x00` with it off, rather than always `0x01`
- Fixed the Home Assistant heater command log lines numbering heaters from 0 (e.g. `Sending heater 0 ON command` for Heater 1). They now number heaters 1 and 2, matching the entity names

## [1.21.4] - 2026-11-07
### Fixed
- Fixed the Home Assistant Favourite select dropping the user favourites (Favourites 1–6) when "Use separate pool and spa modes" is off (#156). Only the Pool and Spa built-ins are hidden then, as on the Touchscreen; enabled user favourites are offered alongside All Off and All Auto
- The device now remembers across restarts that a telemetry-sending pump has been seen. This fixes a bug (#100) where the MQTT published pump telemetry values were not set to zero if the Filter channel was turned off within ~60s of a restart

## [1.21.3] - 2026-11-03
### Added
- The home page now lists every temperature sensor a device reports, showing "Not connected" for one with nothing wired to it instead of leaving it out. The `/status` JSON gives each sensor a `temperatureN_connected` flag alongside its value, which is `null` while the sensor is not connected
### Changed
- Temperature sensors that are not connected are now logged as "not connected" at info level instead of as a yellow "INVALID" warning, so an unused sensor input no longer looks like a fault in the Debug Log
- Renamed CMD `0x31` from "Water Temperature Reading (alt)" to "Water Temperature Reading (unclamped)" in the log and PROTOCOL.md. It carries the same °C reading as CMD `0x16`, but appears to pass an unwired sensor's out-of-range value through where `0x16` clamps it to 0
### Fixed
- Fixed a temperature sensor with nothing wired to it being reported as 0°C on the controller's CMD `0x16` reading, which published 0°C to Home Assistant on systems whose water temperature comes from a heater. A 0 now counts as a real 0°C only when the controller's CMD `0x31` reading confirms the sensor is connected
- Fixed a temperature sensor that stops reporting keeping its last reading forever on the home page, in `/status` and in Home Assistant. It now shows as not connected, and Home Assistant shows it as unknown, which also clears a 0°C left over from earlier firmware
- Fixed the home page labelling temperature readings °F on systems set to Fahrenheit, though the bus always reports them in °C (the scale only changes the Touchscreen's display). Readings are now converted to °F for display; `/status` and Home Assistant still use °C
- Widened the not-connected threshold from 160°C (`0xA0`) to 128°C (`0x80`), as the value an unwired sensor reports wanders (`0xA6`–`0xB9` seen so far) and came close to the old limit

## [1.21.2] - 2026-11-01
### Fixed
- The automatic firmware update check now runs every 12 hours, as intended. A 32-bit overflow in the interval conversion meant it ran about every 4 minutes, fetching GitHub's release feed that often since v1.10.0 and, since v1.21.0, sending an anonymous usage ping just as often
- The scheduled update check and usage ping now wait for WiFi to connect instead of running without it. Before, if the network wasn't up 30 seconds after boot, the check failed and showed "GitHub release check failed", and the boot usage ping was skipped

## [1.21.1] - 2026-11-01
### Fixed
- The Debug Log download header now gives the capture times' UTC offset (e.g. `UTC+11:00`) instead of the browser's timezone name (e.g. `Australia/Melbourne`), which named a city and showed roughly where the user is in a file meant for public bug reports

## [1.21.0] - 2026-11-01
### Added
- Added a Debug Log page to the web UI (`/log_view`) that shows the device's log live in any browser, including the `RX MSG` line for every bus message, so a log can be captured without a TCP client on port 7373. Lines are coloured by log level, and the page has Pause, Clear, a view filter and a **Download** button that saves the capture as a `.txt` file in the port 7373 format. The capture is kept only in the open tab (up to 50,000 lines), and gaps from dropped lines or a reconnect are marked in it. The download starts with a summary for bug reports: firmware version, uptime, memory, WiFi signal (marked "weak" below -75 dBm), the number of heaters, solar and separate pool/spa modes, and each device seen on the bus with its firmware version and decoded/unknown message counts, and the signatures of all valid but undecoded frames, most hits first. Network names, IP addresses and serial numbers are left out. Hex frames can also be sent to the bus from the page for testing. Only pages served by the device itself can connect, so another website open in the browser can't read the log or send to the bus
- Added `heaters_configured`, `has_solar` and `wifi_rssi` to the `/status` JSON. Each is `null` until it is known
- Added an **Automatically check for new releases** checkbox to the `/update` page. Untick it to stop the 12-hourly check of GitHub for new releases; the **Check for updates** button and Home Assistant's check button still work while it's off
- **Added anonymous usage reporting, on by default.** With each firmware update check (shortly after boot, then every 12 hours), the device sends a random install ID and its firmware version to `https://api.poolcontrol.io/v1/usage`, so the project can see how many devices run each release. The server adds only the country and continent. Nothing about the pool, the bus, the network or the hardware is sent, and the ID is not derived from the MAC address or serial number. Turn it off with the **Participate in anonymous usage reporting** checkbox on the `/update` page; the device then has the server delete everything it holds for that device. See [Usage Reporting](README.md#usage-reporting) in the README for the full details
### Changed
- The **Check for updates** button on the `/update` page now runs the check in the background, the same way Home Assistant's check button does, and the page shows "Checking…" until the result arrives. The rest of the web UI no longer stalls for up to 15 seconds while GitHub is queried. Like the Home Assistant button, it also restarts the 12-hour automatic check interval
### Fixed
- Fixed log lines longer than 255 characters running into the next line on the port 7373 TCP output, because cutting them short dropped the line ending
### Security
- Fixed the Internet Gateway's WiFi password appearing in the log when the Touchscreen sends it to the Gateway. The decoded line already hid it, but the raw hex `RX MSG` line showed every byte. The password bytes are now shown as `**` in the `RX MSG`, `TX` and loopback hex lines, so they no longer reach the serial console, port 7373 or the Debug Log page

## [1.20.1] - 2026-10-31
### Added
- Added automatic rollback of firmware updates: if a newly installed version crashes or restarts within its first minute, the device boots back into the previous version. This lives in the bootloader, which updates never replace, so existing devices only get it after one USB flash
- Added the bootloader version to the home page and the startup log, with a note on whether it supports update rollback, so you can tell whether a device still needs that USB flash
### Fixed
- Fixed the heater and Pool/Spa mode MQTT commands accepting a partial or empty payload, e.g. clearing a retained heater command with an empty message switched the heater on. Payloads must now match in full, as the light and valve commands already do
- Fixed an interrupted firmware upload from the web page (a dropped connection or a closed tab) leaving the web server stuck in a loop until the device was restarted. The upload is now abandoned when the connection closes or stalls for longer than the 2-minute upload limit
- Fixed retained MQTT commands being re-run every time the device reconnected to the broker, e.g. a retained reboot command caused a boot loop and a retained heater command switched the heater back on after every reconnect. Retained messages on command topics are now ignored with a warning, while live commands work as before
- Fixed MQTT command handling reading past the end of the topic when parsing it or logging an invalid one, because the topic isn't NUL-terminated. Not reachable with the current subscriptions, but it would have been with a wildcard subscription
- Fixed WiFi networks with a 32-character name (the maximum) or a 64-hex-digit raw key as the password never connecting, because the last character was dropped when the credentials were saved
- Fixed the pump's speed and power showing their last value indefinitely after the pump stopped sending them while the Filter channel stayed on, e.g. when the pump is unplugged or has failed. The firmware now sets both to 0 once no reading has arrived for 3 minutes (three missed cycles), as it already did when the Filter channel turned off. The Filter channel's state (e.g. High) is left as it is, so Home Assistant can flag a pump that is set to run but reports 0 RPM and 0 W
### Security
- Enabled the compiler's stack protector, so a stack buffer overflow now stops the device with a crash report naming the function, instead of silently corrupting memory

## [1.20.0] - 2026-10-30
### Added
- Decoded the Mode register (`0x65`, slot `0x00`), the Touchscreen's copy of the Pool/Spa mode with the same encoding as CMD `0x14`. It is now logged (e.g. `Mode register - Spa (0x00)`) instead of as an unhandled register. Earlier captures had only seen it read Pool, so its Spa value (`65 00 00`) was recorded on the Unknown Messages page. A sweep of 60 registers read in Pool and in Spa found only it and the Active Favourite register (`0x20`) changing with the mode. A decoder replay test (`mode_register.txt`) covers it following mode changes
- Decoded register `0x64` (slot `0x00`) as the Touchscreen's "Use separate pool and spa modes" setting (`0x00` = No, `0x01` = Yes). It is now logged (e.g. `Separate pool/spa modes - Yes (0x01)`) instead of as an unhandled register. A decoder replay test (`separate_pool_spa_modes.txt`) covers both values
- Decoded registers `0xAC`–`0xB3` (slot `0x0D`) as the channel-to-light-zone map: one register per channel holding the 0-based light zone the channel drives, or `0xFF` for a channel that is not a light. They are now logged (e.g. `Channel 3 light zone - Zone 1`) instead of as unhandled registers. Two installs agree: each Light Zone channel maps to an enabled zone and every other channel reads `0xFF`. A decoder replay test (`channel_light_zone.txt`) covers both installs
- The status page and `/status` JSON (`separate_pool_spa_modes`) now show the "Use separate pool and spa modes" setting. When it is off, Home Assistant now matches the Touchscreen, which then has no Pool/Spa mode, hides the favourites other than All Off and All Auto, and keeps a single (pool) setpoint per heater. The Mode select and each heater's Spa Setpoint are removed, and the Favourite select offers only All Off and All Auto. They come back in full if the setting is turned on again. The firmware reads the setting at startup rather than waiting for the Touchscreen's ~8-minute register cycle; until it is known, the Mode select is offered as before
- PROTOCOL.md now notes that the Touchscreen accepts the payload-less toggle form of CMD `0x15` from `0xAC1D`, and that it tracks the heater's on/off state from the heater's CMD `0x12` broadcasts. When collisions swallow those broadcasts, it can leave Spa with the heater still on
- PROTOCOL.md notes that on one install every mode switch set the Filter channel to High, whatever it had been. This may be a per-install setting and needs confirming elsewhere
- PROTOCOL.md now gives the Genus Heater's (`0x0070`) CMD `0x0A` firmware version (payload `14 00 14`, v20.0) in place of a note saying the firmware only logged it. The firmware already recorded every device's version for the status page's device list
- The firmware now announces its own version on the bus, so the Touchscreen lists the bridge among its devices, as `Other Device (2753,13)` with its version. It broadcasts a CMD `0x0A` Firmware Version frame from its address `0xAC1D` about 5 seconds after startup and then every 60 seconds, as the other devices repeat theirs. The frame carries the release's major and minor version (e.g. `v1.19.0` is sent as 1.19); an untagged build sends 0.0
- PROTOCOL.md now documents the commands the RolaChem sends from its own screen. Its Pool/Spa control sends the same CMD `0x15` mode toggle as the Connect 10's button. Its Manual On / Off / Auto pump setting sends a new CMD `0x11` Pump Toggle Request to the Touchscreen, which steps the Filter channel one state, as a `0x10` channel toggle does. Saving a setup change sends a new CMD `0x13` Chlorinator Change Notice, followed by its status, firmware version (2.1, seen nowhere else) and setpoints, and the Touchscreen answers with its mode and channel status. It also notes that a setpoint changed at the screen is broadcast at once, and that pH/ORP readings stop from entering setup until the pre-purge that follows has finished. A decoder replay test (`rolachem_controls.txt`) covers the capture
- Each channel in the `/status` JSON now includes `active`, whether its output is running. For a dedicated Solar channel, `state` is the selected mode and `active` is whether the Solar pump is actually running
### Changed
- CMD `0x1A` turns out to be a heater toggle, and is now logged as `[Touch Screen -> All Heaters] Heater toggle command` in place of `Pre-valve-command frame`. Address `0x007F` is now shown as All Heaters instead of Internal Control. Injection tests on an install with an ICI gas heater showed that each `0x1A` toggles the heater, which reports the new state in its CMD `0x12` status and Heater 1 State register (`0xE6`). Decoder replay sample: `heater_toggle.txt`
- CMD `0x41` turns out to be heater-related, not a valve command, and is now logged as `Heater target state - heater 1, On` in place of `Valve actuator command - group 1, position 1`. What it does is unknown: the ICI gas heater that `0x1A` toggles ignores it. The Touchscreen sends the `0x1A`/`0x41` pair in a mode change only when the new mode needs the heater switched. A `0x41` naming a heater other than 1 is now flagged as undocumented
- Device firmware versions (CMD `0x0A`) are now kept in one place, the list of devices seen on the bus, instead of in separate fields for the Touchscreen, Controller, Chlorinator and Internet Gateway. The `/status` JSON's `internet_gateway.firmware_version` and `touchscreen.version` are unchanged, and now read from that list. The Controller and Chlorinator fields were never shown anywhere, and the Chlorinator one missed a VX 11S chlorinator at `0x0081`
- PROTOCOL.md now notes that a CMD `0x15` mode switch sets the Active Favourite register (`0x20`) to Pool or Spa, and that switching the heater outside a mode change clears it, as a manual channel change already did. A decoder replay test (`active_favourite.txt`) covers both
### Fixed
- Fixed bus commands and register requests being lost when they collided with another device's frame. The firmware now waits for the bus to be quiet before sending, then checks the echo of its own frame; if another device talked over it, it logs `TX collision`, backs off for a random, growing delay and retries, up to 4 attempts. Previously it sent regardless of bus traffic, which corrupted most of the resyncs seen after its own sends in round-14 captures (e.g. register requests landing on the Touchscreen's replies)
- Fixed the chlorinator's pH and ORP readings showing their last value indefinitely after the chlorinator stopped sending them. The firmware now clears a reading once none has arrived for 3 minutes (three missed cycles), so Home Assistant shows it as Unknown and the status page hides it until the next reading. The cleared state is what the retained MQTT message holds, so a Home Assistant restart doesn't bring the old value back
- Fixed the status page and `/status` JSON hiding the chlorinator's pH and ORP setpoints whenever there was no current reading, e.g. while the chlorinator was purging. The setpoints are now shown whenever they are known, with a dash in place of a missing reading (e.g. `pH — (setpoint 7.4)`). MQTT already published them separately
- Choosing the mode the pool is already in (e.g. Pool while in Pool) no longer switches it to the other mode. Tests showed the Touchscreen treats every CMD `0x15` as a toggle, whatever its payload byte holds, so an automation that set Pool every morning would flip a pool already in Pool to Spa, moving the valves and turning the heater on. The firmware now sends `0x15` only when the requested mode differs from the current one, and ignores the command until the current mode is known. To keep that window short after a restart, the firmware reads the Mode register (`0x65`) about two seconds after startup, retrying a few times, instead of waiting up to a minute for the Touchscreen's next CMD `0x14` broadcast. The decoder now takes the mode from that register's reply as well as from `0x14`. The decoder no longer takes the mode from a `0x15` either, only from the `0x14` that follows. As `0x15` names no mode, the firmware now sends it in the form with no data that the Connect 10's Pool/Spa button sends, instead of with a mode byte the Touchscreen ignores. `0x15` is now called the Mode Toggle Command, and logged as `Mode toggle command - payload 0x01` in place of `Mode set command - Pool`. PROTOCOL.md documents the toggle behaviour, including that the byte is ignored altogether: `0x02`, `0x7F` and `0xFF` toggled the mode as well. A decoder replay test (`mode_toggle.txt`) covers it
- PROTOCOL.md no longer says `0x41` drives the pool/spa valve actuators. The Connect 10 drives them from the CMD `0x14` mode broadcast, and re-applies the position on every `0x14` from any source address. As a result, the valves cannot be held against the mode from the bus, and no frame reports where they actually are. This explains why a switch to Pool sometimes carried no `0x1A`/`0x41`: the heater was already off. Decoder replay samples cover the valve and heater captures (`valves.txt`, `heater_commands.txt`)
- PROTOCOL.md no longer says the chlorinator's CMD `0x12` status byte is an Off/Auto/On operating mode. On the RolaChem it stayed the same while its pump setting, the Filter's state, Pool/Spa mode and several setup settings changed, so its meaning is now listed as unknown, with the values seen from each chlorinator. The decoder now logs the raw value (e.g. `Chlorinator status - 0x00`) in place of `Chlorinator status - mode=Off (0x00)`
- PROTOCOL.md no longer says registers `0xB8`/`0xB9` (slot `0x0B`) read `0x01` on every install. One install reads `0x00`, in Pool and Spa alike
- PROTOCOL.md no longer says the slot `0x0D` registers `0xAC`–`0xB3` and `0xC0`–`0xC3` only ever read `0xFF`. `0xAE`/`0xAF` read light zone numbers and `0xC0`–`0xC3` read `0x00`. Each set of four rows is now merged into an 8-register, one-per-channel block, and `0xBC`–`0xC3` is still unknown
- Fixed the light and valve MQTT commands accepting a partial payload as a state, e.g. `O` as On or an empty payload as the first option. Payloads must now match a state name in full, ignoring case, as the pump-mode select's already did
- Dedicated Solar activity now comes from Connect 10 `0x0062` CMD `0x12` payload byte 1 bit 2. CMD `0x2C` only supplies mode: its byte 12 remained `02` during physically confirmed running and stopped states, so treating it as activity could leave Solar permanently active
- Publish both temperature sensors independently. Publishing sensor 1 no longer suppresses sensor 2, and invalid/missing current samples cannot republish cached values as new. Fresh unchanged temperatures and pump reports reach MQTT; temperature and RPM discovery enables measurement statistics and repeated-sample recording in Home Assistant


## [1.19.0] - 2026-10-19
### Added
- Cleaning channels now get a Mode select in Home Assistant (e.g. "Cleaner Mode"), like the Filter channel's. It sets the channel directly to Off, Auto or On with CMD `0x0F`, instead of stepping it round with the toggle button. Like the Filter select, it only changes once the Touchscreen reports the new state
- Filter and Cleaning channel entities in Home Assistant now have their own icons: `mdi:air-filter` for Filter and `mdi:vacuum` for Cleaning, on the state sensor, toggle button, Active sensor and Mode select. Icons customised in Home Assistant still take precedence
- A channel's Active sensor in Home Assistant now shows Running / Not running instead of On / Off (`device_class: running`), so a dashboard tile highlights it while the channel is actually running
- A channel's state sensor and Mode select now carry the channel's state JSON as attributes, including a new `running` attribute (`Running` / `Not running`) and the power readings, so a single dashboard tile can show the mode and whether it is running, e.g. `state_content: [state, running]` shows `Auto · Running`
### Changed
- Every command the firmware sends on the bus now comes from its own address (`0xAC1D`), instead of pretending to be the Internet Gateway (`0x00F0`) or the Touchscreen (`0x0050`). This covers channel toggles (`0x10`), favourites (`0x2A`), Pool/Spa mode (`0x15`), light state, colour and resync (`0x3A`, `0x3C`), heater on/off and setpoints (`0x3A`, `0x19`), valves (`0x28`) and register reads (`0x39`). The Touchscreen (firmware 2.8) acts on them all from this address. PROTOCOL.md and the README now say so in place of the old impersonation notes
- A register read request (CMD `0x39`) for an unknown register is no longer recorded on the Unknown Messages page. The Touchscreen's `0x38` reply holds the same register and slot plus the value, and is still recorded as unhandled, so each unknown register the Internet Gateway polls now shows up once instead of twice. The request is still logged (e.g. `Register read request - 0x89/0x02`)
- The TCP debug port (7373) no longer sends each bus message as a bare hex line after its log output. The frame is already shown in the decoder's `RX MSG` log line, so it appeared twice. The connect banner and the README's example session now describe the `RX MSG` lines
### Fixed
- PROTOCOL.md no longer describes the Firmware Version broadcast (CMD `0x0A`), or the Internet Gateway's CMD `0x12`, as sent only at device startup. Both repeat about once a minute. The `0x0A` section now notes that on one install the Connect 8/10 and RolaChem never send `0x0A`, even when the Touchscreen reboots


## [1.18.0] - 2026-10-17
### Added
- Decoded the Valve State registers (`0xE0`–`0xE7`, slot `0x02`), one per valve zone, holding the same Off/Auto/On value as the valve's slot in CMD `0x27`. The Touchscreen's replies are now logged (e.g. `Valve zone 1 state - Auto`) instead of as unhandled registers, and the Internet Gateway's polls for them no longer fill the Unknown Messages page. A value for Valves 3–8, or outside Off/Auto/On, is flagged as undocumented. A decoder replay test covers each valve being switched
- Decoded the Internet Gateway's interface status flags (CMD `0x37` network config, byte 13): Enabled, Initialised and Linked, the first three rows of the Touchscreen's Network status page. Linked shows whether the interface is connected to a network, independent of the IP address it reports. The flags are logged with each network config (e.g. `Internet Gateway IP (WiFi) - 192.168.0.23, signal level: 36, enabled: yes, initialized: yes, linked: yes`) and reported in the status API. A decoder replay test covers the WiFi losing its network and the unlinked wired interface
- Decoded the Touchscreen's Internet Gateway Info Request (CMD `0x36`), which asks the Gateway for one item: its serial number, its comms status, or the network config of its Wired or WiFi interface. The same CMD carries the Touchscreen's Reconnect button (item `0x03`). A request for item `0x05` returns the Gateway's firmware version, now logged as e.g. `Internet Gateway firmware version - 5.1`. Both are now logged (e.g. `Internet Gateway info request - Network config (WiFi)`, `Internet Gateway reconnect command`) instead of reported as unhandled. The Gateway answers with the existing CMD `0x37` messages, whose first byte is now documented as the item ID. PROTOCOL.md documents the request/reply pairing and which Touchscreen Gateway page sends which request, and a decoder replay test covers every item
- Decoded the Heater 1 and Heater 2 Power Channel registers (`0xCA` and `0xCD`, slot `0x00`): the controller channel each Connect Inbuilt heater is wired to. The Touchscreen's broadcasts are now logged (e.g. `Heater 1 power channel - Ch7`, or `none` for a second heater with no channel assigned) instead of as unhandled registers, and PROTOCOL.md documents both. A decoder replay test covers channels 4, 7 and 8 and the no-channel case
- Decoded the Viron Gas Heater's (`0x0071`) own broadcasts. Its CMD `0x12` status now goes through the gas-heater decoder, so Heater 1 shows its on/off state and the gas-heater details (burner, water flow, lockout, service) in Home Assistant, and its CMD `0x17` spa/pool setpoints update Heater 1 on single-heater installs. Previously both appeared on the Unknown Messages page. PROTOCOL.md documents the Viron's CMD `0x12`, `0x16` and `0x17` frames
- Decoded the Touchscreen's Valve Sync (CMD `0x25`), the valve counterpart of the CMD `0x0D` active channels bitmask. It is now logged as the active valves (e.g. `Active valves - 0x01 [-1]`) instead of reported as unhandled
- Added decoder replay tests for the valve zones, from captures of valves being configured and switched: the CMD `0x27` two-slot broadcast (including unused slots and the Auto state) and CMD `0x25` with no, one and both valves active.
- Decoded the Valve Configured registers (`0x26`–`0x2D`, slot `0x02`), one flag per valve zone that matches the configured flag in CMD `0x27`. The Touchscreen's broadcasts are now logged (e.g. `Valve zone 1 configured - Yes`), and the Internet Gateway's polls for them no longer fill the Unknown Messages page
- Decoded the Timer Configured registers (`0xE8`–`0xF7`, slot `0x03`), one flag per timer that is set while the timer has a schedule and cleared when it is disabled at the Touchscreen. The Touchscreen's broadcasts are now logged (e.g. `Timer 1 configured - Yes`) instead of as unhandled registers. A decoder replay test covers a timer being configured and then disabled
- Decoded Channel Category `0x05` as Secondary Heater, the category the Touchscreen reports for a Secondary Heater channel (type `0xFB`). It is now logged as `Channel 8 category - Secondary Heater (5)` instead of `Unknown 0x05`, and no longer fills the Unknown Messages page. Any other unrecognised category is still flagged. A decoder replay test covers the Heater and Secondary Heater channels
- Decoded the Heater 2 Configured register (`0xCC`, slot `0x00`), set while a second heater is configured. The Touchscreen's broadcasts are now logged (e.g. `Heater 2 configured - Yes`) instead of as an unhandled register. PROTOCOL.md now explains that this flag decides whether the Touchscreen's periodic dump carries the Heater 1 or Heater 2 registers. A decoder replay test covers a second heater being removed
- Decoded the Heater 1 Type register (`0xC8`, slot `0x00`): none, Genus (Gas) or Connect Inbuilt. The Touchscreen's broadcasts are now logged (e.g. `Heater 1 type - Connect Inbuilt (3)`) instead of as an unhandled register, and any other value is flagged as undocumented. PROTOCOL.md also documents that only a Connect Inbuilt heater takes a controller channel, and lists the unknown heater registers `0xC9`, `0xCA` and `0xCD`, which are only answered while their heater is configured. A decoder replay test covers Heater 1 being removed, set to Genus and set back to Connect Inbuilt
- Logged the Viron Chlorinator's two unidentified slot-`0x0B` registers, which it sends in reply to the Internet Gateway's polls: `0xE9` as `Unknown countdown` (shown in minutes and seconds, at 300 units per minute) and `0xEA` as `Unknown value`. Their meaning is still unknown, so every reply is also recorded as undocumented on the Unknown Messages page instead of being logged as an unhandled register. PROTOCOL.md documents both as tentative (#79)
### Changed
- The status API's `internet_gateway` object now reports each Gateway network interface separately: `wired` and `wifi`, each `{ip, signal_level, enabled, initialized, linked}` or `null` until the Gateway reports it. These replace the single top-level `ip` and `signal_level` fields
- The heater configuration now comes only from the Touchscreen's heater configuration registers (Heater 1 Type `0xC8`, Heater 2 Configured `0xCC`), and nothing about the heaters is assumed until they arrive. The register requester asks for both until they are received, whether or not an Internet Gateway is present, so they normally arrive within about a minute of startup (#125):
- Heater 1's on/off state comes from the Connect 8/10's heater bit only when Heater 1 is Connect Inbuilt. A Genus (smart-control) heater's own status always sets Heater 1, as a Genus heater can only be Heater 1. Until `0xC8` arrives, the Connect 8/10's heater bit is not used
- On installs without an Internet Gateway, the register requester only asks for the setpoints of a heater the registers say is configured. Before, it asked up to 5 times for each, including heaters that aren't configured, which the Touchscreen never answers
- The Valve Label registers are now decoded as an 8-register block (`0xD0`–`0xD7`, slot `0x02`) instead of just Valves 1–2, so the Internet Gateway's polls for `0xD2`–`0xD7` no longer fill the Unknown Messages page. Only two valve zones are supported, as CMD `0x27` has only ever carried two slots, so anything that would mean a third zone is now logged as a warning and flagged as undocumented: a non-empty label for Valves 3–8, Valve Configured set for Valves 3–8, or a CMD `0x27` with more than two slots
- The Valve State Broadcast (CMD `0x27`) is now decoded as a single layout, dispatched on the CMD byte, instead of as two fixed frames. The old short "startup" frame turns out to be the same message with a slot count of zero, which is what the Touchscreen sends while no valve zone is configured; configuring a valve takes the count straight to two. A zero-slot broadcast now clears the valve slot count, so the web UI lists no valves. The log now matches the channel status layout, with one row per slot including unused ones. PROTOCOL.md documents the layout, when the Touchscreen sends `0x27` and `0x25` (they join its status cycle only once a valve zone exists), and how they pair with CMD `0x0B`/`0x0D`
- CMD `0x12` Device Status is now dispatched on the CMD byte and routed to the right decoder by source address, instead of matching ten fixed per-device frames. Frames are no longer rejected for an unexpected length byte, as each decoder already checks the payload it reads. Unhandled `0x12` frames now log the command as "Device Status" rather than "Status/Other"
- The HiNRG and ICI gas heater status decoder now flags a non-zero byte 10, 12 or 13 as undocumented, matching the Genus heater decoder; these bytes have only ever been seen as `0x00`
### Fixed
- Internet Gateway (CMD `0x37`) messages are now routed by their item ID (byte 10) instead of their LENGTH byte. The firmware-version reply has the same LENGTH as a comms status, so it was decoded as comms status `261 (Unknown)` and that value was stored as the Gateway's comms status until the next real one. An unknown item is now logged and recorded as undocumented without touching state
- The Internet Gateway's wired interface no longer overwrites its WiFi address. A CMD `0x37` network config names the interface it describes, Wired or WiFi, and the decoder used to store every report as the Gateway's single IP. When the Touchscreen asked for the wired interface, its `0.0.0.0` replaced the WiFi IP until the next WiFi report. Each interface is now stored separately, and the log names the interface (e.g. `Internet Gateway IP (WiFi) - 192.168.0.23`)
- A heater that isn't configured no longer appears in Home Assistant or on the web page. The Touchscreen and the Connect 8/10 still send setpoints and a heater bit with no heater configured, which created a phantom "Heater 1". Heater entities and the web page's heater list now include a heater only once the heater configuration registers (`0xC8`, `0xCC`) say it is configured. When they say a heater isn't configured, its Home Assistant entities are removed, including any left on the broker by earlier firmware or an earlier configuration (#125)
- A Genus (smart-control) heater's own setpoint broadcast (CMD `0x17`) is applied to Heater 1 again once the second heater is removed. Whether a second heater is configured now comes from register `0xCC`; before, anything ever seen about Heater 2 stopped these setpoints being applied until the next restart. They are applied only once `0xCC` has been received (#125)
- A second heater's power channel (Secondary Heater, `0xFB`) is now handled like the first heater's (Heater, `0xFD`). It was published to Home Assistant as an ordinary channel named "Secondary Heater", with state, toggle and Active entities, and listed with the ordinary channels on the web page. It now gets only its power settings, named "Heater 2". Heater channel names now come from the channel type (Heater = Heater 1, Secondary Heater = Heater 2) instead of counting heater channels. State entities already published for that channel stay on the broker until removed in Home Assistant
- Dedicated Connect 10 Solar channels (`0xFC`) now report their selected Off/Auto/On mode and live output activity from CMD `0x2C`. Their CMD `0x0B` tuple remains `FC 00 00` even while Solar is running (and CMD `0x0D` omits it), so CMD `0x2C` is treated as the authority: neither CMD `0x0B` nor the Channel State register (`0x8C`+N) overwrites it, and a CMD `0x2C` seen before the channel is known is applied once the Channel Type register or CMD `0x0B` reveals it. The channel type is labelled "Solar Controller" so it can be told apart from a relay-switched Solar channel (`0x08`). An undocumented raw state on the Solar channel's CMD `0x0B` tuple, or an undocumented CMD `0x2C` mode, is still flagged on the Unknown Messages page; the latter no longer discards the output state in the same frame.
- Stopped flagging normal CMD `0x12` device-status values as undocumented. The Touchscreen's status frame sends `0x09` on some installs (as well as `0x01`/`0x05`), and the Connect 8/10's frame sends `0x04` in byte 10 and `0x00` in byte 12, so these were filling the Unknown Messages page. The Touchscreen frame is now logged as "Touchscreen status" rather than "Touchscreen other status", and PROTOCOL.md no longer claims these bytes are constant; what the Touchscreen's value means is still unknown

## [1.17.0] - 2026-10-11
### Added
- Decoded the Touchscreen's Internet Gateway WiFi credential writes (CMD `0x3A`, registers `0xD0`/`0xD1`, slot `0x07`), which are sent when the Gateway's network is changed. The log shows the new SSID and a masked password (length only); previously these were logged as an unknown register write
- Decoded the Connect 8/10's front-panel buttons. The Valve button (CMD `0x29`, which carries the valve index) and the payload-less Pool/Spa toggle (CMD `0x15`, also sent by the ICI Gas Heater) are now logged instead of reported as unhandled. PROTOCOL.md now documents what the Cleaning, Service, Timeout and Auto buttons send
### Changed
- CMD `0x0F` is now logged and documented as "Set channel state" instead of "Chlorinator pump control", as the Connect 8/10's Cleaning button sends it too
- **Breaking (HTTP):** the `/status` JSON resync counter `resyncs.bad_control` is renamed `resyncs.bad_frame_type`, and the matching Unknown Messages reason is now "bad frame type". Bytes 5–6 of a frame are now called the frame type (`80 00` = frame with data, `00 00` = frame with no data) rather than control bytes or "discovery" packets, which better matches what they do
- Message decoder: the pool state mutex take/stamp/snapshot/release boilerplate repeated across ~45 handlers is now two helpers, `state_lock()` and `state_unlock()`. A failure to take the mutex now always logs a warning naming the state being updated (about half the handlers previously failed silently)
- PROTOCOL.md no longer describes CMD `0x38` Register Data as a Touchscreen-only broadcast. An install with an ICI Gas Heater (`0x0074`) shows that heater answering the `0x39` read requests for its own setpoint registers with the Touchscreen silent, so the source address varies while the payload does not. The header-checksum shortcut `LENGTH + 8` is now documented as specific to the Touchscreen's base pattern rather than a property of register messages. No decoder change was needed — CMD `0x38` is already dispatched on `(register, slot)` regardless of source
### Fixed
- Fixed the WiFi config page hanging while it loads the network list. The scan blocked the web server for several seconds, holding up the page's own styles and scripts and every other request. The scan now runs in the background and the page polls `/scan` (which answers 202 until the results are ready)
- Heater setpoints now reach Home Assistant on installs where nothing volunteers them. The register requester never asked for the setpoint registers (`0xE7`/`0xE8` for Heater 1, `0xEA`/`0xEB` for Heater 2), so on a system with no Internet Gateway to poll them and a Touchscreen that does not broadcast CMD `0x17`, they stayed absent until the user happened to change one from Home Assistant — the read-back after a write was the only code that ever requested them. They are now part of the missing-data sweep, per circuit, and are dropped after five unanswered attempts so an unconfigured heater slot does not poll the bus forever. That sweep asks once and nothing re-reads the registers afterwards, so a setpoint later changed at the Touchscreen or on the heater's own panel would still not have arrived: the heater's own CMD `0x17` setpoint broadcast (~every 60 s) is now applied instead of only logged. It is attributed to Heater 1 only while nothing has reported a Heater 2, since the frame does not name a heater slot and a heater device is not always Heater 1 — on a two-heater install it stays log-only and the register broadcasts remain authoritative. A circuit reporting the `0x0A` (10°C) "not plumbed" default is skipped rather than written
### Removed
- update_state_only and update_state_and_publish had no callers, which triggered -Wunused-function. Drop them along with the state_update_fn typedef.

## [1.16.0] - 2026-09-28
### Added
- Direct speed control of the filter pump exposed through MQTT. This works for both single speed and multi speed pumps. When pump state is broadcast for the first time, the system learns what type of pump is installed. This is then stored in NVS so the correct options are presented after a reboot.
- Logs and the web status device list now name the other devices the Touchscreen knows about (relay boards, solar controller and roof sensor, spa and RF remotes, more chlorinator, heater and pump models), mapped from its own device name table
- For the first time this bridge device has been given a device ID. It uses the device ID `0xAC1D`, and the log presents this as 'Pool Controller ESP32'. Currently we only apply this to CMD `0x0F` for pump speed control, instead of impersonating a chlorinator device.
### Changed
- Channel speed states are now reported as "Low", "Medium" and "High" instead of "Low Speed", "Medium Speed" and "High Speed", on the MQTT channel state topic and in the web status JSON. Home Assistant automations or templates that compare against the old strings need updating

## [1.15.0] - 2026-08-16
### Added
- The WiFi station now retries a configured network forever, backing off 1s → 2s → 5s → 15s → 30s and then holding at 60s. Previously it gave up after 10 attempts at a fixed 15s interval, so roughly two and a half minutes of downtime was enough to end the attempt entirely
### Changed
- The SoftAP is now a rescue portal rather than a destination. It runs in APSTA alongside a station that keeps retrying the configured network underneath it, and it is taken down automatically the moment that connection succeeds — so even a device that does surface the portal heals by itself when the network returns, with no visit to the pool equipment. It appears after 15 minutes offline, or after 2 minutes if the access point has actively rejected the stored credentials three times running (a changed password), which is the case where waiting helps nobody. A missing access point never shortens that wait, because a missing access point is what a router reboot looks like
- Startup no longer blocks on WiFi. The bus bridge, TCP server, register requester and energy tasks now come up whether or not the network does, after a bounded 15-second wait for an address. Previously the wait was indefinite, so a controller that reached provisioning mode never started its TCP bridge at all and stayed a captive portal and nothing else. The web UI also starts up front and listens on every interface, so it is reachable as soon as either the station or the portal has an address
### Fixed
- The controller no longer erases its own WiFi credentials during a network outage. After 10 failed reconnects it used to blank the stored SSID and password and reboot, which left it in SoftAP mode permanently and needing manual reprovisioning on site. Any outage past about two and a half minutes triggered it — a router firmware update, or a power cut where the controller finished booting before the router did. Stored credentials are now treated as the source of truth and are never cleared automatically: an access point that is missing or rebooting says nothing about whether they are correct
- mDNS services are only registered on the first connection instead of on every reconnect, which matters now that reconnects are routine rather than terminal

## [1.14.0] - 2026-08-05
### Added
- Added a "Pump Energy" sensor: the cumulative kWh a Viron XT variable-speed pump has drawn, integrated on-device from its own reported watts. It is the one energy figure on the device that comes from real metering rather than an estimate. Published once the pump has broadcast a wattage — a pump that only ever sends speed-only telemetry gets neither this nor "Pump Power"
### Changed
- The pump's power is now reported independently again, through "Pump Power" and "Pump Energy", instead of being folded into the Filter channel's power sensor. Merging them meant a channel had one power source or the other, so an install with a chlorinator (or anything else) sharing the Filter channel could not account for it: the pump's reading always won and the configured estimate was ignored. The two are now separate — "Power: Filter" covers whatever else is wired to that channel, the pump reports itself, and neither includes the other's watts, so both can be used at once. Leave "Power: Filter" at 0 if nothing else shares the channel
- A channel's configured power number is labelled "Power: <name>" again, without the "(ignored: smart pump)" suffix — the estimate is no longer overridden by pump telemetry, so it is never ignored

## [1.13.1] - 2026-08-03
### Changed
- Energy sensors now publish every 5 minutes instead of every 10 seconds, which was flooding Home Assistant's event log and recorder database with rows carrying no extra information. The accumulator still samples power every 10 seconds, so totals are unchanged; 5 minutes matches HA's long-term statistics resolution. A channel also publishes one final value on the sample where it stops drawing, so a run's total lands in the right time bucket
- The Filter channel's power sensor now updates as soon as pump telemetry arrives, instead of waiting for the channel's next state broadcast.
- A channel's configured power number is now labelled "Power: Filter (ignored: smart pump)" while the channel's own device reports real wattage, since the configured estimate is ignored in that case. It stays editable, and the suffix goes away if the reading does.
### Fixed
### Removed
- Removed the standalone "Pump Power" sensor: it duplicated the Filter channel's power sensor, which reports the same pump reading and is paired with an energy sensor that integrates it into kWh for the Energy dashboard. Only a Filter channel can drive a variable-speed pump, so every install with pump telemetry has that channel. Use "Filter Power" and "Filter Energy" instead — a Riemann integral over the old sensor would double-count against "Filter Energy". The retained discovery config is cleared on upgrade, so Home Assistant removes the entity by itself.

## [1.13.0] - 2026-08-02
### Added
- Added configurable power estimates and on-device energy accumulation, exposed to Home Assistant as editable power numbers and read-only energy sensors for the Energy dashboard's Individual devices view — per channel, plus a system baseline covering the idle draw that belongs to no channel (the controller itself, chlorinator standby, and so on) which accumulates continuously rather than being gated on a channel's active state; the power and energy sensors are only created once a channel or the baseline has watts configured.
- Added a "Reset entities" button — on the firmware update page beside Reboot, and as a Home Assistant button — that clears every retained discovery config belonging to this device and restarts, so Home Assistant deletes the entities and re-creates them from the configs published on the next connect. Entity IDs are only assigned when an entity is first registered, so this is what applies the naming change below to an existing install; it also clears entities left behind by earlier firmware, which HA otherwise keeps resurrecting from the broker's retained configs
### Changed
- **Breaking:** Home Assistant entity IDs are now consistent, all of the form `<domain>.pool_control_<mac>_<role>` (`light.pool_control_fe01cc_light_1`, `button.pool_control_fe01cc_channel_5_toggle`, `number.pool_control_fe01cc_channel_5_configured_power`). Previously each entity's ID depended on when Home Assistant first saw it, so an install accumulated several unrelated shapes: some carried the device name twice (`button.pool_pool_controller_fe01cc_reboot`), some were derived from a channel or zone name that can change (`button.pool_pool_controller_fe01cc_jets`), and numbering was spelt inconsistently between entity types (`ch5`, `light1`, `heater_0`). Unique IDs are unchanged, so nothing is orphaned; existing entities keep their old IDs until the new "Reset entities" button is used, at which point dashboards, automations and history referencing the old IDs need updating
- Renamed the device-management entities in Home Assistant's config section so they group together: "System: Check Updates", "System: Update Firmware", "System: Reboot" and "System: Reset HA Entities"
### Fixed
- Fixed the pH and pH Setpoint sensors losing their `ph` device class in Home Assistant, so they showed as plain numbers: the device class was dropped in favour of `unit_of_measurement: "pH"`, but HA's `ph` device class accepts no unit (`DEVICE_CLASS_UNITS` maps it to `{None}`) — pH is dimensionless, so a blank unit is the correct display, not a missing one. Both sensors now carry `device_class: ph` and no unit
- Fixed Home Assistant ignoring the entity ID the firmware asks for: discovery published it as `object_id`, which HA 2026.4 replaced with `default_entity_id`, so on current HA the request was silently dropped and entity IDs were generated from the area, device and entity names instead. Both keys are now published, naming the same entity ID on either HA version
- Fixed Home Assistant showing Pump Speed and Pump Power entities stuck at 0 on installs with no telemetry-reporting pump: the Filter-channel-inactive workaround added in 1.12.0 zeroes the pump's readings because a variable-speed pump loses power with the channel and cannot broadcast its own 0, but it marked both readings valid unconditionally — so on a plain single-speed pump, which never sends CMD 0x3B at all, the first inactive Filter broadcast invented readings from nothing and published the entities. The zeroing is now gated on a genuine pump telemetry message having been decoded (`pump_telemetry_seen`). Devices that already published the entities keep the retained discovery, so those need clearing in Home Assistant once

## [1.12.0] - 2026-08-02
### Added
- Decode new pump telemetry. Cmd 0x3B is extended with two extra bytes of payload that encode the pump's power consumption (fixes #81).
- Added web based flash utility for full firmware loading at: https://marklynch.github.io/pool-controller-code/
### Changed
- Refactored channel types to use a strongly typed `channel_type_t` enum across decoder and state (fixes #84).
### Fixed
- Set pump speed to 0 when the Filter channel is not active (fixes #82).

## [1.11.2] - 2026-07-27
### Fixed
- Fixed light zones 5–8 being dropped on installs that have them: the firmware supported only 4 zones, so the upper half of each 8-wide slot-0x01 light zone register family (0x90 enabled, 0xA0 multicolor, 0xB0 name, 0xC0 state, 0xD0 color, 0xE0 active) fell through as unhandled — a real install was seen reporting zone 5–8 state and color registers hundreds of times per capture. Zones 5–8 now decode and reach Home Assistant like the first four, and the zone index in CMD 0x06 light config, CMD 0x07 color broadcast and CMD 0x3C resync accepts 0x00–0x07 (the resync cap also rejected the firmware's own zone 5–8 Resync buttons) — documented in PROTOCOL.md, where the observations confirming 8 zones replace the previous note that only zones 1–4 had been seen

## [1.11.1] - 2026-07-26
### Fixed
- Fixed heater setpoint changes made from Home Assistant never being confirmed back to it: the setpoint's own register (0xE7/0xE8 for Heater 1, 0xEA/0xEB for Heater 2) is now read back with a CMD 0x39 request a second after the write, since the controller does not announce the change itself and the Internet Gateway's polling cycle turns out to be install-dependent — read-backs are served whether or not a Gateway is present, unlike the requester's existing polling for missing data
- Fixed the Home Assistant Heater 1 switch never following the heater on installs with a dedicated heater device: the gas heater (HiNRG 0x0072 / ICI 0x0074) CMD 0x12 status handler updated the heater's on/off state but only published the Heater 1 Status sensor, so the switch stayed off while the status sensor moved to "Igniting"/"Setpoint Reached"; the switch state is now published from that handler, and the Connect 8/10's own CMD 0x12 heater bit — observed stuck at 0 for the whole time an external gas heater was running, which overwrote the correct value — is ignored once a dedicated heater device (Genus 0x0070, HiNRG 0x0072, ICI 0x0074) has reported its own status, while service mode still comes from the controller either way

## [1.11.0] - 2026-07-21
### Added
- Added a device reboot control: a Reboot button on the firmware-update web page (with confirmation and auto-reload countdown) backed by a new `/reboot` endpoint, and a matching Home Assistant Reboot button via MQTT (`pool/<device_id>/reboot`)
- Decoded the solar protocol messages, previously logged as unhandled: register 0x3A (slot 0x01) is the Solar Setpoint in °C (confirmed by changing the setpoint in the UI and watching the rebroadcast; polled by the Internet Gateway every cycle), CMD 0x2D is the Solar Setpoint Broadcast the touchscreen fires when the setpoint is changed (1-byte °C), and CMD 0x2C is the Solar Status Broadcast carrying the solar mode (Off/Auto/On), a config bitmask (Winter/Summer season, Flush daily, Filter pump required for solar), the temperature differential, and two bytes read as the pool-water/roof temperature readings (byte order unconfirmed) — all three handled log-only and documented in PROTOCOL.md, with the remaining 0x2C unknowns (a byte tracking differential − 3, an always-set bit) flagged for further captures
- Decoded register 0x30 (slot 0x01) as the Current Water Temperature mirror, previously logged as unhandled: the touchscreen mirrors the controller's CMD 0x16 water-temperature reading into this register (same 2-byte {temp1, temp2} payload) for the Internet Gateway to poll each cycle, confirmed by the value tracking the controller's own sensor across captures — including through a temperature change, and staying with the controller's reading when the heat pump's differed — and by installs without a controller temp sensor never answering the poll; handled log-only since CMD 0x16 remains the authoritative state source, and documented in PROTOCOL.md along with a still-unknown register 0x30 slot 0x03 (1-byte, only 0x00 observed) left unhandled so novel values keep surfacing
- Added a per-zone Resync button to Home Assistant for multicolor light zones: pressing it broadcasts the Light Resync Command (CMD 0x3C) for that zone, impersonating the Touchscreen (the only observed sender); the button is created alongside the zone's color effect list — so only multicolor-capable zones on installs with a known light type get one — and is removed if the zone stops being multicolor
### Changed
- Renamed CMD 0x3C from "Light Refresh Command" to "Light Resync Command" in PROTOCOL.md and the decoder to better describe its effect of resynchronizing a zone's light

## [1.10.0] - 2026-07-19
### Added
- Decoded CMD 0x3C as the Light Refresh Command, previously logged as unhandled: a touchscreen broadcast carrying a light zone index that refreshes/resyncs that zone's light, observed during light configuration sessions and color operations — handled log-only with out-of-range zone indexes recorded as "undocumented" entries on the Unknown Messages page; documented in PROTOCOL.md with the exact effect at the light hardware flagged unconfirmed
- Added light color control to the Home Assistant light entities for multicolor zones: each zone whose light is multicolor-capable (and whose system light type is known via register 0xF0) now exposes the model's color list — the SLX or Delta subset of the shared color table — as the light's effect list, with the current color shown as the active effect and color picks sent to the controller as a Gateway-sourced register write; light entity discovery re-publishes automatically if the light type or a zone's multicolor capability changes, and the MQTT light state now uses the canonical color names (e.g. "User 1" instead of "User1") so the reported color matches the effect list
- Decoded register 0xF0 (slot 0x01) as the system-wide Multicolor Light Type selection, previously an unknown register: the light model chosen in the touchscreen's light setup (0x00 = SLX, 0x01 = Delta, 0xFF = no multicolor light), confirmed by switching the type in the UI and watching the register rebroadcast. Surfaced as a "Multicolor Light Type" row on the status page and a `multicolor_light_type` field in the `/status` JSON ("None"/"SLX"/"Delta"); an unmapped model index is shown as "Unknown (0xXX)" and recorded as an "undocumented" entry on the Unknown Messages page — documented in PROTOCOL.md, where the selected model also determines which subset of the shared light color code table applies — the full SLX and Delta color code subsets were mapped by cycling every color on each type, and a Gateway-sourced 0x3A color write was verified working (sets the light and updates the touchscreen)
- Decoded CMD 0x07 as the Lighting Zone Color Broadcast, previously logged as unhandled every ~10 s on installs with a multicolor light: the color companion to the CMD 0x06 light config broadcast ({zone_idx, color} payload), emitted only for multicolor-capable zones, with the color byte mirroring the zone's Light Zone Color register (0xD0+zone, slot 0x01) — handled log-only since the register broadcast remains the state source, with out-of-range zone indexes recorded as "undocumented" entries on the Unknown Messages page; documented in PROTOCOL.md with the color enumeration flagged install-specific
- Decoded the Light Zone Enabled registers (0x90–0x93, slot 0x01), previously logged as unhandled: a 1-byte per-zone flag reporting whether each light zone is configured in the controller (0x01 = configured, 0x00 = not), completing the slot-0x01 per-zone register family alongside multicolor/name/state/color/active. Configured zones are rebroadcast regularly while unconfigured ones only appear at startup or after a configuration change; the flag now drives the zone's configured state (a newly seen zone wakes the register requester to poll its name/color, and an unconfigured zone stops publishing to Home Assistant) — documented in PROTOCOL.md

## [1.9.0] - 2026-07-17
### Added
- Decoded the CMD 0x2B controller heartbeat — a ~60 s unicast from the Connect 10 controller (0x0062) directly to the Touchscreen (0x0050), payload `02 00` in every capture, previously logged as an unhandled frame each cycle. Now handled log-only by `handle_controller_heartbeat`, which records any deviation from `02 00` as an "undocumented" entry on the Unknown Messages page. As one of only two message types the controller sends straight to the touchscreen, it is a prime candidate carrier for a controller-originated state signal such as service mode (documented in PROTOCOL.md)
- Decoded Service Mode: byte 11 of the Connect 10 controller's CMD 0x12 status is a bitfield (bit 0 = heater on/off, bit 1 = service mode), confirmed by a service-mode capture — documented in PROTOCOL.md and surfaced as a new Home Assistant "Service Mode" binary sensor (published on first status frame) and a `service_mode` field in the `/status` JSON
- Decoded the Genus Heater's (Active i25 Evo heat pump, 0x0070) CMD 0x12 device status, previously logged as unhandled: same 4-byte payload shape as the gas heaters with matching heater-on and water-flow bits, but a heat-pump-specific upper-bit set (0x13 observed immediately after a Gateway heater-on command, so bit 4 is read as actively heating rather than the gas heaters' lockout); heater on/off feeds the Heater 1 state in Home Assistant, and any status value outside the observed set — or a non-zero padding byte — is recorded as an "undocumented" entry on the Unknown Messages page — documented in PROTOCOL.md with the tentative bits flagged unconfirmed
### Changed
- Extended undocumented-payload flagging (`record_undocumented()`) across more decoders as protocol-research groundwork toward service-mode detection, so a novel byte value is surfaced on the Unknown Messages page instead of being silently absorbed: CMD 0x26 Configuration (reserved bits 5–7 set, or the documented always-1 bit 0 clear), the Connect 10 controller's own CMD 0x12 status (padding byte 10, state byte 11, and the unknown byte 12 — a likely service/interlock carrier), CMD 0x05 touchscreen ack, CMD 0x37 gateway comms status (codes absent from the known table), the VX 11S v3 chlorine-output byte 12 (to catch a LOW SALT / NO FLOW warning capture), CMD 0x06 light config (out-of-range zone index / undocumented status byte), the CMD 0x27 short-form valve data byte, CMD 0x38 timer day-bitmask bit 7, and the favourite-enable register — documented in PROTOCOL.md
### Fixed
- Fixed register writes made from the Viron Chlorinator's app (light zone on/off and color picks) being logged as unhandled: the chlorinator broadcasts the same CMD 0x3A Register Write the Gateway uses, so the command is now dispatched on its CMD byte regardless of source (handler renamed to `handle_register_write_request`), with the newly observed light-zone-color write target (0xD0–0xD7/slot 0x01) and its app color codes documented in PROTOCOL.md — flagged as an install-specific enumeration since the codes conflict with the reference system's color values
- Fixed channel toggles made at the Connect 10 controller's physical buttons being logged as unhandled: the controller broadcasts the same CMD 0x10 Channel Toggle Command the Gateway uses for remote toggles (same 1-byte channel-index payload), so the command is now dispatched on its CMD byte regardless of source — controller-sourced examples (channel indexes 0x04–0x07) documented in PROTOCOL.md
- Fixed favourite activations made at the Connect 10 controller itself (e.g. All Auto) being logged as unhandled: the controller unicasts the same CMD 0x2A Favourite Control Command to the Touchscreen as the Gateway does for remote activations, so the command is now dispatched on its CMD byte regardless of source and updates the active favourite in Home Assistant — both sources documented in PROTOCOL.md
- Fixed CMD 0x26 Configuration broadcasts being counted as unknown/unhandled on every cycle: the handler returned `false` unconditionally, routing each normal config frame into the Unknown Messages buffer. It now decodes the frame, returns decoded, and records only genuine anomalies (see above), so the unknown-message counter and page reflect real unknowns
- Fixed the inbuilt heater wrongly reporting On while the controller is in service mode with the heater off: the CMD 0x12 status byte was treated as a boolean (any non-zero value = On), so the service-mode value 0x02 read as heater on; the heater state now comes from bit 0 only


## [1.8.2] - 2026-07-16
### Changed
- Decoded the newly discovered CMD 0x15 Mode Set Command: broadcast from the Touchscreen address (0x0050), switches Spa/Pool mode using the same encoding as the 0x14 status (Spa=0x00, Pool=0x01, unlike the inverted 0x2A values), confirmed by injection testing — documented in PROTOCOL.md and decoded into pool state, so mode switches commanded by other senders update Home Assistant immediately
- The Home Assistant Spa/Pool mode select (mode/set) now switches mode with the dedicated CMD 0x15 Mode Set Command instead of activating the Pool/Spa built-in favourites via CMD 0x2A; mode values throughout the code now use the new MODE_SPA/MODE_POOL constants
- Renamed CMD 0x2A from "Mode/Favourite Control Command" to "Favourite Control Command" throughout PROTOCOL.md and the code (handler, pattern constant, comments and logs), since its value space is the favourite slots; the Spa/Pool MQTT mode select is unaffected
### Fixed
- Fixed the Home Assistant "Firmware" update entity reverting to "Update available" (with a live Install button) during the post-flash reboot: the rebooting window now reports as still installing with an indeterminate progress bar, flipping to "Up-to-date" once the new firmware boots and reports its version

## [1.8.1] - 2026-07-16
### Fixed
- Added a logo to the Home Assistant "Firmware" update entity (shown on the Updates page and in the update dialog) by pointing its `entity_picture` at the project favicon hosted on GitHub
- Fixed phantom "Unused" / "Unused Active" Home Assistant entities appearing for unconfigured channels: a channel-state register (0x8C–0x93), which the controller broadcasts for unused channels too, wrongly marked the channel as configured and published discovery for it under the fallback type name "Unused"; a channel is now only marked in use once its type is known

## [1.8.0] - 2026-07-16
### Added
- GitHub firmware auto-update: the device now periodically checks the project's recent GitHub releases (every 12 h, plus shortly after boot) — the latest plus the previous 4 versions, read from the streamed `releases.atom` feed — and can install any of them over-the-air by pulling that release's `pool-controller-update-<tag>.bin` asset directly over HTTPS (`esp_https_ota`), no local file handling needed. The `/update` page gained an "Update from GitHub" section showing whether a newer release is available (with a release-notes link) and a version dropdown to install or roll back to a specific release, with live download progress. A new Home Assistant `update` entity ("Firmware") mirrors the check and installs the latest via the HA *Install* button, reporting installed/latest versions and download progress. Repo, number of versions tracked, check interval, and timeouts are configurable via `FW_UPDATE_*` in `config.h`. (New `firmware_update` module; see OTA_UPDATE.md.)
- WiFi mesh roaming support: on connect the device now scans all channels and joins the strongest AP broadcasting the SSID (instead of the first one found), and advertises 802.11k/v so mesh networks like eero can steer it to a better node while connected
- Decoded the Channel Category registers (0xF5–0xFC, slot 0x01, one per channel: Pool equipment / Light / Controlled Heater Power; only broadcast for in-use channels) — documented in PROTOCOL.md Appendix A and now decoded into pool state instead of being logged as unhandled registers
- Decoded the Active Favourite register (0x20, slot 0x03): reports the currently active favourite/mode using the CMD 0x2A values, with 0xFF = none active (All Off reports as Pool and All Auto as none, since the controller treats them as momentary actions rather than states) — documented in PROTOCOL.md Appendix A and fed into the Home Assistant favourite select, which gains a status-only "No Favourite" option; favourites activated outside HA now update the select (immediately for gateway/MQTT commands, at the next ~8-minute register dump for touchscreen activations)

## [1.7.0] - 2026-07-14
### Added
- Saving of unknown bus messages, added web UI to view them
- Periodic heap-stats logging (free, minimum-free watermark, largest free block) every 5 minutes via a new low-priority `heap_monitor` task, so a slow memory leak or growing fragmentation is visible as a trend in the console/TCP log history before it can exhaust the heap. The home page System table now also shows a Memory row (free / min-free), using the `memory` fields already present in the `/status` JSON.
### Changed
- Note about CMD 0x05 observed with payload 0x00. Added to PROTOCOL.md and new sample trace.
- Note about CMD 0x12 observed with payload 0x01 0x00. Added to PROTOCOL.md and new sample trace.
- Parsing for CMD 0x12 updated so `0x01 0x00` no longer reported as unexpected.
- Full decoding of CMD 0x12 status byte for Gas Heaters (HiNRG `0x0072` and ICI (`0x0074`))
- Rewrote frame level parser to use a sliding window for better resync on errors
- Track frame resync events per failure type (no-start, header/data checksum, control, length, end-byte, overflow) and show the breakdown on the status page, separate from message-level decode errors
- Unknown Messages page now tags each captured frame with its specific reason (no start, overflow, header/data checksum, length, bad framing) instead of a generic "error" chip
- Handlers can now flag recognised frames carrying an undocumented field value via the new `UNKNOWN_REASON_UNDOCUMENTED_PAYLOAD` reason (`record_undocumented()`): the known fields are still decoded/published and the frame is counted as decoded, while the raw frame is surfaced on the Unknown Messages page as a non-error "undocumented" chip (amber, distinct from red framing errors). Applied across the decoders wherever a field value falls outside its documented set: heater 1/2 state (0xE6/0xE9), gas-heater status (0x12), Spa/Pool mode (0x14), touchscreen status (0x12), chlorinator mode (0x12) and pump-mode (0x0F), VX 11S status (0x12), pump speed command (0x18) and buttons (0x1B), mode/favourite command (0x2A), gateway register writes (0x3A), and the register-based channel type/state, light zone state/colour/name, valve state, and channel-status broadcasts (0x0B/0x27/0x38).
- **Breaking (HTTP):** `/status` JSON's `message_counts.errors` (per-type protocol error counters) and `message_counts.error_detail` (introduced in 1.6.0-rc1) are removed, replaced by the new per-type `resyncs` object (`total`, `no_start`, `header_checksum`, `bad_control`, `bad_length`, `bad_end`, `data_checksum`, `buffer_overflow`) emitted by the sliding-window frame parser. Any external consumer reading the old fields needs to switch to `resyncs`.
- Frame parser and decoder now also accept "discovery" packets (control bytes `0x00 0x00`): a shorter 11-byte frame shape with no payload and no data-checksum byte, alongside the existing `0x80 0x00` data packets
### Fixed
- Fixed the home page Temperature row showing nothing useful since the per-source temperature refactor: the page's script still read the removed `/status` field `temperature.current`; it now renders one row per temperature-reporting device (e.g. "Genus Heater Temperature", "Connect 8/10 Temperature 1/2") from the per-device `temperature1`/`temperature2` fields
- TCP bridge no longer hangs when a connected client stalls or dies silently. The client socket is now non-blocking with a keep/drop policy on every send (full send keeps the client; a full send buffer drops the message but keeps the connection; a partial write or hard error drops the client), so a stuck peer can never wedge the bridge task — which is also the only task reading the UART, meaning such a wedge previously froze the whole device with no logs and no recovery. Added TCP keepalive (idle 30s, interval 5s, count 3) so a silently dead peer is detected and the single client slot freed.
- MQTT client is no longer stopped from inside the WiFi event handler on disconnect. `esp_mqtt_client_stop()` blocks waiting for the MQTT task, and calling it from the system event-loop task could stall all further WiFi/IP event processing if the MQTT task was itself stuck on a dead socket during the same outage. The client is now started once on first connectivity and left to esp-mqtt's built-in reconnection, which handles WiFi drops/restores on its own. `mqtt_client_start()` is now idempotent so repeated reconnects are no-ops.
### Security
- Fixed a DOM-based XSS on the home page: channel/zone/valve names read from the bus were injected into the pool status table via `innerHTML`. They are now set with `textContent` so bus-derived strings can never be parsed as HTML/script.

## [1.6.0] - 2026-06-16
### Changed
- Combined the HiNRG and ICI gas-heater status handlers (CMD 0x12) into a single handler matched by either device pattern
### Fixed
- Fixed HiNRG Gas Heater (0x0072) status messages being logged as unhandled: the CMD 0x12 match pattern used the wrong header checksum byte (0x15 instead of 0x14), so the heater's device-side status was never decoded

## [1.6.0-rc1] - 2026-06-10
### Added
- Global protocol-error counters alongside the decoded/unknown totals, broken down by failure type (no start byte, bad control bytes, no end found/buffer overflow, bad framing, length-field mismatch, header checksum, data checksum); exposed in the `/status` JSON (`message_counts.errors` and `message_counts.error_detail`) and the home page Messages row
- Decode Heater 2 pool setpoint (register `0xEA`) in both the touchscreen register broadcast and gateway register-write paths, instead of logging it as an unknown register
- Updated CMD 0x17 to show its payload is Spa and Pool temperature setpoints (see issue #31)
- Added HiNRG Gas Heater (0x0072) support (see issue #31)
- Added per-heater pool and spa temperature setpoints, exposed as separate Home Assistant Number entities per heater ("Heater N Pool/Spa Setpoint"); writable via CMD `0x19` for Heater 1 and register writes `0xEA`/`0xEB` for Heater 2
- Added Heater 2 on/off support: state decoded from register `0xE9` and controllable via the "Heater 2" switch
- VX 11S v3 chlorinator status handler
### Changed
- Combined documentation for heater devices sending cmd 0x16 (water temperature)
- Combined existing heater setpoint temperature handlers
- **Breaking (MQTT/HTTP):** replaced the single global "Pool Setpoint"/"Spa Setpoint" entities with per-heater setpoints. The `pool/<id>/setpoints/state` topic and the global setpoint Number entities are gone, replaced by `pool/<id>/heater/<index>/setpoints/state` and per-heater entities; `GET /status` now carries setpoints inside each `heaters[]` entry instead of a global `temperature` block
- Heater setpoints are now keyed per heater by the controller's registers (`0xE7`/`0xE8` Heater 1, `0xEA`/`0xEB` Heater 2); the physical heater devices' CMD `0x17` broadcasts are now log-only so an unplumbed heater's `0x0A` default no longer clobbers the active setpoint
- Introduce reg_id_t enum for named register IDs
### Fixed
- Configured devcontainer to use ESP-IDF 5.5 for consistency
- Fixed pool/spa setpoint commands having no effect after the per-heater refactor: the device now subscribes to the new `heater/<n>/pool_setpoint/set` and `heater/<n>/spa_setpoint/set` command topics (the old `temperature/...` subscriptions pointed at handlers that no longer exist)
- Fixed phantom "Chlorine Output Level", "Pump Speed" and pH/ORP Home Assistant entities appearing on systems without a chlorinator or variable-speed pump: chemistry and pump discovery is now published lazily on each entity's first valid value instead of unconditionally at MQTT connect, and pH/ORP setpoints report `null` until a real setpoint has been received

## [1.5.1] - 2026-05-19
### Changed
- Increase the timeout and retry count if wifi is not available to 15 second retry and 10 attempts. [#25](https://github.com/marklynch/pool-controller-code/issues/25)

## [1.5.0] - 2026-05-19
### Added
- Added tests runner for message decoder to make it easier to track changes and prevent regressions
- Added GitHub Actions workflow that runs the host-based test suite on every push and pull request
- Added many new unknown registers to PROTOCOL.md
- Added Viron XT Variable Speed Pump support (device `0x00A0`): decodes speed telemetry (CMD `0x3B`)
- Added pump physical speed preset button presses (CMD `0x1B`, mapping Low/Med/High), and controller-to-pump speed commands (CMD `0x18`, mapping Low/Med/High)
### Changed
- Renamed device `0x00A0` from "Internal Salt Cell" to "Viron XT Pump"
- Renamed CMD `0x18` from "Chlorinator Cell Mode" to "Pump Speed Command" in the command name table
- Updated temperature samples by @lawther
### Fixed
- Fixed mixed-validity temperature logging (CMD `0x16` / `0x31`): when one of `temp1` / `temp2` is INVALID the still-valid temperature now logs its decoded °C value rather than a generic `OK (raw 0xXX)` label
- Re-enabled the `test_message_decoder` and `test_mqtt_commands` host-test suites that had drifted out of sync with the current decoder/state and `bus_send_bytes`/`s_pool_state` interfaces, and cleared the `SKIP_LIST` in `run_tests.sh`
- Fixed: ICI Gas Heater setpoints not being saved to pool state by @lawther

## [1.4.1] - 2026-05-19
### Added
- Add support for ICI Gas Heater (0x0074)

## [1.4.0] - 2026-05-19
### Added
- Per-source temperature storage: `temp1`, `temp2`, `temp1_valid`, `temp2_valid` and `single_sensor_source` are now stored directly on each `seen_device_t` entry. Multiple temperature sources (Connect 8/10 + Genus Heater variants) are kept distinct rather than overwriting a single global field.
- HTTP `/status`: each device entry in the `devices[]` array now carries `temperature1` (and `temperature2` for multi-sensor sources like the Connect 8/10). Devices that don't broadcast CMD `0x16` get no temperature fields at all.
- New per-source MQTT temperature entities, discovered lazily on first reading from each `(source, sensor)` pair. Friendly names: "Temp - Genus Heater" for single-sensor sources, "Temp 1 - Connect 8/10" / "Temp 2 - Connect 8/10" for multi-sensor. Entity IDs namespaced by controller, e.g. `sensor.pool_controller_<mac>_connect_8_10_temp_1`.
- Invalid-temperature sentinel: water temperature readings (CMD `0x16` and `0x31`) with a raw value `>= 0xA0` (160°C) are treated as a disconnected sensor — logged as a warning and skipped instead of being stored or published.
- Picked up the previously-unhandled `0x0072` Genus Heater variant of CMD `0x16` (same single-byte layout as the `0x0070` Genus Heater).
### Changed
- Pulled out the water temperature reading (CMD `0x16`) to be source-agnostic — single unified `handle_temp_reading` dispatched on the CMD byte and routed by payload length: 2-byte `{temp1, temp2}` from `0x0062` Connect 8/10 (LEN `0x0E`); 1-byte `{temp1}` from `0x0070`/`0x0072` Genus Heater family (LEN `0x0D`). Removes the `MSG_TYPE_TEMP_READING` and `MSG_TYPE_GENUS_HEATER_TEMP_READING` patterns and the dedicated `handle_genus_heater_temp_reading`.
- Merged CMD `0x31` (Water Temperature Reading alt) into the unified `handle_temp_reading()` — `0x16` and `0x31` share the same `{temp1, temp2}` field layout. CMD `0x16` is the canonical source (writes onto the device entry and publishes MQTT); CMD `0x31` is log-only to avoid dual MQTT updates for the same reading. Removes the `MSG_TYPE_TEMP_READING2` pattern and the dedicated `handle_temp_reading2`.
- MQTT topic split: setpoints (`pool_sp`, `spa_sp`, `scale`) moved from `pool/<id>/temperature/state` to a dedicated `pool/<id>/setpoints/state`. Per-sensor temperature readings publish to `pool/<id>/temperature/<slug>/<index>/state` (multi-sensor) or `pool/<id>/temperature/<slug>/state` (single-sensor), where `<slug>` is derived from `get_device_name()` (e.g. `connect_8_10`, `genus_heater`). **Breaking change for MQTT consumers**: the old `pool/<id>/temperature/state` topic is gone; any HA automation bound to the old "Temperature" sensor entity will need to rebind to the new per-source entities.
- HA discovery for setpoint number entities (`Pool Setpoint`, `Spa Setpoint`) updated to read from the new `setpoints/state` topic.
### Removed
- `pool_state.current_temp` and `pool_state.temp_valid` — temperatures now live per-source on `seen_device_t`. Consumers (MQTT publish, HTTP status, HA discovery) migrated to the per-device fields.
- Global "Temperature" HA sensor entity (`publish_temperature_discovery`) — replaced by per-source entities discovered lazily on first CMD `0x16` reading.
- `HTTP /status` field `temperature.current` — replaced by `temperature1`/`temperature2` on each device entry.
### Fixed
- HA MQTT discovery entity IDs: switched from the unrecognised `default_entity_id` field to `object_id` across all entity types (temperatures, setpoints, pH/ORP, heaters, channels, lights, valves, mode, favourites), so HA now derives stable entity IDs like `sensor.pool_controller_<mac>_orp` instead of falling back to `sensor.unnamed_device_<n>`
- CMD `0x16` (Connect 8/10 variant): byte 11 was previously labelled "unknown — always 0x00", now decoded as a second water temperature (`temp2`).
- CMD `0x31` byte 11: was previously labelled "unknown — always 0xA6 in observed samples", now decoded as the same `temp2` field as CMD `0x16` byte 11. The `>= 0xA0` values (`0xA6`, `0xAD`, `0xAF` observed) are the disconnected-sensor sentinel — confirmed by paired captures where CMD `0x16` byte 11 reads `0x00` in the same cycle.

## [1.3.1] - 2026-05-18
### Changed
- Pulled out the CMD 0x38 and 0x39 to be handled as commands rather than patterns as other devices send these now.
- Pulled out the temperature setpoint command (CMD 0x19) to be source agnostic as the Genus Heater also sends this.
- Consolidated the chlorinator pH/ORP setpoint (CMD `0x1D`) and reading (CMD `0x1F`) dispatch into source-agnostic CMD-byte routing in `dispatch_message`, so the existing four `handle_chlor_{ph,orp}_{setpoint,reading}` handlers now fire for both `0x0090` RolaChem and `0x0084` Viron sources — payload shape `{channel, value_lo, value_hi}` is identical across the two variants, only the source address (and resulting checksum1 byte) differed. Removed the `MSG_TYPE_CHLOR` prefix pattern and the four `CHLOR_*_{SETPOINT,READING}` sub-type pattern constants

## [1.3.0] - 2026-05-18
### Added
- Added handler and PROTOCOL.md §32 entry for the Chlorinator Status Broadcast (CMD `0x12` from both `0x0090` and `0x0084` variants) — 1-byte mode payload, tentatively mapped to the standard `0x00`=Off / `0x01`=Auto / `0x02`=On channel-state convention (marked ⚠️ pending an Off↔Auto↔On transition capture); `handle_chlor_status` logs the resolved mode name and populates new `pool_state->chlor_mode` / `chlor_mode_valid` fields. Updates the §Known Command Bytes `0x12` shared-device table to list five devices and the Chlorinator broadcasts table to include `0x12`
- Added handler and PROTOCOL.md §33 entry for the Chlorinator Firmware Version (CMD `0x0A` from `0x0084`) — structurally identical to the §17 Gateway and §21 Touchscreen firmware-version messages with a 2-byte `{major, minor}` payload; `handle_chlor_version` populates new `pool_state->chlor_version_major` / `_minor` / `_valid` fields and logs the version. Updates the §Known Command Bytes `0x0A` shared-device table to list three devices and the Chlorinator broadcasts table to include `0x0A`
- Added PROTOCOL.md §34 entry for the Temp Sensor Firmware Version (CMD `0x0A` from `0x0062`) — same `{major, minor}` payload shape as the other firmware-version broadcasts; observed sample is v2.6 (`02 06 08`). Populates new `pool_state->temp_sensor_version_*` fields via the consolidated firmware-version handler. Updates the §Known Command Bytes `0x0A` shared-device table to list five devices (now also covering `0x0070` Heatpump explicitly) and the Temperature sensor broadcasts table to include `0x0A`
- Added a `devices` section to the `/status` JSON listing every source address observed on the bus, with resolved name, firmware version (when a CMD `0x0A` has been seen), and per-device `message_counts.decoded` / `unknown` counters — backed by a new `pool_state->seen_devices[]` registry populated in `decode_message`; broadcast (`0xFFFF`) is excluded from the registry
### Changed
- Changed `get_device_name()` to format a self-describing `Unknown 0xHHLL` fallback into a caller-supplied buffer instead of returning NULL, removing the four-branch NULL-handling block in `decode_message()`
- Moved the global decoded/unknown message counters from `tcp_bridge.c` into `pool_state_t` (`messages_decoded_total` / `messages_unknown_total`) and unified global + per-device counter updates in a single mutex-held block at the end of `decode_message`; `tcp_bridge_get_decoded_count()` / `_unknown_count()` and the result-branching at the decode call site removed. Side effect: frames that fail the very first sanity checks (`len < 12`, missing `0x02`/`0x03` framing) no longer count as "unknown" — counts now reflect protocol-level decoded-vs-unknown only, not frame-integrity glitches
- Consolidated the four per-device firmware-version handlers (`handle_touchscreen_version`, `handle_heatpump_version`, `handle_gateway_version`, `handle_chlor_version`) into a single source-agnostic `handle_firmware_version` dispatched on `data[7] == 0x0A` regardless of source — the payload layout (`{major, minor}`) is identical across all five known sources, so per-source patterns and handlers were redundant. The handler switches on source address to populate the appropriate `pool_state->*_version_*` field (touchscreen/temp-sensor/chlorinator/gateway have dedicated fields; heatpump and any future sources are log-only). Removed the four `MSG_TYPE_*_VERSION` pattern constants and the four scattered dispatch entries
- Replaced the eight per-grouping shared-CMD tables in PROTOCOL.md §Known Command Bytes (Register protocol, Device status 0x12, Firmware version 0x0A, Temperature reading 0x16, Temperature setpoint 0x17, Chlorinator cell mode 0x18, plus per-source broadcast tables for touchscreen/temp-sensor/chlorinator/gateway) with a single master "Known Commands" table — one row per CMD byte, with `Direction`, `Variants / Notes`, `Section(s)`, and a new `In code?` column that distinguishes handlers actually implemented in `message_decoder.c` from CMDs that are documented only. Surfaces four doc-vs-code gaps (`0x0F`, `0x18`, `0x25`, `0x28`) at a glance. First step in a planned restructure toward a command-centric doc
- Consolidated the four per-device firmware-version sections in PROTOCOL.md (§17 Internet Gateway, §21 Touchscreen, §33 Chlorinator, §34 Temp Sensor) into a single generic §17 "Firmware Version" with a unified Known Sources table covering all five observed sources (Touchscreen `0x0050`, inbuilt heater `0x0062`, Heatpump `0x0070`, Chlorinator `0x0084`, Gateway `0x00F0`). §21, §33, and §34 fully removed — TOC entries, Quick Reference rows, and the section bodies themselves — leaving numbering gaps that will resolve when the doc is restructured to a command-centric layout. Master CMD table's `0x0A` row now points only to §17. Removes ~125 lines of duplicated content
### Fixed
- Corrected device-address labels in `get_device_name()` and across PROTOCOL.md to reflect new understanding: `0x0062` Temp Sensor → Connect 8/10 Controller (now framed as controller-sourced heater/water-temperature broadcasts rather than messages from an "inbuilt heater"), `0x006F` Controller → Internal Channels (logical destination tag), `0x0070` Heatpump → Genus Heater, `0x0084` Chlorinator → Viron Chlorinator, `0x0090` Chlorinator → RolaChem, `0x00A0` Salt Cell → Internal Salt Cell, `0x00F0` Internet GW → Internet Gateway; renamed `pool_state->temp_sensor_version_*` to `controller_version_*`, `MSG_TYPE_HEATPUMP_*` to `MSG_TYPE_GENUS_HEATER_*`, and `handle_heatpump_*` to `handle_genus_heater_*` to match

## [1.2.1] - 2026-05-17
### Added
- Added register-dispatch entries for Heater 1 state (`0xE6` slot `0x00`) and tentative Heater 2 state (`0xE9` slot `0x00`) so touchscreen CMD `0x38` broadcasts log as `Heater 1/2 state - Off/On` instead of falling through to "Unhandled register"; both are log-only — authoritative Heater 1 state still flows through the CMD `0x12` path that updates `pool_state->heaters[0]`
- Added PROTOCOL.md Appendix A entries for the suspected Heater 2 trio (`0xE9` State, `0xEA` Pool Setpoint, `0xEB` Spa Setpoint) in slot `0x00` — marked tentative (⚠️) based on structural symmetry with the Heater 1 `0xE6`/`0xE7`/`0xE8` trio, a confirmed gateway register-write to `0xEA = 27°C` (CMD `0x3A`), and the matching H2 value in the heater's CMD `0x17` `[H1, H2]` broadcast
### Fixed
- Corrected the §5 Configuration message byte 10 bit 3 interpretation from "heater count (single/two)" to "heater currently active (Off/On)" after direct same-system observation showed bit 3 toggling with heater on/off transitions (heater On → `0x09`, heater Off → `0x01`); `handle_config` now logs `heater=Off/On` and the §5 byte 10 example table is updated accordingly

## [1.2.0] - 2026-05-17
### Added
- Decoded the Internet Gateway Status Broadcast (CMD `0x12` from `0x00F0`) — payload is `{major, minor, embedded_checksum}` where the third byte equals `major + minor`; `handle_gateway_status` now logs the firmware version and validates the embedded checksum, while firmware-version state population remains with §17. PROTOCOL.md §18 promoted from ⚠️ to ✅, with two confirming samples (5.1 → `05 01 06`, 5.0 → `05 00 05`) and a note clarifying that byte 13 is the standard frame checksum, not a data field
### Changed
- Improved unhandled-message logging in `handle_unknown` to include the resolved source/destination device names (via `addr_info`), the CMD byte plus a human-readable name (`get_cmd_name` table covering 0x05–0xFD; CMDs not in the table render as "Unknown CMD 0xXX"), the declared length byte, and the payload section only — making unknown messages triagable from a single log line without duplicating the raw frame already printed as "RX MSG"

## [1.1.0] - 2026-05-16
### Added
- Added device address `0x0070` ("Heatpump", e.g. Active i25 Evo electric heater) to the device-name lookup, plus decoders for its three observed broadcasts: CMD `0x0A` firmware version, CMD `0x16` water-temperature reading (1-byte payload, distinct from the `0x0062` Temp Sensor variant), and CMD `0x17` two-byte `[Heater 1 setpoint, Heater 2 setpoint]` payload
- Added channel type `0xFB` ("Secondary Heater") to the channel-type lookup so channel-status broadcasts decode it by name instead of logging "Unknown (251)"
- Documented the `0x0070` heater variants of CMD `0x16` and `0x17` in `PROTOCOL.md` (§2 and §3) as source-dependent shared command bytes, alongside the existing `0x12`/`0x0A` shared-command tables; added `0x0070` to the device address table and `0xFB` to the §7 channel type list
- Added device address `0x0084` ("Chlorinator 0x84", alternate chlorinator variant mutually exclusive with `0x0090`) and `0x00A0` ("Salt Cell", suspected chlorine generator subordinate to `0x0084`) to the device-name lookup and to the PROTOCOL.md device address table; renamed the `0x0090` lookup string to `"Chlorinator 0x90"` so logs distinguish the two variants
- Added PROTOCOL.md §31 "Chlorinator Cell Mode" documenting the inter-device CMD `0x18` unicast from `0x0084`/`0x0050` to `0x00A0` carrying a 1-byte chlorinator mode (`0x00`=Off, `0x01`=Manual, `0x02`=Auto — tentative pending more captures)
- Documented bits 1, 2 and 3 of the §5 Configuration message byte 10 — bit 1 = mode (`0`=heat, `1`=cooler-only), bit 2 = temperature step (`0`=1°, `1`=2°), bit 3 = heater count (`0`=single, `1`=two heaters) — confirmed by three independent single-bit-toggle captures; `handle_config` now logs all three alongside the existing temperature scale. Corrected the previous (unconfirmed) interpretation of bit 0 as heat/cool — bit 0 was observed to stay `1` across all four samples, so its purpose is now marked unknown

## [1.0.3] - 2026-05-14
### Changed
- Changed log timestamp format from milliseconds since boot (e.g. `(96551957)`) to wall-clock time (`HH:MM:SS.mmm`) — set `CONFIG_LOG_TIMESTAMP_SOURCE_SYSTEM=y` in `sdkconfig.defaults`; timestamps show `00:00:xx.xxx` until SNTP syncs after WiFi connects

## [1.0.2] - 2026-05-13
### Added
- Added support for `0x80` (All Off) mode in favourites — handled in `mqtt_commands.c` (command → wire value), `mqtt_publish.c` (wire value → display name), `message_decoder.c` (decoded mode name), and `mqtt_discovery.c` (HA select option); documented in `PROTOCOL.md` alongside `0x81` (All Auto)

## [1.0.1] - 2026-05-12
### Fixed
- Fixed pH sensor MQTT discovery missing `unit_of_measurement` — `publish_ph_discovery` in `mqtt_discovery.c` now includes `"unit_of_measurement": "pH"`, matching the pH Setpoint sensor; without it Home Assistant displayed the pH reading with no unit despite the `ph` device class
- Fixed `mqtt_publish_light`, `mqtt_publish_heater`, `mqtt_publish_mode`, `mqtt_publish_temperature`, `mqtt_publish_favourite`, and `mqtt_publish_chlorinator` publishing state without `retain=true` — after an MQTT reconnect or Home Assistant restart, these entities showed "Unknown" because no retained message existed to restore state; channels and valves were already retained, so this brings all remaining state topics into line

## [1.0.0] - 2026-04-06
### Fixed
- Fixed `register_requester` directly accessing global `s_pool_state` and `s_pool_state_mutex` — `register_requester_start` now accepts `pool_state_t *` and `SemaphoreHandle_t` parameters, matching the dependency-injection pattern used by the message decoder; `main.c` passes `&s_pool_state` and `s_pool_state_mutex` at startup
- Fixed `send_uart_command` in `mqtt_commands.c` bypassing `bus_send_message` — now calls `bus_send_bytes` (extracted from `bus_send_message`) so MQTT commands get TX-wait, TX LED flash, and hex logging consistent with all other bus writes; removed direct `uart_write_bytes` call and `driver/uart.h` include from `mqtt_commands.c`
- Fixed race condition in `dns_server_stop` — replaced unreliable 100ms `vTaskDelay` + conditional `vTaskDelete` with a binary semaphore; the task signals the semaphore on all exit paths before calling `vTaskDelete(NULL)`, and `dns_server_stop` blocks on it (3s timeout) rather than guessing when the task has finished
- Fixed `/status` handler holding the pool state mutex for the entire JSON build — now takes a snapshot immediately after acquiring the mutex and releases it before any cJSON allocation, eliminating contention with the message decoder under load
- Fixed potential silent truncation of MQTT broker URI — increased `broker_uri` static buffer from 192 to 256 bytes in `mqtt_poolclient.c`; the previous margin was tight enough that a max-length broker hostname with port would silently truncate the URI passed to the MQTT client
- Fixed magic number `8` used as array size for `channels_to_publish` in `handle_channel_status` — replaced with `MAX_CHANNELS` so the array size stays in sync if the constant is ever changed
- Fixed `volatile bool` used for `s_mqtt_connected` and `s_mqtt_started` in `mqtt_poolclient.c` — replaced with `atomic_bool` (`<stdatomic.h>`) which provides correct memory-ordering guarantees on all architectures; `volatile` provides no such guarantees and would be unsafe on multi-core targets
- Fixed `led_flash_rx`/`led_flash_tx` blocking the tcp_bridge task for 50 ms via `vTaskDelay` — moved all flash work (set colour → delay → restore) into a dedicated low-priority `led_flash_task`; callers now post a `led_flash_type_t` to a depth-4 queue and return immediately; if the queue is full under burst conditions the flash is silently dropped rather than blocking bus message processing
- Fixed `tcp_bridge_stop` deleting `s_log_mutex` while the task could still be inside `tcp_bridge_vprintf` holding it — replaced `vTaskDelete(handle)` with a cooperative stop: `s_stop_requested` flag causes the task to exit the loop cleanly, close sockets, and give a binary semaphore before calling `vTaskDelete(NULL)`; `tcp_bridge_stop` waits on the semaphore (3s timeout with forced delete fallback) before restoring vprintf and deleting the mutex
### Security
- Fixed provisioning request buffer too small for max-length SSID (32 bytes) + password (63 bytes) + JSON overhead — increased `HTTP_PROVISION_BUFFER_SIZE` from 200 to 512 bytes
- Fixed channel, light zone, and valve MQTT payloads using `snprintf` with unescaped `name` fields — replaced with `cJSON` construction so names containing `"`, `\`, or control characters produce valid JSON
- Fixed `handle_unknown` heap-allocating a log buffer per unknown bus message — replaced with a stack buffer sized to `3 * BUS_MESSAGE_MAX_SIZE + 1` (769 bytes), eliminating heap fragmentation risk, silent OOM discard, and the signed integer overflow in `3 * len`
- Fixed `malloc(0)` and NULL pointer passed to `esp_wifi_scan_get_ap_records` when a WiFi scan returns zero APs — now returns an empty JSON array early before the `malloc` call
- Fixed dangling pointer in `mqtt_client_init` — `config.username` and `config.password` were stack-allocated fields pointed to directly by the MQTT client config; they are now copied into static buffers (`s_username`, `s_password`) before assignment, matching the existing pattern used for `broker_uri`, `device_id`, and `lwt_topic`
- Fixed provisioning AP password being logged in plaintext at INFO level — removed password from both `ESP_LOGI` calls in `wifi_provisioning.c`, preventing it from appearing on the serial console or being forwarded to any connected TCP log client
- Fixed out-of-bounds read in `tcp_bridge_vprintf` — `vsnprintf` returns the would-be length when the buffer is too small, and that uncapped value was passed directly to `send`, reading past the end of the 256-byte stack buffer; capped to buffer size before sending
- Fixed XSS via unescaped dynamic content in HTML responses — added `html_escape()` helper and applied it to WiFi SSID and MQTT broker in the home page, and broker/username in the MQTT config form; also converted the MQTT config form's `html_fields[1536]` fixed stack buffer to a dynamically-sized heap allocation
- Fixed silent truncation of home page system info, WiFi, and MQTT rows — replaced fixed-size stack buffers (`sys_table[1024]`, `wifi_row[96]`, `mqtt_row[256]`) with heap-allocated buffers sized via `snprintf(NULL, 0, ...)`, matching the pattern used by `get_page_header`/`get_page_nav`; also explicitly null-terminates `ap_info.ssid` before use
- Fixed OTA handler accepting zero, negative, or oversized `Content-Length` values — added validation that rejects requests outside the range 1–`OTA_MAX_FIRMWARE_SIZE` (0x1E0000, matching the partition table) before entering the receive loop
- Fixed race condition in `handle_mode_control_cmd`, `handle_favourite_label`, and `handle_favourite_enable` — `mqtt_publish_favourite` was called with a raw pointer to shared pool state after the mutex was released; all three now capture a snapshot inside the mutex and pass `&state_snapshot`, consistent with every other publish call in the decoder
- Fixed out-of-bounds array writes in light zone register handlers (`handle_light_zone_state`, `_color`, `_active`, `_multicolor`, `_name`) — zone index derived from bus `reg_id` was not bounds-checked before indexing `lighting[MAX_LIGHT_ZONES]`, allowing a crafted or malformed bus packet to corrupt adjacent fields in `pool_state_t`; dispatch table `reg_end` values tightened to `base + MAX_LIGHT_ZONES - 1` and an explicit bounds check added in each handler

## [0.10.0] - 2026-03-12
### Added
- Added sdkconfig.defaults to optimise build, formalise partition table, remove unused code like mdns_cli and enable use of mqtt 5
- Added log messages for discovery requests for valves and lights. Cleaned up logging messages to use info level
- Added binary sensor per channel for active state (`Filter Pump Active: ON/OFF`) alongside the existing mode sensor (`Off/Auto/On/…`) — both read from the same retained MQTT state topic using `value_json.state` and `value_json.active` respectively
- Added Favourites / mode select for Home Assistant — `select` entity with dynamic options: Pool, Spa, All Auto, plus any enabled user Favourites by name; options update automatically as register data arrives
- Added decoder for favourite name registers (0x31–0x38, slot 0x03) and enable-flag registers (0x21–0x28, slot 0x03); names and enabled states stored in `pool_state_t`
- Added favourite polling to `register_requester` — requests missing name and enable-flag registers when no Internet Gateway is present
- Added favourites to `/status` JSON (enabled favourites only, showing index and name)
- Added `active_favourite` tracking: CMD 0x2A (IG→Touchscreen) decoded to record which mode/favourite is currently active; state published to `pool/{id}/favourite/state`
- Added MQTT command topic `pool/{id}/favourite/set` — accepts Pool, Spa, All Auto, or any enabled favourite name and sends the corresponding CMD 0x2A to the bus
- Added favourite discovery re-publishing when names or enable flags change
- Documented CMD 0x2A Mode/Favourite Control command and register layout (0x21–0x28, 0x31–0x38) in `PROTOCOL.md`

### Removed
- Removed dead `handle_register_label_generic` handler — superseded by the specific `handle_favourite_label` and `handle_favourite_enable` handlers; was never re-registered in `REGISTER_HANDLERS` after that refactor

## [0.9.0] - 2026-03-10
### Added
- Extended heater model to support up to `MAX_HEATERS` (2) heaters — replaced flat `heater_on`/`heater_valid` booleans in `pool_state_t` with a `pool_heater_t heaters[MAX_HEATERS]` array; MQTT topics are now indexed (`pool/{id}/heater/0/state`, `pool/{id}/heater/0/set`); heater discovery, state publishing, and `/status` JSON all follow the same lazy/on-discovery pattern used by channels and light zones; a stub for heater 1 logs a warning until its bus protocol is captured
- Expanded unit test coverage in `test/test_message_decoder.c` — added 6 new tests: heater OFF, current temperature reading, channel status (all off), channel status (light zones active), chlorinator pH setpoint, and chlorinator ORP setpoint; all byte vectors taken directly from real bus captures
- Added `test/test_mqtt_commands.c` — 42 host-based unit tests for `mqtt_commands.c` covering heater ON/OFF, heater-1 stub rejection, out-of-range/malformed topic handling, channel toggle, mode switch (Pool/Spa), temperature setpoint (pool and spa), light zone ON/OFF, valve On/Auto, wrong device ID routing, and unknown topic rejection; uses a UART spy to verify the exact bytes written to the bus
- Added `.vscode/tasks.json` with a `Run Tests` task so the host-based test suite can be run from VS Code via Terminal → Run Task or `⇧⌘P` → Tasks: Run Test Task

### Fixed
- Fixed MQTT client logging a spurious "Client asked to stop, but was not started" warning on every WiFi disconnect — `mqtt_client_stop()` now tracks whether the client was ever started and skips the stop call if not, preventing the error from contributing to the retry counter
- Fixed host-based unit tests failing to compile after heater model refactor — updated `mqtt_publish_heater` mock signature, field references (`heaters[0].on`/`heaters[0].valid`), and added missing `mqtt_publish_valve` and `register_requester_notify` mocks
- Fixed test message fixtures in `test_message_decoder.c` using `0x00` for byte[9] (header checksum) — temperature and heater messages now use correct real-world byte values so patterns match and handlers execute; corrected expected device name for `0x0050` from `"Controller"` to `"Touch Screen"`
- Fixed missing `#include <stdlib.h>` in `message_decoder.c` — `strtoul`/`malloc`/`free` were relying on ESP-IDF transitive includes, causing host-based test builds to fail
- Fixed missing `#include <stddef.h>` in `main/mqtt_poolclient.h` — `size_t` was unresolved when the header was included from a host build context not using ESP-IDF transitive includes
- Fixed format specifier mismatch for `temp_c` in `mqtt_commands.c` — `strtol` returns `long` but `PRId32` expects `int32_t`; parse and range-check now use `long temp_parsed`, then assign to `int32_t temp_c` after validation so `PRId32` is correct and the cast is provably safe


## [0.8.2] - 2026-03-10
### Changed
- Migrated `mqtt_discovery.c` JSON construction from manual `snprintf` format strings to cJSON — eliminates fragile buffer sizing, stack-allocated `char device_json[512]` buffers, and heap `malloc`/`free` blocks in channel/light/valve discovery; removes `MQTT_DISCOVERY_CONFIG_SIZE` from `config.h`

### Fixed
- Migrated `/status` HTTP handler in `web_handlers.c` from ~80 `snprintf` calls to cJSON — eliminates silent truncation against a fixed 8192-byte buffer and correctly escapes channel names, valve labels, and other user-configurable strings that could contain `"` or `\`; removes `HTTP_STATUS_BUFFER_SIZE` from `config.h`
- Fixed WiFi scan results JSON in `web_handlers.c` building SSID strings with raw `snprintf` — SSIDs containing `"` or `\` produced malformed JSON; replaced with cJSON so all SSID characters are correctly escaped
- Fixed WiFi scan page not handling non-200 responses — a 500 from the server caused a cryptic JS `SyntaxError` instead of a readable message; added `r.ok` check, a "Retry Scan" button that appears on failure, and a "No networks found" fallback in the select
- Fixed `broker_uri`, `lwt_topic`, and `device_id` in `mqtt_poolclient.c` declared as stack buffers then passed as pointers to `esp_mqtt_client_init` — made `static` so their lifetime is unambiguously valid for the lifetime of the MQTT client
- Fixed `sys_table` buffer in `web_handlers.c` undersized at 700 bytes for its HTML format string — increased to 1024 to prevent silent truncation producing malformed HTML
- Fixed uninitialized `pool_state_t snapshot` passed to MQTT publish on mutex timeout in 12 handlers in `message_decoder.c` — restructured each to early-return on mutex failure so `mqtt_publish_*` is only reached when the snapshot was actually populated
- Fixed single-digit-only channel/light/valve number parsing in MQTT command handler — replaced `cmd_topic[N] - '0'` with `strtol`, validating that the parsed number is followed by `/` so multi-digit numbers and malformed topics are rejected cleanly
- Fixed fragile `hexLine` buffer arithmetic in `tcp_bridge.c` — buffer size, loop guard, and `\r\n` append now all reference the same `+3`/`-3` constant, and the append uses `hex_pos + 2` instead of mutating `hex_pos++`
- Fixed `s_log_client_sock` race in `tcp_bridge.c`: the log vprintf callback and the TCP bridge task both sent to the same client socket fd without synchronisation, causing interleaved output — all sends to `client_sock` now go through a `send_to_client` helper that holds `s_log_mutex`, serialising them with the vprintf sends
- Fixed register label loop using hardcoded `32` instead of `MAX_REGISTER_LABELS` in `message_decoder.c`, `web_handlers.c`, and `register_requester.c` — added `MAX_REGISTER_LABELS` to `config.h` and used it for the `pool_state_t` array declaration and both decoder loops
- Fixed `ESP_ERROR_CHECK` on mDNS init and service registration in `wifi_provisioning.c` — mDNS is non-critical; failures now log a warning and continue rather than rebooting the device
- Fixed `ESP_ERROR_CHECK` on WiFi scan start and result retrieval in `web_handlers.c` — a scan failure now returns HTTP 500 to the client rather than rebooting the device

### Security
- Fixed `s_last_tx_msg` loopback buffer using hardcoded `256` instead of `BUS_MESSAGE_MAX_SIZE`, which would cause silent truncation if max message size was changed
- Fixed `strcpy` after `malloc` in web handlers HTML footer helper — replaced with `memcpy` using the already-known length
- Fixed partial UART write silently treated as success in `send_uart_command` — now logs an error if fewer bytes were written than requested
- Fixed fragile `strstr`/`strchr` JSON parsing in WiFi provisioning and MQTT config HTTP handlers — replaced with cJSON for correct handling of field ordering, escaped characters, and malformed input
- Fixed `tcp_bridge_stop()` leaking the log mutex and leaving `esp_log_set_vprintf` pointing at a stale callback — now restores original vprintf and deletes the mutex on stop
- Fixed magic number temperature limits replaced with `TEMP_SETPOINT_MIN_C` (10°C) and `TEMP_SETPOINT_MAX_C` (42°C) constants shared across validation and MQTT discovery — also corrected the validation minimum which was incorrectly set to 15°C


## [0.8.1] - 2026-03-09
### Changed
- Restructured partition table to fit 4MB flash: removed factory partition, expanded OTA slots to 1.875MB each (0x1E0000)
- Simplified WiFi credential storage to use the ESP-IDF WiFi driver's built-in flash persistence instead of a separate custom NVS store

### Fixed
- Fixed SoftAP provisioning mode not starting when flash is blank: detect missing credentials in `WIFI_EVENT_STA_START` and signal provisioning immediately rather than waiting for connection retries that never fire
- Fixed printf format specifier portability issues for cross-chip compatibility (ESP32-C3/C6): use `PRId32`/`PRIu32`/`PRIX32` for `int32_t`/`uint32_t` and `%zu` for `size_t` instead of `%d`/`%lu`
- Fixed MQTT discovery to use `default_entity_id` instead of deprecated `object_id` (breaking in HA 2026.4)
- Fixed pH sensor discovery to use `device_class: ph` without `unit_of_measurement` (unit is invalid with this device class)

## [0.8.0] - 2026-03-04
### Added
- Added support for valves, including reading name, and showing a sensor for state.
- Added support for changing valve state
- Added support for E7/E8 slot 0 pool and spa set point temperature registers
- Display total channels in the touchscreen section
- Display Active state as well as status in logging of channel state
- Added checks for the header checksum and validate against field length
- Added known command bytes section to the `PROTOCOL.md` file
- Added register entries support for channel state  - Register range: `0x8C-0x93`, Slot: `0x02`
- Added support for number of channels register: `0xF4` Slot: `0x01`

### Changed
- Updated documentation based on new understanding of header checksum
- Combined register messages, timers, and register labels into a single section
- Simplified per message validation now that full data structure is known

### Fixed
- Fixed inconsistent layout between pages by removing un-needed div container
- Fixed issue where web requests were enabled due to stale connections
- Fixed MQTT discovery to use `default_entity_id` instead of deprecated `object_id` (breaking in HA 2026.4)
- Fixed pH sensor discovery to use `device_class: ph` without `unit_of_measurement` (unit is invalid with this device class)

## [0.7.0] - 2026-02-25
### Added
- Added display of serial number to home page
- Use non clashing hostname poolcontrol-AABBCC.local via mdns
- Added firmware and serial number to mDNS messages
- Added serial number, url, mac info to device in home assistant
- Added decoding for known register read requests.
- Added decoding of the firmware version of the internet gateway
- Added support for light names (and use in MQTT/HA)
- Added reading of multicolor light support
- Send requests for timers and light names if the Internet Gateway is not connected

### Changed
- Improved the naming of entities to use the dns reference in the entity id, but have a simple name
- Cleaned up the logging output to make it less verbose and easier to spot patterns
- Pulled the uart code out to bus.c

## [0.6.0] - 2026-02-22
### Added
- Added support for reading timers
- Added counting of known vs unknown messages on the bus
- Added partial support for additional temperature message from heater `31 0E 21`
- Added toggle buttons for channel to switch modes

### Removed
- Removed switches for channels as there isn't a clean interface for this

### Changed
- Tidy up naming across project

### Fixed
- Fixed MSG_DECODER: RX MSG: which was truncating the last byte
- Fixed incorrect config for Valve labels
- Fixed handler for light configuration to show on/off state
- Fixed favicon not working on iPad tabs - added png version

## [0.5.0] - 2026-02-20
### Added
- Added DNS for captive portal initial setup
- Added support for turning lights on and off via MQTT
- Added support for switching between pool/spa via MQTT
- Added new messages for changing lights and pool spa mode to protocol doc.
- Added support for toggling channel state
- Added support for Heater on/off command
- Added support for setting pool and spa setpoints
- Added favicon.ico because the 404 errors were annoying me
- Added support for static files such as css/js etc.
- Added NTP support to set real time clock correctly.
- Added local timezone from browser at bottom of status page.
- Added oat.ink styling for better consistency, performance and accessibility
- Added new home page which gives status info
- Added robots.txt to disallow indexing

### Changed
- Improved the clarity of the LED states and restore state after RX/TX
- Reworked the message decoder for channels now that we know channels are also for lights/heater.
- Pulled out more constants that were hidden or duplicated into `config.h`
- Improved mutex handling in tcp_bridge.c

### Fixed
- Added default port for MQTT
- Moved the logging earlier in the startup process to be more effective.
- Reduced used of heap for logging messages to avoid potential heap overflow.
- Fixed race condition on LED state
- Fixed -  s_mqtt_connected not marked as volatile
- Fixed abort on tx timeout - doesn't need to crash
- Fixed uninitialized struct sockaddr_in client_addr
- Fixed provisioning AP was being setup every time - even when configured.
- 404 handler only redirects in captive portal mode - otherwise proper 404.
- Fixed - don't show lights in the channels section
- Fixed up wiring for the heater on/off commands via MQTT

### Security
- Improved security of mqtt credentials password (don't send back)
- Security - Channel count not bounds-checked before array write
- Security - fix potential non-null-terminated string extraction from payload
- Security - fix potential parsing issue in MQTT channel publishing logic
- Security -  Fix missing DNS response building lacks bounds check
- Security - Improve malformed MQTT message for setting temperature

## [0.0.6] - 2026-02-09
### Added
- Added the version number to the footer of web pages
- Added support for the controller clock time
- Added support for touchscreen firmware version and display on status
- Added navigation around the Status page via `/status_view`
- Added support for Valve label message types
- Added support for requests from IG for request config 
- Added endpoint `/test_decode` to test message decoding.
- Added functions to extract UINT16_LE and UINT32_LE in message_decoder
- Added touchscreen_unknown1 and touchscreen_unknown2 messages
- Added control of log levels for each 
- Always log out unhandled messages
- Add decoding of messages sent also to allow for debugging more easily
- Added mdns for easy discovery at `poolcontrol.local`

### Removed 
- Removed unused function `decode_wrapper_for_bridge`
### Changed
- Clean up internals around web provisioning
- Pull out the wifi provisioning code from `main.c` to `wifi_provisioning.c`
- Refactor all the config variables into `config.h`
- Changed message lookup tables to use `02 00 FF` style instead of `0x02, 0x00, 0xFF` for consistent searching. 
- Refactored the `decode_message` function and split into smaller functions
- Improve the message label consistency
- Renamed MSG_TYPE_38_BASE to MSG_TYPE_CHANNEL_NAMES and use full subcommand bytes
- Reworked the REGISTER message handling based on Registers and Slots.

### Fixed
- Made the title for Wifi Config page consistent
- Improved the make process to consistently update the version number for build
- Fixed support for time which includes day of week.
- Improve the reliability of message recieving to reduce broken messages
- Bug in reading of comms status to server

## [0.0.5] - 2026-01-31

### Added
- Add support for OTA updates of firmware - see `OTA_UPDATE.md`
- Added some more status message states to code and `PROTOCOL.md`
### Fixed
- Fixed potential buffer overflow error in `bus_send_message()`
- Always set the `charset=UTF-8` on web responses.
- Fixed upload of the firmware and partitioning
- Fixed mark the new volume as valid on successful boot
- Auto reload the `/update` page on successful update.

## [0.0.4] - 2026-01-31

### Added
- Functions for sending messages
- Support for telnet sending messages.
- Do checksums on all messages
- Added checkdata.py helper script
- Added serial number for internet gateway
- Added label message type
- Added IP address and wifi signal level for internet gateway
- Added comms status for internet gateway
- Added tests for the protocol decoder
- Added PROTOCOL.md file which describes the wire protocol
- Added reading of the fahrenheit temperatures and display in status page
- Add versioning to build and status page

### Changed
- Changed MSG_TYPE_38 to MSG_TYPE_REGISTER_STATUS
- Change heater on/off to On/Off to match other values in /status page
- Improved the internal locking/mutex for MQTT publishing
- Pulled the TCP server out of main.c to own tcp_bridge.c
- Pulled the message decoder out of main.c to message_decoder.c
- Refactored handling of data blocks to be simpler
- Updated `CLAUDE.md` and `README.md` to reflect current state

### Fixed
- Publish ORP and PH setpoint to MQTT

## [0.0.3] - 2026-01-19

### Added
- Added `/status` endpoint which shows current state as json page (needs testing).
- Added initial MQTT config for home assistant configuration.
- Added `/mqtt_config` endpoint to configure mqtt.
- Added navigation to the html pages and made use common headers
- Added `current_ms` counter to status page
- Add decoding for light configured messages 
- Prepend Channel Id to the channel names

### Changed
- Pulled out led functions to helper file.
- Pulled out web handlers to own files.
- Pulled out pool state to own file.
- Refactored the MQTT state management to use the pool_state 

### Fixed
- Wifi page now deduplicates AP's and shows current network selected
- Log out the IP address correctly when it has one.
- Improved the display of Spa and Pool temps in home assistant box instead of slider
- Fixed the display of pool light in home assistant
- Only send discovery messages for channels and lights that actually are in use.
- Make heater be a switch instead of a sensor

## [0.0.2] - 2026-01-17

### Added
- Decoding of the following messages types:
- Mode (Pool, Spa)
- Lighting Zones (Off,Auto,On), color and active state
- Temperature - Spa set temp, pool set temp, current temp
- Chlorinator, pH etpoint, pH reading, ORP setpoint, ORP reading.
- Temperature Scale, Celcius or Fahrenheit
- Support for channels including lookup of names and states
- Add support for heater state On/Off
- Add logging of source and destination
- Add ability to configure wifi credentials via POOL_XXXXX Access point.
- Improve feedback from LED to show state

### Changed
- Cleanup lighting enum to be consistent with other enums instead of an embedded switch

### Removed
- Removed static config of Access point - secrets.h.example

## [0.0.1] - 2026-01-14

### Added
- Initial commit of code that can listen on the bus and output the bytes it reads
- log to the monitor console
- log to a tcp connection on port 7373
