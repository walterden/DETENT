#include <BTDeviceManager.h>
#include <DebugProbe.h>
#include <DirConManager.h>
#include <FakeBC2.h>
#include <Utils.h>

NimBLEClient* DebugProbe::listenClient = nullptr;
int DebugProbe::currentGear = INT32_MIN;  // unknown until the first trainer status frame

int DebugProbe::getCurrentGear() {
  return currentGear;
}

void DebugProbe::subscribeTrainerUart(NimBLEClient* trainerClient) {
  if (trainerClient == nullptr) {
    return;
  }
  NimBLERemoteService* service = trainerClient->getService(NimBLEUUID(NORDIC_UART_SERVICE_UUID));
  if (service == nullptr) {
    log_i("[probe] trainer has no Nordic UART service");
    return;
  }
  NimBLERemoteCharacteristic* tx = service->getCharacteristic(NimBLEUUID(NORDIC_UART_TX_CHARACTERISTIC_UUID));
  if ((tx != nullptr) && (tx->canNotify() || tx->canIndicate())) {
    bool ok = tx->subscribe(tx->canNotify(), onTrainerUartNotify);
    log_i("[probe] subscribed to trainer UART TX: %s", ok ? "ok" : "failed");
  }
}

void DebugProbe::onTrainerUartNotify(NimBLERemoteCharacteristic* characteristic, uint8_t* data, size_t length, bool isNotify) {
  logTrainerNotification(characteristic->getUUID(), data, length);
  // keep the pass-through to Zwift working
  DirConManager::notifyDirConCharacteristic(characteristic->getUUID(), data, length);
}

void DebugProbe::logTrainerNotification(const NimBLEUUID& uuid, uint8_t* data, size_t length) {
  log_i("[probe] t=%lu T2 %s: %s", millis(), uuid.toString().c_str(), Utils::getHexString(data, length).c_str());
  // correlated telemetry line on the trainer status frame (0x20): current gear + measured power/cadence/speed
  if ((length >= 56) && (data[4] == 0x20)) {
    currentGear = (int8_t)data[54];  // gear is signed (e.g. 0xFE = -2), keep it for the web UI
    log_i("[telem] t=%lu gear=%d power=%dW cadence=%drpm speed=%.1fkm/h", millis(), currentGear,
          DirConManager::getTrainerPower(), DirConManager::getTrainerCadence(), DirConManager::getTrainerSpeed() * 3.6 / 1000.0);
  }
}

String DebugProbe::scan(uint32_t seconds) {
  // pause SHIFTR's own trainer scan so it doesn't restart/stop this one, and report every advertiser
  BTDeviceManager::setScanPaused(true);
  NimBLEScan* scanner = NimBLEDevice::getScan();
  // SHIFTR's scan callback stops the scan as soon as the trainer is in its list, detach it (doScan re-attaches it)
  scanner->setAdvertisedDeviceCallbacks(nullptr);
  scanner->setActiveScan(true);
  scanner->setDuplicateFilter(false);
  scanner->setInterval(100);
  scanner->setWindow(99);
  // the BTDeviceManager scans with maxResults 0 (results are not stored), keep them for the probe
  scanner->setMaxResults(255);
  scanner->clearResults();
  NimBLEScanResults results = scanner->start(seconds, false);
  String json = "[";
  for (int index = 0; index < results.getCount(); index++) {
    NimBLEAdvertisedDevice device = results.getDevice(index);
    if (index > 0) json += ",";
    json += "{\"name\":\"";
    json += device.haveName() ? device.getName().c_str() : "";
    json += "\",\"address\":\"";
    json += device.getAddress().toString().c_str();
    json += "\",\"address_type\":";
    json += device.getAddressType();
    json += ",\"rssi\":";
    json += device.getRSSI();
    json += ",\"services\":[";
    for (int serviceIndex = 0; serviceIndex < device.getServiceUUIDCount(); serviceIndex++) {
      if (serviceIndex > 0) json += ",";
      json += "\"";
      json += device.getServiceUUID(serviceIndex).toString().c_str();
      json += "\"";
    }
    json += "],\"adv_type\":";
    json += device.getAdvType();
    json += ",\"payload\":\"";
    json += Utils::getHexString(device.getPayload(), device.getPayloadLength()).c_str();
    json += "\",\"manufacturer_data\":\"";
    if (device.haveManufacturerData()) {
      std::string manufacturerData = device.getManufacturerData();
      json += Utils::getHexString((uint8_t*)manufacturerData.data(), manufacturerData.size()).c_str();
    }
    json += "\"}";
  }
  json += "]";
  scanner->clearResults();
  scanner->setDuplicateFilter(true);
  BTDeviceManager::setScanPaused(false);
  return json;
}

void DebugProbe::onListenNotify(NimBLERemoteCharacteristic* characteristic, uint8_t* data, size_t length, bool isNotify) {
  if (characteristic->getUUID().equals(NimBLEUUID(NORDIC_UART_TX_CHARACTERISTIC_UUID))) {
    FakeBC2::forwardFromBC2(data, length);
  }
  log_i("[probe] t=%lu LISTEN %s %s: %s", millis(), characteristic->getRemoteService()->getClient()->getPeerAddress().toString().c_str(),
        characteristic->getUUID().toString().c_str(), Utils::getHexString(data, length).c_str());
}

String DebugProbe::connectAndListen(const std::string& address) {
  if (listenClient != nullptr) {
    if (listenClient->isConnected()) {
      listenClient->disconnect();
    }
    NimBLEDevice::deleteClient(listenClient);
    listenClient = nullptr;
  }
  listenClient = NimBLEDevice::createClient();
  listenClient->setConnectTimeout(10);
  // try public address first, then random
  bool connected = listenClient->connect(NimBLEAddress(address, BLE_ADDR_PUBLIC));
  if (!connected) {
    connected = listenClient->connect(NimBLEAddress(address, BLE_ADDR_RANDOM));
  }
  if (!connected) {
    log_e("[probe] connect to %s failed", address.c_str());
    return "{\"error\":\"connect failed\"}";
  }
  log_i("[probe] connected to %s", address.c_str());
  String json = "{\"address\":\"";
  json += address.c_str();
  json += "\",\"services\":{";
  std::vector<NimBLERemoteService*>* services = listenClient->getServices(true);
  bool firstService = true;
  for (NimBLERemoteService* service : *services) {
    if (!firstService) json += ",";
    firstService = false;
    json += "\"";
    json += service->getUUID().toString().c_str();
    json += "\":{";
    std::vector<NimBLERemoteCharacteristic*>* characteristics = service->getCharacteristics(true);
    bool firstCharacteristic = true;
    for (NimBLERemoteCharacteristic* characteristic : *characteristics) {
      if (!firstCharacteristic) json += ",";
      firstCharacteristic = false;
      json += "\"";
      json += characteristic->getUUID().toString().c_str();
      json += "\":\"";
      if (characteristic->canRead()) json += "R";
      if (characteristic->canWrite()) json += "W";
      if (characteristic->canWriteNoResponse()) json += "w";
      if (characteristic->canNotify()) json += "N";
      if (characteristic->canIndicate()) json += "I";
      if (characteristic->canRead()) {
        std::string value = characteristic->readValue();
        json += " ";
        json += Utils::getHexString((uint8_t*)value.data(), value.size()).c_str();
      }
      json += "\"";
      if (characteristic->canNotify() || characteristic->canIndicate()) {
        characteristic->subscribe(characteristic->canNotify(), onListenNotify);
      }
    }
    json += "}";
  }
  json += "}}";
  return json;
}

bool DebugProbe::writeTrainer(NimBLEClient* trainerClient, const std::string& serviceUUID, const std::string& characteristicUUID, const std::vector<uint8_t>& data, bool withResponse) {
  if ((trainerClient == nullptr) || !trainerClient->isConnected()) {
    return false;
  }
  NimBLERemoteService* service = trainerClient->getService(NimBLEUUID(serviceUUID));
  if (service == nullptr) {
    return false;
  }
  NimBLERemoteCharacteristic* characteristic = service->getCharacteristic(NimBLEUUID(characteristicUUID));
  if (characteristic == nullptr) {
    return false;
  }
  std::vector<uint8_t> value(data.begin(), data.end());
  bool ok = characteristic->writeValue(value, withResponse);
  log_i("[probe] t=%lu write T2 %s %s: %s -> %s", millis(), characteristicUUID.c_str(), withResponse ? "(response)" : "(no response)",
        Utils::getHexString(value).c_str(), ok ? "ok" : "failed");
  return ok;
}

bool DebugProbe::isListenConnected() {
  return (listenClient != nullptr) && listenClient->isConnected();
}

bool DebugProbe::writeToListenDevice(const std::string& value) {
  if (!isListenConnected()) {
    log_e("[probe] forward to BC2 failed: not connected");
    return false;
  }
  NimBLERemoteService* service = listenClient->getService(NimBLEUUID(NORDIC_UART_SERVICE_UUID));
  NimBLERemoteCharacteristic* rx = (service != nullptr) ? service->getCharacteristic(NimBLEUUID(NORDIC_UART_RX_CHARACTERISTIC_UUID)) : nullptr;
  if (rx == nullptr) {
    return false;
  }
  return rx->writeValue(value, false);
}

std::vector<uint8_t> DebugProbe::parseHex(const String& hex) {
  std::vector<uint8_t> bytes;
  String clean = "";
  for (size_t index = 0; index < hex.length(); index++) {
    char c = hex.charAt(index);
    if (isxdigit(c)) clean += c;
  }
  for (size_t index = 0; index + 1 < clean.length(); index += 2) {
    bytes.push_back((uint8_t)strtol(clean.substring(index, index + 2).c_str(), nullptr, 16));
  }
  return bytes;
}
