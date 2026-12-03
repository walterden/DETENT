#ifndef FAKEBC2_NODE_CONFIG_H
#define FAKEBC2_NODE_CONFIG_H

// ---- Wired link to the SHIFTR hub (UART1) ----
// 3 wires between the two boards:
//   SHIFTR TX  -> node UART_RX_PIN   (shift commands 'A'/'B')
//   node TX    -> SHIFTR RX          (status byte back, optional)
//   GND        <-> GND               (common ground, required)
#define UART_RX_PIN 4
#define UART_TX_PIN 5
#define UART_BAUD 115200

// ---- BC2 identity the trainer pairs to ----
// The BLE name is generated at boot as "<PREFIX> NNNNN", where NNNNN is derived from this
// board's unique factory chip-ID (see makeBc2Identity() in main.cpp). So every board flashed
// with the same binary advertises its own valid, unique, stable CYCPLUS-BC2 name — no per-device
// config and no reflash needed. The trainer matches by name, so the MAC is left as the chip default.
#define FAKE_BC2_NAME_PREFIX "CYCPLUS BC2"
// Device-information serial is likewise derived from the chip-ID at boot (cosmetic; the trainer
// does not use it to connect). FAKE_BC2_SERIAL_PREFIX is the fixed leading part of a real serial.
#define FAKE_BC2_SERIAL_PREFIX "BC2"

// Which button is "up" (harder). Verified during bring-up; swap if reversed.
// The CYCPLUS app showed +gears when we pressed button A, so A = up by default.
#define BC2_BUTTON_UP 0    // 0 = BUTTON_A, 1 = BUTTON_B
#define BC2_BUTTON_DOWN 1

// press timing (matches a quick real press)
#define FAKE_BC2_PRESS_DURATION_MS 120
#define FAKE_BC2_PRESS_GAP_MS 150

#endif
