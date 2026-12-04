# Two-ESP native shifting (SHIFTR hub + FakeBC2 node)

Goal: Zwift Ride handlebar → SHIFTR → the CYCPLUS T2 performs its **native** gear shift with
the real mechanical kick, while Zwift keeps showing the gear. One ESP can't be the trainer's
FTMS client **and** its BC2 controller at once (one BLE link per device), so the job is split
across two ESP32-S3 Super Minis joined by a 4-wire link (crossed UART + shared 5V/GND).

```
 Zwift ──WiFi/DirCon── ESP-1 (SHIFTR hub) ──BLE FTMS──► T2   (power + terrain grade)
                           │  UART 'A'/'B' per shift
                           ▼
                        ESP-2 (FakeBC2 node) ──BLE──► T2       (native shift + kick)
```

## Hardware
- 2× ESP32-S3 Super Mini (USB-C, native USB).
- 4 wires between them (cross TX/RX + shared 5V + common ground):
  - `5V` ↔ `5V`   (the USB VBUS pin — lets one USB-C cable power both boards)
  - `GND` ↔ `GND`
  - `SHIFTR GPIO5 (TX)` → `node GPIO4 (RX)`
  - `node GPIO5 (TX)`   → `SHIFTR GPIO4 (RX)`
- Power **one** board over USB-C; the `5V` wire feeds the other. Do **not** plug USB
  into both boards at once while `5V` is connected (the supplies would back-feed).
- Pins are set in `fakebc2-node/include/config.h` and `SHIFTR/include/Config.h`.

## Flash
Node (ESP-2), from `fakebc2-node/`:
```
pio run -e esp32s3 -t upload
```
Hub (ESP-1), from `SHIFTR/` (native mode = the UART link + terrain-only grade):
```
pio run -e esp32s3_native -t upload
```
(`SHIFTR` also has a plain `esp32s3` env without native mode, as a drop-in for the old hub.)

## Pair the trainer to the node
Same one-time flow we used: power the node, open the CYCPLUS phone app, connect to the T2 and
**pair a new Bluetooth controller** — it finds "CYCPLUS BC2 NNNNN" (the node; `NNNNN` is
generated from the board's chip id) and bonds to it.
(The real BC2 must be off/shielded during pairing.) After that the T2 auto-connects to the node.

## Test
1. **Node alone (USB console, 115200):** type `A` / `B` → the T2 should shift (CYCPLUS app
   shows the gear change). `s` prints status. Confirms FakeBC2 + pairing.
2. **Button direction:** if `A` shifts *down* instead of up, swap `BC2_BUTTON_UP/DOWN` in
   `fakebc2-node/include/config.h` and reflash.
3. **Full chain:** flash the hub, wire the 4-wire link, ride in Zwift (SIM mode) and shift on
   the handlebar → Zwift shows the gear, the T2 does the native kick, the hub feeds only the
   terrain grade. Native shifting is unavailable in Zwift ERG/workout mode (trainer limitation).

## Notes
- The node needs **no WiFi** — just BLE to the trainer + the UART from the hub.
- UART protocol: one byte per shift, `A`/`U` = up, `B`/`D` = down. Node → hub status bytes:
  `C` = trainer connected, `d` = disconnected.
