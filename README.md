[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](https://www.gnu.org/licenses/gpl-3.0)

# DETENT

**Native gear shifting for the CYCPLUS T2 smart trainer in Zwift.**

DETENT makes the CYCPLUS T2 perform its **real, mechanical gear shift** — the native
"kick" — when you shift in Zwift (e.g. on the Zwift Ride handlebar), while Zwift's
virtual shifting, resistance and telemetry keep working as usual. It also keeps the
trainer's physical gear in sync with Zwift's gear.

DETENT is a fork of [SHIFTR](https://github.com/JuergenLeber/SHIFTR) (GPL-3.0) with a
two-board architecture that adds the native BC2 shift and gear synchronisation.

## How it works

Two ESP32-S3 boards:

- **Hub** (this repository) — the SHIFTR fork. Bridges Zwift ↔ trainer over DirCon/FTMS
  (virtual shifting, resistance, telemetry), serves the web UI, and on every Zwift gear
  change commands the native shift.
- **Node** ([`fakebc2-node/`](fakebc2-node/)) — impersonates a CYCPLUS BC2 virtual
  shifter. The trainer connects to it and performs its own mechanical gear change (the
  kick) on each button press.
- The two boards are joined by a 4-wire link (crossed UART + shared 5V/GND), so a
  single USB-C cable into either board powers both.

The T2 holds both BLE links at once (FTMS to the hub + BC2 to the node). The native
kick is generated **inside the trainer firmware** when it receives a BC2 button press —
it cannot be reproduced over FTMS/FE-C — so the node impersonates the real BC2 remote.

### Gear synchronisation

Zwift sends gear *ratios*, not gear numbers, so the hub keeps its own absolute target
gear. It uses a **centered mapping** (Zwift gears 1..24 → trainer positions −14..+9) so
the trainer never saturates and every Zwift shift produces a real kick. A closed-loop
driver kicks the trainer until its *reported* gear reaches the target — it self-aligns
at ride start and self-heals any drift.

## Hardware

- 2× ESP32-S3 (e.g. ESP32-S3 Super Mini)
- 4 jumper wires (UART + shared 5V + GND)
- CYCPLUS T2 trainer

### Wiring (UART crossed, plus shared 5V power)

| Hub        | Node       |
|------------|------------|
| 5V         | 5V         |
| GND        | GND        |
| GPIO5 (TX) | GPIO4 (RX) |
| GPIO4 (RX) | GPIO5 (TX) |

![DETENT wiring diagram — two ESP32-S3 boards joined by crossed UART and shared 5V/GND](hardware/images/wiring-diagram.svg)

Power **one** board over USB-C — the `5V` wire feeds the other, so a single cable
runs both. On the ESP32-S3 Super Mini the `5V` pin is the USB VBUS pin.

> **Do not** connect USB-C to both boards while the `5V` wire is in place — the two
> supplies would back-feed each other. Use one cable, or remove the `5V` wire before
> plugging in the second.

> Use GPIO4/GPIO5 for the UART — **not** the silk-screened TX/RX pads, which are
> UART0 and will inject the boot log into the link.

### Assembled build

| Both boards on the protoboard | Solder-side wiring |
|:---:|:---:|
| ![DETENT assembled — both ESP32-S3 Super Mini boards on a protoboard](hardware/images/build-front.jpg) | ![Solder side — red 5V, black GND, green/yellow crossed UART](hardware/images/wiring-back.jpg) |

Red = 5V, black = GND, green/yellow = the crossed UART pair.

### Enclosure

A 3D-printable case for both boards is in [`hardware/case/`](hardware/case/)
(`DETENT.step`). Export an STL from it to slice and print.

## Build & flash (PlatformIO)

Hub (this repository root):

```bash
pio run -e esp32s3_native -t upload --upload-port <hub-serial-port>
```

Node:

```bash
cd fakebc2-node
pio run -e esp32s3 -t upload --upload-port <node-serial-port>
```

Optionally bake your home WiFi into the hub so it joins the network on first boot
instead of opening its configuration access point (values are read from the
environment and **never stored in the repository**):

```bash
export SHIFTR_WIFI_SSID=... SHIFTR_WIFI_PASSWORD=...
```

Otherwise, on first boot connect to the hub's `DETENT-XXXXXX` WiFi access point and
configure your network in the browser.

## Pairing the remote

The node advertises as `CYCPLUS BC2 NNNNN`, where `NNNNN` is generated from the board's
unique chip id (stable and unique per board — no per-device configuration). Bind it to
your trainer **once** in the CYCPLUS phone app, exactly like a real BC2 remote; after
that the trainer connects to it automatically.

## Web interface

Open the hub's IP address in a browser. It shows the live gear, device status, and
**Gear + / −** buttons that trigger a native shift so you can test the chain without
Zwift.

## Credits & license

DETENT is a modified version of **SHIFTR** by the SHIFTR contributors
(<https://github.com/JuergenLeber/SHIFTR>), which itself builds on
[qdomyos-zwift](https://github.com/cagnulein/qdomyos-zwift). Licensed under
**GPL-3.0** — see [`LICENSE`](LICENSE) and [`NOTICE.txt`](NOTICE.txt).

Modifications © 2026 DETENT contributors.
