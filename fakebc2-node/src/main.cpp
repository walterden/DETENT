// FakeBC2 node (ESP-2)
// Impersonates a CYCPLUS BC2 virtual shifter. The T2 trainer pairs to this node and
// performs its NATIVE gear shift (with the mechanical kick) on every button press we send.
// Shift commands arrive from the SHIFTR hub (ESP-1) over a 3-wire UART link.
//
// Wiring (see config.h): SHIFTR TX -> node RX, node TX -> SHIFTR RX, GND <-> GND.
// Protocol on the wire: one byte per shift. 'A'/'U' = up, 'B'/'D' = down.
//
// BC2 button notification frame (reverse engineered + confirmed on the wire):
//   FE EF FF EE | 02 | 06 | btnA btnB cntA cntB battery(0x64) 00 | sum16 big-endian
//   btnX: 0x01 pressed, 0x03 released ; cntX +1 on every press and release
//   sum16 = (0x06 + the six payload bytes)

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <deque>
#include "config.h"

#define NORDIC_UART_SERVICE_UUID "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
#define NORDIC_UART_RX_CHARACTERISTIC_UUID "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
#define NORDIC_UART_TX_CHARACTERISTIC_UUID "6e400003-b5a3-f393-e0a9-e50e24dcca9e"

#define BC2_BUTTON_PRESSED 0x01
#define BC2_BUTTON_RELEASED 0x03

enum Button { BUTTON_A = 0, BUTTON_B = 1 };

static NimBLECharacteristic* txCharacteristic = nullptr;
static volatile bool trainerSubscribed = false;
static uint8_t counter[2] = {0x30, 0x30};
static std::deque<Button> pendingPresses;
static int8_t pressedButton = -1;
static uint32_t nextEventMillis = 0;
static uint32_t lastShiftMillis = 0;

HardwareSerial Link(1);  // UART1 to the SHIFTR hub

// BC2 identity, generated once at boot from this board's unique factory chip-ID so every board
// flashed with the same binary gets its own valid, unique, stable "CYCPLUS BC2 NNNNN" name.
static char bc2Name[24];
static char bc2Serial[24];

static void makeBc2Identity() {
  uint64_t chipId = ESP.getEfuseMac();                                  // unique per board, stable
  uint32_t nameSuffix = (uint32_t)(chipId % 100000ULL);                 // 5 digits, like a real BC2
  snprintf(bc2Name, sizeof(bc2Name), "%s %05u", FAKE_BC2_NAME_PREFIX, nameSuffix);
  snprintf(bc2Serial, sizeof(bc2Serial), "%s%014llu", FAKE_BC2_SERIAL_PREFIX,
           (unsigned long long)(chipId % 100000000000000ULL));          // cosmetic device-info serial
  log_i("[bc2] identity: name='%s' serial='%s'", bc2Name, bc2Serial);
}

// ---------------- BLE (FakeBC2) ----------------
class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* server, ble_gap_conn_desc* desc) override {
    log_i("[bc2] trainer connected: %s", NimBLEAddress(desc->peer_ota_addr).toString().c_str());
  }
  void onDisconnect(NimBLEServer* server, ble_gap_conn_desc* desc) override {
    log_i("[bc2] trainer disconnected, re-advertising");
    trainerSubscribed = false;
    Link.write('d');  // tell the hub the trainer dropped
    NimBLEDevice::getAdvertising()->start();
  }
};

class TxCallbacks : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic* c, ble_gap_conn_desc* desc, uint16_t subValue) override {
    trainerSubscribed = (subValue != 0);
    log_i("[bc2] trainer %s notifications (%d)", trainerSubscribed ? "subscribed" : "unsubscribed", subValue);
    Link.write(trainerSubscribed ? 'C' : 'd');  // C = connected & ready, d = not
  }
};

static void sendState(uint8_t buttonA, uint8_t buttonB) {
  if (txCharacteristic == nullptr) return;
  std::vector<uint8_t> packet = {0xFE, 0xEF, 0xFF, 0xEE, 0x02, 0x06,
                                 buttonA, buttonB, counter[0], counter[1], 0x64, 0x00};
  uint16_t sum = 0;
  for (size_t i = 5; i < packet.size(); i++) sum += packet[i];  // 0x06 + 6 payload bytes
  packet.push_back((uint8_t)(sum >> 8));
  packet.push_back((uint8_t)(sum & 0xFF));
  txCharacteristic->setValue(packet.data(), packet.size());
  txCharacteristic->notify();
}

static void queuePress(Button b) {
  if (pendingPresses.size() < 30) pendingPresses.push_back(b);
}

static void bleSetup() {
  NimBLEDevice::init(bc2Name);
  NimBLEServer* server = NimBLEDevice::createServer();
  server->setCallbacks(new ServerCallbacks());
  server->advertiseOnDisconnect(false);

  NimBLEService* battery = server->createService(NimBLEUUID((uint16_t)0x180F));
  NimBLECharacteristic* level = battery->createCharacteristic(NimBLEUUID((uint16_t)0x2A19), NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  uint8_t batteryLevel = 100; level->setValue(&batteryLevel, 1);
  battery->start();

  NimBLEService* info = server->createService(NimBLEUUID((uint16_t)0x180A));
  info->createCharacteristic(NimBLEUUID((uint16_t)0x2A29), NIMBLE_PROPERTY::READ)->setValue("CYCPLUS");
  info->createCharacteristic(NimBLEUUID((uint16_t)0x2A24), NIMBLE_PROPERTY::READ)->setValue("BC2");
  info->createCharacteristic(NimBLEUUID((uint16_t)0x2A25), NIMBLE_PROPERTY::READ)->setValue(bc2Serial);
  info->createCharacteristic(NimBLEUUID((uint16_t)0x2A27), NIMBLE_PROPERTY::READ)->setValue("1.0");
  info->createCharacteristic(NimBLEUUID((uint16_t)0x2A26), NIMBLE_PROPERTY::READ)->setValue("15.3.0");
  info->createCharacteristic(NimBLEUUID((uint16_t)0x2A28), NIMBLE_PROPERTY::READ)->setValue("1.2.0");
  info->start();

  NimBLEService* uart = server->createService(NimBLEUUID(NORDIC_UART_SERVICE_UUID));
  uart->createCharacteristic(NimBLEUUID(NORDIC_UART_RX_CHARACTERISTIC_UUID), NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  txCharacteristic = uart->createCharacteristic(NimBLEUUID(NORDIC_UART_TX_CHARACTERISTIC_UUID), NIMBLE_PROPERTY::NOTIFY);
  txCharacteristic->setCallbacks(new TxCallbacks());
  uart->start();
  server->start();

  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->setAdvertisementType(BLE_GAP_CONN_MODE_UND);
  NimBLEAdvertisementData advData;
  advData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  advData.setName(bc2Name);
  advData.setCompleteServices16({NimBLEUUID((uint16_t)0x180F), NimBLEUUID((uint16_t)0x180A)});
  NimBLEAdvertisementData scanData;
  scanData.setCompleteServices(NimBLEUUID(NORDIC_UART_SERVICE_UUID));
  adv->setAdvertisementData(advData);
  adv->setScanResponseData(scanData);
  adv->start();
  log_i("[bc2] advertising as '%s'", bc2Name);
}

// drives the press/release state machine; call often
static void bleUpdate() {
  if (millis() < nextEventMillis) return;
  if (pressedButton >= 0) {               // release the pressed button
    counter[pressedButton]++;
    sendState(BC2_BUTTON_RELEASED, BC2_BUTTON_RELEASED);
    pressedButton = -1;
    nextEventMillis = millis() + FAKE_BC2_PRESS_GAP_MS;
    return;
  }
  if (!pendingPresses.empty()) {
    if (!trainerSubscribed) { pendingPresses.clear(); log_w("[bc2] presses dropped, trainer not subscribed"); return; }
    Button b = pendingPresses.front(); pendingPresses.pop_front();
    counter[b]++;
    sendState(b == BUTTON_A ? BC2_BUTTON_PRESSED : BC2_BUTTON_RELEASED,
              b == BUTTON_B ? BC2_BUTTON_PRESSED : BC2_BUTTON_RELEASED);
    pressedButton = b;
    lastShiftMillis = millis();
    nextEventMillis = millis() + FAKE_BC2_PRESS_DURATION_MS;
  }
}

// one command byte -> queue a shift
static void handleCommandByte(uint8_t c) {
  if (c == 'A' || c == 'a' || c == 'U' || c == 'u') queuePress((Button)BC2_BUTTON_UP);
  else if (c == 'B' || c == 'b' || c == 'D' || c == 'd') queuePress((Button)BC2_BUTTON_DOWN);
  else if (c == 's' || c == 'S') {  // status request (from USB console)
    Serial.printf("[status] trainer=%s pending=%d counters=%02x,%02x heap=%u\n",
                  trainerSubscribed ? "connected" : "advertising",
                  (int)pendingPresses.size(), counter[0], counter[1], ESP.getFreeHeap());
  }
}

void setup() {
#ifdef CPU_FREQ_MHZ
  setCpuFrequencyMhz(CPU_FREQ_MHZ);                        // lower clock -> cooler board (BLE-only, 80 MHz is plenty)
#endif
  Serial.begin(115200);                                   // USB console (debug / manual test)
  Link.begin(UART_BAUD, SERIAL_8N1, UART_RX_PIN, UART_TX_PIN);  // wired link to the hub
  delay(200);
  log_i("FakeBC2 node starting (UART link on RX=%d TX=%d @%d)", UART_RX_PIN, UART_TX_PIN, UART_BAUD);
  makeBc2Identity();
  bleSetup();
  Serial.println("FakeBC2 node ready. Type A/B to test a shift, s for status.");
}

void loop() {
  bleUpdate();
  while (Link.available()) handleCommandByte((uint8_t)Link.read());   // commands from the hub
  while (Serial.available()) handleCommandByte((uint8_t)Serial.read()); // manual test over USB
  delay(2);
}
