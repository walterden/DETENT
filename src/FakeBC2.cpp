#include <DebugProbe.h>
#include <FakeBC2.h>
#include <Utils.h>

// timing of an emulated button press, close to a quick real press
#define FAKE_BC2_PRESS_DURATION_MS 120
#define FAKE_BC2_PRESS_GAP_MS 150
#define BC2_BUTTON_PRESSED 0x01
#define BC2_BUTTON_RELEASED 0x03

bool FakeBC2::started = false;
bool FakeBC2::servicesRegistered = false;
bool FakeBC2::useRandomAddress = false;
bool FakeBC2::subscribed = false;
uint8_t FakeBC2::counter[2] = {0x30, 0x30};
NimBLECharacteristic* FakeBC2::txCharacteristic = nullptr;
std::deque<FakeBC2::Button> FakeBC2::pendingPresses;
int8_t FakeBC2::pressedButton = -1;
uint32_t FakeBC2::nextEventMillis = 0;

class FakeBC2ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* server, ble_gap_conn_desc* desc) {
    log_i("[bc2] central connected: %s", NimBLEAddress(desc->peer_ota_addr).toString().c_str());
    // keep advertising is not needed, a BC2 serves one trainer
  }
  void onDisconnect(NimBLEServer* server, ble_gap_conn_desc* desc) {
    log_i("[bc2] central disconnected: %s", NimBLEAddress(desc->peer_ota_addr).toString().c_str());
    FakeBC2::subscribed = false;
    FakeBC2::startAdvertising();
  }
};

class FakeBC2TxCallbacks : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic* characteristic, ble_gap_conn_desc* desc, uint16_t subValue) {
    FakeBC2::subscribed = (subValue != 0);
    log_i("[bc2] trainer %s notifications (%d)", FakeBC2::subscribed ? "subscribed to" : "unsubscribed from", subValue);
  }
};

class FakeBC2RxCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* characteristic) {
    std::string value = characteristic->getValue();
    log_i("[bc2] t=%lu trainer wrote: %s", millis(), Utils::getHexString((uint8_t*)value.data(), value.size()).c_str());
    // man in the middle: pass the trainer's write on to the real BC2
    if (DebugProbe::isListenConnected()) {
      bool ok = DebugProbe::writeToListenDevice(value);
      log_i("[bc2] forwarded to real BC2: %s", ok ? "ok" : "failed");
    }
  }
};

void FakeBC2::setup(const std::string& serialNumber) {
  if (servicesRegistered) {
    return;
  }
  NimBLEServer* server = NimBLEDevice::createServer();
  server->setCallbacks(new FakeBC2ServerCallbacks());
  // advertising is restarted by FakeBC2 itself (with the cloned address)
  server->advertiseOnDisconnect(false);

  NimBLEService* battery = server->createService(NimBLEUUID((uint16_t)0x180F));
  NimBLECharacteristic* level = battery->createCharacteristic(NimBLEUUID((uint16_t)0x2A19), NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  uint8_t batteryLevel = 100;
  level->setValue(&batteryLevel, 1);
  battery->start();

  NimBLEService* deviceInformation = server->createService(NimBLEUUID((uint16_t)0x180A));
  deviceInformation->createCharacteristic(NimBLEUUID((uint16_t)0x2A29), NIMBLE_PROPERTY::READ)->setValue("CYCPLUS");
  deviceInformation->createCharacteristic(NimBLEUUID((uint16_t)0x2A24), NIMBLE_PROPERTY::READ)->setValue("BC2");
  deviceInformation->createCharacteristic(NimBLEUUID((uint16_t)0x2A25), NIMBLE_PROPERTY::READ)->setValue(serialNumber);
  deviceInformation->createCharacteristic(NimBLEUUID((uint16_t)0x2A27), NIMBLE_PROPERTY::READ)->setValue("1.0");
  deviceInformation->createCharacteristic(NimBLEUUID((uint16_t)0x2A26), NIMBLE_PROPERTY::READ)->setValue("15.3.0");
  deviceInformation->createCharacteristic(NimBLEUUID((uint16_t)0x2A28), NIMBLE_PROPERTY::READ)->setValue("1.2.0");
  deviceInformation->start();

  NimBLEService* uart = server->createService(NimBLEUUID(NORDIC_UART_SERVICE_UUID));
  NimBLECharacteristic* rx = uart->createCharacteristic(NimBLEUUID(NORDIC_UART_RX_CHARACTERISTIC_UUID), NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  rx->setCallbacks(new FakeBC2RxCallbacks());
  txCharacteristic = uart->createCharacteristic(NimBLEUUID(NORDIC_UART_TX_CHARACTERISTIC_UUID), NIMBLE_PROPERTY::NOTIFY);
  txCharacteristic->setCallbacks(new FakeBC2TxCallbacks());
  uart->start();
  // register the GATT table now (resetting it later fails while connections exist)
  server->start();
  servicesRegistered = true;
  log_i("[bc2] GATT services registered");
}

void FakeBC2::start(const std::string& name, const std::string& cloneAddress) {
  if (!servicesRegistered) {
    return;
  }
  NimBLEAdvertising* currentAdvertising = NimBLEDevice::getAdvertising();
  if (currentAdvertising->isAdvertising()) {
    currentAdvertising->stop();
  }
  currentAdvertising->setAdvertisementType(BLE_GAP_CONN_MODE_UND);
  if (cloneAddress != "") {
    NimBLEAddress address(cloneAddress, BLE_ADDR_RANDOM);
    int rc = ble_hs_id_set_rnd(address.getNative());
    log_i("[bc2] random address set to %s (rc=%d)", cloneAddress.c_str(), rc);
    useRandomAddress = (rc == 0);
  }
  NimBLEDevice::setDeviceName(name);
  // like the real BC2: name and 16 bit services in the advertisement, UART service in the scan response
  NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
  NimBLEAdvertisementData advertisementData;
  advertisementData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  advertisementData.setName(name);
  advertisementData.setCompleteServices16({NimBLEUUID((uint16_t)0x180F), NimBLEUUID((uint16_t)0x180A)});
  NimBLEAdvertisementData scanResponseData;
  scanResponseData.setCompleteServices(NimBLEUUID(NORDIC_UART_SERVICE_UUID));
  advertising->setAdvertisementData(advertisementData);
  advertising->setScanResponseData(scanResponseData);
  started = true;
  startAdvertising();
  log_i("[bc2] advertising as '%s'", name.c_str());
}

void FakeBC2::startAdvertising() {
  if (!started) {
    return;
  }
  // only the advertising uses the cloned random address, the trainer (client) connection stays public
  if (useRandomAddress) {
    NimBLEDevice::setOwnAddrType(BLE_OWN_ADDR_RANDOM);
  }
  bool ok = NimBLEDevice::getAdvertising()->start();
  if (useRandomAddress) {
    NimBLEDevice::setOwnAddrType(BLE_OWN_ADDR_PUBLIC);
  }
  log_i("[bc2] advertising %s", ok ? "started" : "failed");
}

void FakeBC2::impersonate(const std::string& cloneAddress, const std::vector<uint8_t>& advertisingPayload) {
  NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
  if (advertising->isAdvertising()) {
    advertising->stop();
  }
  NimBLEAddress address(cloneAddress, BLE_ADDR_RANDOM);
  int rc = ble_hs_id_set_rnd(address.getNative());
  useRandomAddress = (rc == 0);
  NimBLEAdvertisementData advertisementData;
  advertisementData.addData(std::string((const char*)advertisingPayload.data(), advertisingPayload.size()));
  NimBLEAdvertisementData scanResponseData;
  advertising->setAdvertisementData(advertisementData);
  advertising->setScanResponseData(scanResponseData);
  started = true;
  log_i("[bc2] impersonating %s (rc=%d) with payload %s", cloneAddress.c_str(), rc, Utils::getHexString((uint8_t*)advertisingPayload.data(), advertisingPayload.size()).c_str());
  startAdvertising();
}

void FakeBC2::callTrainer(const std::string& trainerAddress, const std::string& cloneAddress) {
  NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
  if (advertising->isAdvertising()) {
    advertising->stop();
  }
  if (cloneAddress != "") {
    NimBLEAddress address(cloneAddress, BLE_ADDR_RANDOM);
    int rc = ble_hs_id_set_rnd(address.getNative());
    useRandomAddress = (rc == 0);
    log_i("[bc2] random address set to %s (rc=%d)", cloneAddress.c_str(), rc);
  }
  static NimBLEAddress target;
  target = NimBLEAddress(trainerAddress, BLE_ADDR_RANDOM);
  advertising->setAdvertisementType(BLE_GAP_CONN_MODE_DIR);
  started = true;
  if (useRandomAddress) {
    NimBLEDevice::setOwnAddrType(BLE_OWN_ADDR_RANDOM);
  }
  bool ok = advertising->start(0, nullptr, &target);
  if (useRandomAddress) {
    NimBLEDevice::setOwnAddrType(BLE_OWN_ADDR_PUBLIC);
  }
  log_i("[bc2] directed advertising to %s %s", trainerAddress.c_str(), ok ? "started" : "failed");
}

void FakeBC2::forwardFromBC2(const uint8_t* data, size_t length) {
  // keep our button counters in sync with the real remote so injected presses continue its sequence
  if ((length >= 14) && (data[4] == 0x02)) {
    counter[0] = data[8];
    counter[1] = data[9];
  }
  if (subscribed && (txCharacteristic != nullptr)) {
    txCharacteristic->setValue(data, length);
    txCharacteristic->notify();
    log_i("[bc2] t=%lu forwarded to trainer: %s", millis(), Utils::getHexString((uint8_t*)data, length).c_str());
  }
}

bool FakeBC2::isStarted() {
  return started;
}

bool FakeBC2::isTrainerSubscribed() {
  return subscribed;
}

void FakeBC2::queuePress(Button button) {
  if (pendingPresses.size() < 30) {
    pendingPresses.push_back(button);
  }
}

void FakeBC2::sendState(uint8_t buttonA, uint8_t buttonB) {
  std::vector<uint8_t> packet = {0xFE, 0xEF, 0xFF, 0xEE, 0x02, 0x06, buttonA, buttonB, counter[0], counter[1], 0x64, 0x00};
  uint16_t sum = 0;
  for (size_t index = 5; index < packet.size(); index++) {
    sum += packet[index];
  }
  packet.push_back((uint8_t)(sum >> 8));
  packet.push_back((uint8_t)(sum & 0xFF));
  txCharacteristic->setValue(packet.data(), packet.size());
  txCharacteristic->notify();
  log_i("[bc2] t=%lu sent: %s", millis(), Utils::getHexString(packet).c_str());
}

void FakeBC2::update() {
  if (!started || (millis() < nextEventMillis)) {
    return;
  }
  if (pressedButton >= 0) {
    // release the pressed button
    counter[pressedButton]++;
    sendState(BC2_BUTTON_RELEASED, BC2_BUTTON_RELEASED);
    pressedButton = -1;
    nextEventMillis = millis() + FAKE_BC2_PRESS_GAP_MS;
    return;
  }
  if (!pendingPresses.empty()) {
    Button button = pendingPresses.front();
    pendingPresses.pop_front();
    if (!subscribed) {
      log_e("[bc2] press dropped, trainer not subscribed");
      return;
    }
    counter[button]++;
    sendState(button == BUTTON_A ? BC2_BUTTON_PRESSED : BC2_BUTTON_RELEASED, button == BUTTON_B ? BC2_BUTTON_PRESSED : BC2_BUTTON_RELEASED);
    pressedButton = button;
    nextEventMillis = millis() + FAKE_BC2_PRESS_DURATION_MS;
  }
}

String FakeBC2::getStatus() {
  String status = started ? "advertising" : "off";
  if (subscribed) {
    status = "trainer connected";
  }
  return status;
}
