# CYCPLUS T2 ↔ BC2 virtual-shifting protocol (reverse engineered)

Captured live with an nRF52840 (nice!nano, Nordic nRF Sniffer 4.1.0) following the
real BC2 remote, 2026-11-28. Source captures: `scratchpad/sniffer_pkg/cap_setup.pcap`
(full connection setup) and `cap_bc2b.pcap`.

## Roles
- **BC2 remote = BLE peripheral / GATT server / slave.** Advertises as
  `CYCPLUS BC2 55951`, address `FB:45:33:EA:D4:76` (random). Broadcasts nothing
  useful in the advertisement — button state is only sent inside the connection.
- **T2 trainer = BLE central / GATT client / master.** It connects *out* to its
  paired BC2 by address. (The T2 is simultaneously a peripheral for the bike app's
  FTMS/FE-C link — that is a separate, independent connection.)

## GATT layout on the BC2 (Nordic UART Service)
| Handle | What | UUID | Props |
|--------|------|------|-------|
| 0x0014 | NUS **RX** (app→BC2) | `6e400002-b5a3-f393-e0a9-e50e24dcca9e` | Write |
| 0x0016 | NUS **TX** (BC2→app) | `6e400003-b5a3-f393-e0a9-e50e24dcca9e` | Notify |
| 0x0017 | CCCD for TX | `0x2902` | R/W |

Also present: Generic Access (0x1800) and a Device Information service (0x180A,
2A04/2A05/… device-name/appearance/PPCP). Service UUID = `6e400001-…`.

## Connection setup sequence (T2 → BC2), exactly as captured
1. `CONNECT_IND` (T2 initiates).
2. **MTU exchange** (ATT 0x02 / 0x03).
3. **Service discovery** — Read By Group Type (0x06 / 0x07).
4. **Characteristic discovery** — Read By Type 0x2803 (0x08 / 0x09): finds RX
   `6e400002` @0x14 and TX `6e400003` @0x16.
5. **Descriptor discovery** — Find Information (0x04 / 0x05): CCCD @0x17.
6. **Enable notifications** — Write Request (0x12) to **handle 0x0017 = `01 00`**.
7. BC2 then streams button notifications on handle 0x16 (ATT 0x1B).

The T2 **never writes to the RX characteristic (0x14) and sends no commands** to the
BC2 during operation. The only app→BC2 write is the CCCD enable in step 6.

## Button notification frame (handle 0x16, opcode 0x1B = Handle Value Notification)
```
FE EF FF EE | 02 | 06 | btnA btnB cntA cntB battery 00 | sum16(BE)
 ^ sync       ^type ^len ^-------- 6-byte payload --------^
```
- `btnA`,`btnB`: **0x01 = pressed, 0x03 = released** (one button = shift up, the
  other = shift down).
- `cntA`,`cntB`: per-button event counter, +1 on every press *and* every release,
  wraps 0xFF→0x00 (one byte each).
- `battery`: 0x64 = 100 %.
- trailing `00`: constant.
- **`sum16` = (0x06 + sum of the 6 payload bytes), 16-bit big-endian.**
  Verified: payload `01 03 F5 F4 64 00` → 0x06+0x251=0x0257 (matches frame tail
  `02 57`); payload `03 03 00 00 64 00` → 0x0070 (matches `00 70`).

Example frames:
```
fe ef ff ee 02 06 01 03 f5 f4 64 00 02 57   A pressed  (cntA=0xF5)
fe ef ff ee 02 06 03 03 f6 f4 64 00 02 5a   A released (cntA=0xF6)
fe ef ff ee 02 06 03 01 00 f5 64 00 01 63   B pressed  (cntB=0xF5, cntA wrapped to 0)
```

## Key conclusion for SHIFTR
There is **no "kick" command on the wire**. The mechanical shift kick is generated
**internally by the T2 firmware** when it receives a button-press notification from
the BC2. Therefore the native kick cannot be reproduced via FTMS/FE-C grade writes —
the only way to get it is to make the T2 receive a BC2-style button notification,
i.e. the ESP32 must **impersonate the BC2 (FakeBC2)**. The frame format above matches
the existing `FakeBC2` reverse engineering and is now confirmed byte-for-byte.
