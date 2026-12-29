# Security Policy

## Reporting a vulnerability

Please report security problems privately, not in a public issue, pull
request or discussion.

Use GitHub's private vulnerability reporting: on the repository's
**Security** tab, choose **Report a vulnerability**
(<https://github.com/marklynch/pool-controller-code/security/advisories/new>).
Only the maintainers can see the report.

Please include:

- the firmware version (shown on the web UI's Firmware page) or the commit
- what an attacker needs: on the same network, on the WiFi rescue portal,
  access to the MQTT broker, physical access to the bus, or nothing at all
- the steps to reproduce it, and what happens

This is a hobby project maintained in spare time. Reports are answered on a
best-effort basis, but a security report is looked at before other work.
Once a fix is ready you'll be told before it is released, and credited in
the advisory and the changelog unless you'd rather not be.

## Supported versions

Fixes are made on `main` and shipped in a new release. Only the latest
release gets security fixes. Unless automatic checks are turned off, devices
check GitHub for a new release every 12 hours, and it can be installed from the web UI's Firmware page or Home
Assistant's update entity.

## Scope

In scope:

- the firmware in this repository (`main/`), including the web UI, the MQTT
  integration, the TCP bridge and the firmware update path
- the usage report API at `api.poolcontrol.io` (`api/`)
- the website and web installer at `poolcontrol.io` (`website/`)
- the GitHub Actions workflows and release process (`.github/`)

Not in scope: the Connect 10 controller, its Touchscreen and other bus
devices, and their protocol, which belong to their manufacturer; and
vulnerabilities in ESP-IDF or other upstream components, which should go to
their own projects. A vulnerability in an upstream component that this
firmware is exposed to is in scope.

## Known limitations

The device is designed to sit on a trusted home network. These are known
and documented, and are not vulnerabilities by themselves:

- **No login on the web UI.** Anyone who can reach the device on the local
  network can view its state, change its settings, control the pool and
  install firmware. Requests from other websites are rejected (see
  `main/web_origin.c`), so a page in a browser on the same network can't
  act on the device.
- **Firmware images are not signed.** Updates from GitHub are downloaded
  over HTTPS with the certificate validated, but the image itself is not
  signature-checked unless Secure Boot is enabled. See
  [OTA_UPDATE.md](OTA_UPDATE.md).
- **The rescue portal's WiFi password is the same on every device**
  (`poolsetup`). The portal only comes up when no WiFi credentials are
  stored or the configured network can't be reached.
- **MQTT security is the broker's.** Anyone who can publish to the device's
  command topics can control it; use broker authentication and ACLs.
- **MQTT and the web UI are not encrypted.** The MQTT username and password
  are sent in cleartext on every connect, and the WiFi and MQTT passwords
  typed into the web UI are posted over plain HTTP. Anyone able to capture
  or redirect traffic on the network can read them, and can change MQTT
  commands in transit. Give the device an MQTT login of its own, with a
  password not used anywhere else.
- **Passwords can be read from the device's flash.** The WiFi and MQTT
  passwords are stored unencrypted, so anyone holding the device can read
  them over USB. Before selling or giving it away, erase the flash with
  `idf.py erase-flash` (or `esptool.py erase_flash`), which removes the
  firmware too. If it is lost or stolen, change both passwords.
- **The TCP bridge has no password.** It is off by default, and when on it
  gives full read and write access to the bus.
- **The pool bus has no authentication.** Anything connected to the bus can
  send commands; this is how the Connect 10 system works.

A way around one of these protections, such as a cross-site request that
gets past the origin check, is in scope.
