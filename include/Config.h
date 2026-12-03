#ifndef CONFIG_H
#define CONFIG_H

#define ST(A) #A
#define STR(A) ST(A)

#define DEFAULT_USERNAME "admin"

#define DEVICE_NAME_PREFIX "DETENT"

#define WEB_SERVER_PORT 80

#define DIRCON_TCP_PORT 8080
#define DIRCON_MAX_CLIENTS 3
#define DIRCON_NOTIFICATION_INTERVAL 1000

#define BLE_SCAN_INTERVAL 1000
#define BLE_CONNECT_INTERVAL 1000
#define BLE_CONNECT_TIMEOUT 10
// upper bound of the scanned device list (named devices only)
#define BLE_MAX_SCANNED_DEVICES 40
// BLE connection interval in 1.25ms units, supervision timeout in 10ms units
#define BLE_CONN_INTERVAL_MIN 6
#define BLE_CONN_INTERVAL_MAX 12
#define BLE_CONN_SUPERVISION_TIMEOUT 400

// FTMS trainer braking model used for virtual shifting via grade (measured on a CYCPLUS T2, which ignores
// crr/cw of the FTMS simulation command): force = base + k * grade
// emulated CYCPLUS BC2 shifter the T2 is paired with (via the CYCPLUS app), empty = disabled
#define FAKE_BC2_NAME ""
#define FAKE_BC2_SERIAL "BC201000377602836"

#define FTMS_TRAINER_BASE_FORCE 18.0
#define FTMS_TRAINER_FORCE_PER_GRADE_PERCENT 4.0
#define FTMS_TRAINER_MINIMUM_GRADE 0.0
#define FTMS_TRAINER_MAXIMUM_GRADE 20.0

// weak shift "kick": a brief resistance overshoot on each gear change (0.01% grade units, milliseconds)
#define FTMS_KICK_GRADE 300
#define FTMS_KICK_DURATION_MS 600

// ---- Native BC2 shifting via a wired UART link to the FakeBC2 node (ESP-2) ----
// Enabled with -DSHIFTR_NATIVE_BC2. On each gear change the hub sends one byte ('A' = up,
// 'B' = down) to the node over UART1, and gives the trainer only the terrain grade; the
// trainer applies the gear itself (with its native kick).
// Wiring: SHIFTR TX -> node RX, node TX -> SHIFTR RX, GND <-> GND.
#define SHIFTR_BC2_UART_RX_PIN 4
#define SHIFTR_BC2_UART_TX_PIN 5
#define SHIFTR_BC2_UART_BAUD 115200

// ---- Gear synchronisation (centered mapping) ----
// The CYCPLUS T2 spans positions -15..+10 (26 steps); Zwift virtual shifting has 24 gears (1..24),
// starting at gear 8 each ride. We map trainer_target = zwift_gear - SHIFTR_GEAR_ZWIFT_OFFSET, which
// centers Zwift's whole range inside the trainer's range with a spare step at each end, so the
// trainer never saturates and every Zwift shift yields a real native kick:
//   Zwift 1 -> -14, Zwift 8 (start) -> -7, Zwift 24 -> +9.
// The hub keeps an absolute target gear and a closed-loop driver kicks the trainer until its
// reported gear reaches the target (self-aligns at ride start, self-heals any drift).
#define SHIFTR_TRAINER_GEAR_MIN (-15)
#define SHIFTR_TRAINER_GEAR_MAX (10)
#define SHIFTR_ZWIFT_START_GEAR 8
#define SHIFTR_GEAR_ZWIFT_OFFSET 15
// wait this long for the trainer readback to confirm a kick before assuming it was lost and re-kicking
#define SHIFTR_NATIVE_SHIFT_CONFIRM_MS 1500
// minimum spacing between consecutive native kicks
#define SHIFTR_NATIVE_SHIFT_MIN_INTERVAL_MS 150

#endif
