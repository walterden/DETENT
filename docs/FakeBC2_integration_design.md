# FakeBC2 integration — native T2 shift + kick, inside the existing SHIFTR hub

Goal: keep the current, working scheme (ESP is the hub Zwift talks to over DirCon; Zwift
shows the gear; the Zwift Ride is used by Zwift directly) and **add the trainer's native
shift + kick**, driven from Zwift's virtual shifting.

## Topology (one ESP)

```
 Zwift ──DirCon/WiFi── ESP ──BLE central──► T2 (FTMS: read power, write TERRAIN grade only)
   │                    │
   │ (Zwift uses the    └──BLE peripheral◄── T2  (FakeBC2: cloned BC2 address, native shift)
   │  Ride directly)
 Zwift Ride ────────────┘  (Zwift reads the buttons, computes the gear, sends it to ESP)
```

Key realisation from the current firmware: the ESP does **not** connect to the Zwift Ride.
Zwift reads the Ride itself and sends the resulting **gear ratio** to the ESP over DirCon
(`DirConManager`, `zwiftGearRatio`). So the ESP only needs 2 BLE links, both to the T2.

## Per-shift data flow

1. Rider shifts on the Ride → Zwift computes a new gear ratio → sends it to the ESP (DirCon).
2. `DirConManager` sees `zwiftGearRatio` change → computes **direction + number of steps**
   vs the previous gear → queues that many `FakeBC2::queuePress(UP/DOWN)`.
3. FakeBC2 notifies the T2 → **T2 performs its native shift: real kick + resistance scaling.**
4. The ESP writes **only the terrain grade** (`zwiftGrade`) to the T2 over FTMS — *not* the
   geared grade. The T2 multiplies the terrain grade by its own native gear (see the CYCPLUS
   app: gear = resistance multiplier 20–300 % on top of the SIM grade). No double-gearing.
5. Zwift keeps showing its gear number, kept 1:1 with the T2's native gear.

## What changes in code

### New mode
Add `VirtualShiftingMode::NATIVE_BC2` (or a boolean "native shifting"). When active:
- `updateSIMModeResistanceInternal()` writes `zwiftGrade` (terrain only); it **skips**
  `calculateFTMSGearedGrade()` and the FTMS grade-overshoot kick (lines ~690–713).
- The gear-change hook (`DirConManager.cpp` ~577–587) **queues FakeBC2 presses** instead of
  arming `kickUntilMillis`/`kickGrade`.

### Gear → button mapping
- Map `zwiftGearRatio` → a gear **index** using Zwift's discrete 24-ratio table (the ratios
  SHIFTR already decodes, 0.75–5.49).
- `delta = newIndex − oldIndex`; queue `|delta|` presses of **UP** (delta>0) or **DOWN**
  (delta<0). Normally `|delta| = 1` per shift.
- Which BC2 button (A/B) is "harder" is decided during bring-up (one empirical test).
- T2 interval set to **12 % → 25 gears** (done) so Zwift's ~24 ≈ T2's 25, near 1:1.

### Boot wiring
- In native mode, at boot: `FakeBC2::start("CYCPLUS BC2 55951", "FB:45:33:EA:D4:76")` —
  clone the real remote's address so the T2 auto-reconnects to us. **Real BC2 stays off.**
- Drop `FAKE_BC2_NAME`/probe-only activation; FakeBC2 becomes a first-class component.

### Initial gear sync (homing) — can be v2
At FakeBC2 connect, optionally bottom-out the T2 gear (send down-presses until it clamps at
−15) then step up to Zwift's current gear → absolute sync. v1 may assume relative sync and
let the rider align once.

### Keep-alive
The native shifter sleeps after 30 min idle (per the app). Send a harmless "both released"
frame every few minutes to keep it awake. Native shifting is also unavailable in ERG — in
ERG mode we simply don't queue presses.

### Config / settings
New settings: enable native shifting, clone address, button-direction. Surface in the web UI.

## #1 RISK — validate before building the rest
The ESP holds **two links to the same T2**: central (FTMS) + peripheral (FakeBC2). Must
confirm the ESP's NimBLE controller and the T2 allow this at the same time.
- Ensure `CONFIG_BT_NIMBLE_MAX_CONNECTIONS ≥ 3`.
- Bring-up test: with the FTMS link up, start FakeBC2, power the T2 so it connects to
  FakeBC2, verify **both links stay up** and a queued press yields a real kick.
- If it fails (controller refuses a 2nd link to the same peer): fallbacks — (a) a dedicated
  second ESP just for FakeBC2; or (b) let Zwift talk to the T2 directly for FTMS and keep the
  ESP only as FakeBC2 (loses the in-Zwift gear number, back to the simple scheme).

## Bring-up / test order
1. Dual-link coexistence (the risk above).
2. Button direction A/B → up/down.
3. Zwift shift → one native shift, gear stays 1:1.
4. Terrain grade × native gear combine correctly (no runaway, no double gearing).
5. Full SIM ride: shift from the Ride, feel the kick, Zwift shows the gear.
