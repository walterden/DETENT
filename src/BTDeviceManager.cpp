#include <BTAdvertisedDeviceCallbacks.h>
#include <BTClientCallbacks.h>
#include <BTDeviceManager.h>
#include <Config.h>
#include <DebugProbe.h>
#include <DirConManager.h>
#include <FTMS.h>
#include <Utils.h>
#include <arduino-timer.h>

std::vector<NimBLEUUID> BTDeviceManager::remoteDeviceFilterUUIDs{};
std::vector<NimBLEAdvertisedDevice> BTDeviceManager::scannedDevices{};
ServiceManager* BTDeviceManager::serviceManager{};
std::string BTDeviceManager::deviceName;
std::string BTDeviceManager::remoteDeviceName;
std::string BTDeviceManager::connectedDeviceName;
NimBLEClient* BTDeviceManager::nimBLEClient{};
bool BTDeviceManager::connected = false;
bool BTDeviceManager::started = false;
bool BTDeviceManager::trainerReleased = false;
Timer<> BTDeviceManager::scanTimer = timer_create_default();
Timer<> BTDeviceManager::connectTimer = timer_create_default();
String BTDeviceManager::statusMessage = "";
TrainerProtocol BTDeviceManager::trainerProtocol = TrainerProtocol::TRAINER_PROTOCOL_NONE;
bool BTDeviceManager::ftmsControlGranted = false;

class BTDeviceServiceManagerCallbacks : public ServiceManagerCallbacks {
  void onCharacteristicSubscriptionChanged(Characteristic* characteristic, bool removed) {
    if (!characteristic->getService()->isInternal()) {
      if (removed && (characteristic->getSubscriptions().size() == 0)) {
        BTDeviceManager::changeBLENotify(characteristic, true);
      } else {
        if (characteristic->getSubscriptions().size() > 0) {
          BTDeviceManager::changeBLENotify(characteristic, false);
        }
      }
    }
  };
};

void BTDeviceManager::onBLENotify(BLERemoteCharacteristic* pBLERemoteCharacteristic, uint8_t* pData, size_t length, bool isNotify) {
  if (pBLERemoteCharacteristic->getUUID().equals(NimBLEUUID(NORDIC_UART_TX_CHARACTERISTIC_UUID))) {
    DebugProbe::logTrainerNotification(pBLERemoteCharacteristic->getUUID(), pData, length);
  }
  DirConManager::notifyDirConCharacteristic(pBLERemoteCharacteristic->getUUID(), pData, length);
}

std::vector<NimBLEAdvertisedDevice>* BTDeviceManager::getScannedDevices() {
  return &scannedDevices;
}

bool BTDeviceManager::start() {
  if (!started) {
    scannedDevices.clear();
    if (serviceManager == nullptr) {
      return false;
    }
    serviceManager->subscribeCallbacks(new BTDeviceServiceManagerCallbacks);
    NimBLEDevice::setScanFilterMode(CONFIG_BTDM_SCAN_DUPL_TYPE_DATA_DEVICE);
    NimBLEDevice::setScanDuplicateCacheSize(200);
    NimBLEDevice::init(deviceName);
    started = true;
    startScan();
    return true;
  }
  return false;
}

void BTDeviceManager::stop() {
  connected = false;
  started = false;
  connectTimer.cancel();
  stopScan();
}

void BTDeviceManager::update() {
  scanTimer.tick();
  connectTimer.tick();
  if (connected) {
    if (nimBLEClient != nullptr) {
      if (!nimBLEClient->isConnected()) {
        connected = false;
        connectedDeviceName = "";
        trainerProtocol = TrainerProtocol::TRAINER_PROTOCOL_NONE;
        ftmsControlGranted = false;
        startScan();
      }
    }
  }
}

bool BTDeviceManager::isConnected() {
  return connected;
}

std::string BTDeviceManager::getConnecedDeviceName() {
  return connectedDeviceName;
}

bool BTDeviceManager::isStarted() {
  return started;
}

void BTDeviceManager::setLocalDeviceName(const std::string localDeviceName) {
  deviceName = localDeviceName;
}

void BTDeviceManager::setRemoteDeviceNameFilter(const std::string remoteDeviceNameFilter) {
  remoteDeviceName = remoteDeviceNameFilter;
  if (started) {
    if (NimBLEDevice::getScan() != nullptr) {
      if (!NimBLEDevice::getScan()->isScanning()) {
        startScan();
      } else {
        if (BTDeviceManager::getRemoteDevice() != nullptr) {
          stopScan();
        }
      }
    }
  }
}

void BTDeviceManager::setServiceManager(ServiceManager* serviceManager) {
  BTDeviceManager::serviceManager = serviceManager;
}

void BTDeviceManager::addRemoteDeviceFilter(const NimBLEUUID& serviceUUID) {
  remoteDeviceFilterUUIDs.push_back(serviceUUID);
}

NimBLEAdvertisedDevice* BTDeviceManager::getRemoteDevice() {
  if (remoteDeviceName != "") {
    for (size_t deviceIndex = 0; deviceIndex < scannedDevices.size(); deviceIndex++) {
      NimBLEAdvertisedDevice* scannedDevice = &scannedDevices.at(deviceIndex);
      if (scannedDevice->haveName()) {
        if (scannedDevice->getName().rfind(remoteDeviceName, 0) == 0) {
          return &scannedDevices.at(deviceIndex);
        }
      }
    }
  }
  return nullptr;
}

bool BTDeviceManager::connectRemoteDevice(NimBLEAdvertisedDevice* remoteDevice) {
  log_i("Connecting to BLE device %s (%s)", remoteDevice->getAddress().toString().c_str(), remoteDevice->getName().c_str());
  stopScan();
  // reuse a single client across (re)connects: NimBLE never frees a client on its own and caps the
  // number of clients (CONFIG_BT_NIMBLE_MAX_CONNECTIONS), so creating one per reconnect leaks the old
  // one and eventually exhausts the pool, after which createClient() returns null and we can't connect.
  if (nimBLEClient == nullptr) {
    nimBLEClient = NimBLEDevice::createClient();
    if (nimBLEClient == nullptr) {
      log_e("Failed to create BLE client");
      statusMessage = "Connection failed";
      return false;
    }
    nimBLEClient->setClientCallbacks(new BTClientCallbacks(), true);
    nimBLEClient->setConnectTimeout(BLE_CONNECT_TIMEOUT);
    // ask for a short connection interval (7.5-15ms instead of NimBLE's default 30-50ms) so trainer data
    // and resistance commands are delayed as little as possible; the trainer may negotiate other values
    nimBLEClient->setConnectionParams(BLE_CONN_INTERVAL_MIN, BLE_CONN_INTERVAL_MAX, 0, BLE_CONN_SUPERVISION_TIMEOUT);
  }
  if (!nimBLEClient->connect(remoteDevice)) {
    log_e("Connection to BLE device failed, error %d", nimBLEClient->getLastError());
    statusMessage = "Connection failed";
    nimBLEClient->disconnect();
    connectedDeviceName = "";
    return false;
  }
  connected = true;
  connectedDeviceName = remoteDevice->getName();
  log_i("BLE connection interval: %.2fms", nimBLEClient->getConnInfo().getConnInterval() * 1.25);
  statusMessage = "Connected to '";
  statusMessage += connectedDeviceName.c_str();
  statusMessage += "'";

  if (serviceManager != nullptr) {
    std::vector<NimBLERemoteService*>* remoteServices = nimBLEClient->getServices(true);

    // detect how the trainer can be controlled: FE-C over BLE is preferred (original behaviour),
    // trainers without FE-C but with FTMS (e.g. CYCPLUS T2) are controlled via the FTMS control point
    trainerProtocol = TrainerProtocol::TRAINER_PROTOCOL_NONE;
    ftmsControlGranted = false;
    bool hasFEC = false;
    bool hasFTMS = false;
    for (auto remoteService = remoteServices->begin(); remoteService != remoteServices->end(); remoteService++) {
      if ((*remoteService)->getUUID().equals(NimBLEUUID(TACX_FEC_PRIMARY_SERVICE_UUID))) {
        hasFEC = true;
      }
      if ((*remoteService)->getUUID().equals(NimBLEUUID(FITNESS_MACHINE_SERVICE_UUID))) {
        hasFTMS = true;
      }
    }
    if (hasFEC) {
      trainerProtocol = TrainerProtocol::TRAINER_PROTOCOL_FEC;
    } else if (hasFTMS) {
      trainerProtocol = TrainerProtocol::TRAINER_PROTOCOL_FTMS;
    }
    log_i("Trainer control protocol: %s", getTrainerProtocolName());

    for (auto remoteService = remoteServices->begin(); remoteService != remoteServices->end(); remoteService++) {
      // skip the trainer's own FTMS service if FTMS emulation is enabled or if SHIFTR controls the
      // trainer via FTMS itself (Zwift must not control the trainer directly, otherwise both would
      // fight over the resistance; SHIFTR exposes its own internal FTMS service instead)
      bool isFTMSService = (*remoteService)->getUUID().equals(NimBLEUUID(FITNESS_MACHINE_SERVICE_UUID));
      bool skipService = isFTMSService && (SettingsManager::isFTMSEnabled() || (trainerProtocol == TrainerProtocol::TRAINER_PROTOCOL_FTMS));
      if (!skipService) {
        Service* service = serviceManager->getService((*remoteService)->getUUID());
        bool isAdvertising = remoteDevice->isAdvertisingService((*remoteService)->getUUID());
        // little hack for service advertising that gets truncated
        if (!isAdvertising) {
          if ((*remoteService)->getUUID().equals(NimBLEUUID(TACX_FEC_PRIMARY_SERVICE_UUID))) {
            isAdvertising = true;
          }
        }
        if (service == nullptr) {
          service = new Service((*remoteService)->getUUID(), isAdvertising, false);
          serviceManager->addService(service);
        }
        service->Advertise = isAdvertising;
        std::vector<NimBLERemoteCharacteristic*>* remoteCharacteristics = (*remoteService)->getCharacteristics(true);
        for (auto remoteCharacterisic = remoteCharacteristics->begin(); remoteCharacterisic != remoteCharacteristics->end(); remoteCharacterisic++) {
          Characteristic* characteristic = service->getCharacteristic((*remoteCharacterisic)->getUUID());
          uint32_t properties = 0;
          if (characteristic == nullptr) {
            characteristic = new Characteristic((*remoteCharacterisic)->getUUID(), getProperties((*remoteCharacterisic)));
            service->addCharacteristic(characteristic);
          }
          characteristic->setProperties(getProperties((*remoteCharacterisic)));
        }
      }
    }
    DebugProbe::subscribeTrainerUart(nimBLEClient);
    if (trainerProtocol == TrainerProtocol::TRAINER_PROTOCOL_FTMS) {
      addInternalFTMSService();
      if (!setupFTMSTrainer()) {
        log_e("FTMS trainer setup failed, resistance control may not work");
      }
    }
  } else {
    log_e("Connection to BLE device failed, service manager not available");
    nimBLEClient->disconnect();
    connectedDeviceName = "";
    return false;
  }
  return true;
}

void BTDeviceManager::startScan() {
  if (trainerReleased) {
    scanTimer.cancel();
    connectTimer.cancel();
    return;
  }
  if (started) {
    connectTimer.cancel();
    scanTimer.every(BLE_SCAN_INTERVAL, BTDeviceManager::doScan);
  } else {
    scanTimer.cancel();
  }
}

void BTDeviceManager::stopScan() {
  log_i("Stopping BLE scan...");
  statusMessage = "Disconnected";
  scanTimer.cancel();
  NimBLEDevice::getScan()->stop();
}

bool BTDeviceManager::doScan(void* argument) {
  if (started) {
    NimBLEScan* nimBLEScanner = NimBLEDevice::getScan();
    if (!nimBLEScanner->isScanning()) {
      log_i("Starting BLE scan...");
      if (nimBLEClient != nullptr) {
        if (nimBLEClient->isConnected()) {
          nimBLEClient->disconnect();
          connectedDeviceName = "";
          connected = false;
        }
      }
      // one shared callback instance for the lifetime of the program: NimBLE does not take ownership of
      // this pointer (it never deletes it), so allocating a new one on every scan start would leak it
      static BTAdvertisedDeviceCallbacks scanCallbacks;
      nimBLEScanner->setAdvertisedDeviceCallbacks(&scanCallbacks, false);
      nimBLEScanner->setActiveScan(true);
      nimBLEScanner->setInterval(97);
      nimBLEScanner->setWindow(37);
      nimBLEScanner->setMaxResults(0);
      scannedDevices.clear();
      if (nimBLEScanner->start(0, BTDeviceManager::onScanEnd, false)) {
        statusMessage = "Scanning...";
        log_i("BLE scan started successfully");
        return false;
      }
    } else {
      log_e("BLE scan already running");
      return false;
    }
  }
  log_e("BLE scan start failed");
  return true;
}

void BTDeviceManager::onScanEnd(NimBLEScanResults scanResults) {
  log_i("BLE scan finished with %d devices", scannedDevices.size());
  if (scannedDevices.size() <= 0) {
    if (!connected) {
      startScan();
    }
  } else {
    if (!connected) {
      connectTimer.every(BLE_CONNECT_INTERVAL, BTDeviceManager::doConnect);
    }
  }
}

bool BTDeviceManager::doConnect(void* argument) {
  log_i("Starting BLE connection...");
  if (started) {
    NimBLEAdvertisedDevice* remoteDevice = getRemoteDevice();
    if (remoteDevice == nullptr) {
      // the selected trainer wasn't found (e.g. switched off), scan again instead of crashing
      log_i("Trainer '%s' not found, scanning again", remoteDeviceName.c_str());
      startScan();
      return false;
    }
    statusMessage = "Connecting...";
    if (connectRemoteDevice(remoteDevice)) {
      return false;
    }
  }
  log_e("BLE connection failed: Bluetooth device manager not started");
  return true;
}

uint32_t BTDeviceManager::getProperties(NimBLERemoteCharacteristic* remoteCharacteristic) {
  uint32_t returnValue = 0x00;
  if (remoteCharacteristic->canRead()) {
    returnValue = returnValue | READ;
  }
  if (remoteCharacteristic->canWrite() || remoteCharacteristic->canWriteNoResponse()) {
    returnValue = returnValue | WRITE;
  }
  if (remoteCharacteristic->canIndicate() || remoteCharacteristic->canNotify() || remoteCharacteristic->canBroadcast()) {
    returnValue = returnValue | NOTIFY;
  }
  return returnValue;
}

bool BTDeviceManager::writeBLECharacteristic(const NimBLEUUID& serviceUUID, const NimBLEUUID& characteristicUUID, std::vector<uint8_t>* data) {
  if (!connected) {
    log_e("BLE characteristic write failed: Not connected");
    return false;
  }
  NimBLERemoteService* remoteService = nullptr;
  NimBLERemoteCharacteristic* remoteCharacteristic = nullptr;
  remoteService = nimBLEClient->getService(serviceUUID);
  if (remoteService) {
    remoteCharacteristic = remoteService->getCharacteristic(characteristicUUID);
    if (remoteCharacteristic) {
      if (remoteCharacteristic->canWrite()) {
        // value needs to be copied to this scope as it will be handled asynchronously by another core and NimBLE will only write garbage
        std::vector<uint8_t> valueData;
        for (auto currentByte = data->begin(); currentByte != data->end(); currentByte++) {
          valueData.push_back(*currentByte);
        }
        if (remoteCharacteristic->writeValue(valueData)) {
          return true;
        }
      } else {
        log_e("BLE characteristic write failed: Remote characteristic not writable");
      }
    } else {
      log_e("BLE characteristic write failed: Remote characteristic not found");
    }
  } else {
    log_e("BLE characteristic write failed: Remote service not found");
  }
  return false;
}

std::vector<uint8_t> BTDeviceManager::readBLECharacteristic(const NimBLEUUID& serviceUUID, const NimBLEUUID& characteristicUUID) {
  std::vector<uint8_t> returnData;
  if (!connected) {
    log_e("BLE characteristic read failed: Not connected");
    return returnData;
  }
  NimBLERemoteService* remoteService = nullptr;
  NimBLERemoteCharacteristic* remoteCharacteristic = nullptr;
  remoteService = nimBLEClient->getService(serviceUUID);
  if (remoteService) {
    remoteCharacteristic = remoteService->getCharacteristic(characteristicUUID);
    if (remoteCharacteristic) {
      if (remoteCharacteristic->canRead()) {
        returnData = remoteCharacteristic->readValue();
      } else {
        log_e("BLE characteristic read failed: Remote characteristic not readable");
      }
    } else {
      log_e("BLE characteristic read failed: Remote characteristic not found");
    }
  } else {
    log_e("BLE characteristic read failed: Remote service not found");
  }
  return returnData;
}

bool BTDeviceManager::changeBLENotify(Characteristic* characteristic, bool remove) {
  if (!connected) {
    log_e("BLE characteristic change notify failed: Not connected");
    return false;
  }
  NimBLERemoteService* remoteService = nullptr;
  NimBLERemoteCharacteristic* remoteCharacteristic = nullptr;
  remoteService = nimBLEClient->getService(characteristic->getService()->UUID);
  if (remoteService) {
    remoteCharacteristic = remoteService->getCharacteristic(characteristic->UUID);
    if (remoteCharacteristic) {
      if (remoteCharacteristic->canNotify() || remoteCharacteristic->canIndicate()) {
        if (!remove) {
          return remoteCharacteristic->subscribe(true, onBLENotify);
        } else {
          return remoteCharacteristic->unsubscribe();
        }
      } else {
        log_e("BLE characteristic change notify failed: Remote characteristic %s can't notify nor indicate", characteristic->UUID.to128().toString().c_str());
      }
    } else {
      log_e("BLE characteristic change notify failed: Remote characteristic %s not found", characteristic->UUID.to128().toString().c_str());
    }
  } else {
    log_e("BLE characteristic change notify failed: Remote service for characteristic %s not found", characteristic->UUID.to128().toString().c_str());
  }
  return false;
}

// BLE write characteristic 6e40fec3-b5a3-f393-e0a9-e50e24dcca9e with data [A4 09 4E 05 31 FF FF FF FF FF B8 01 40] =110W
// BLE write characteristic 6e40fec3-b5a3-f393-e0a9-e50e24dcca9e with data [A4 09 4E 05 31 FF FF FF FF FF CC 01 54] =115W

bool BTDeviceManager::writeFECTargetPower(uint16_t targetPower) {
  std::vector<uint8_t> fecData;
  fecData.push_back(0xA4);  // SYNC
  fecData.push_back(0x09);  // MSG_LEN
  fecData.push_back(0x4E);  // MSG_ID
  fecData.push_back(0x05);  // CONTENT_START
  fecData.push_back(0x31);  // PAGE 49 (0x31)
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back((uint8_t)targetPower);
  fecData.push_back((uint8_t)(targetPower >> 8));
  fecData.push_back(getFECChecksum(&fecData));  // CHECKSUM
  return writeBLECharacteristic(NimBLEUUID(TACX_FEC_PRIMARY_SERVICE_UUID), NimBLEUUID(TACX_FEC_WRITE_CHARACTERISTIC_UUID), &fecData);
}

// BLE write characteristic 6e40fec3-b5a3-f393-e0a9-e50e24dcca9e with data [A4 09 4E 05 33 FF FF FF FF 20 4E FF F9]

bool BTDeviceManager::writeFECTrackResistance(uint16_t grade, uint8_t rollingResistance) {
  std::vector<uint8_t> fecData;
  fecData.push_back(0xA4);  // SYNC
  fecData.push_back(0x09);  // MSG_LEN
  fecData.push_back(0x4E);  // MSG_ID
  fecData.push_back(0x05);  // CONTENT_START
  fecData.push_back(0x33);  // PAGE 51 (0x33)
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back((uint8_t)grade);
  fecData.push_back((uint8_t)(grade >> 8));
  fecData.push_back(rollingResistance);
  fecData.push_back(getFECChecksum(&fecData));  // CHECKSUM
  return writeBLECharacteristic(NimBLEUUID(TACX_FEC_PRIMARY_SERVICE_UUID), NimBLEUUID(TACX_FEC_WRITE_CHARACTERISTIC_UUID), &fecData);
}

bool BTDeviceManager::writeFECBasicResistance(uint8_t totalResistance) {
  std::vector<uint8_t> fecData;
  fecData.push_back(0xA4);  // SYNC
  fecData.push_back(0x09);  // MSG_LEN
  fecData.push_back(0x4E);  // MSG_ID
  fecData.push_back(0x05);  // CONTENT_START
  fecData.push_back(0x30);  // PAGE 48 (0x30)
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back(totalResistance);
  fecData.push_back(getFECChecksum(&fecData));  // CHECKSUM
  return writeBLECharacteristic(NimBLEUUID(TACX_FEC_PRIMARY_SERVICE_UUID), NimBLEUUID(TACX_FEC_WRITE_CHARACTERISTIC_UUID), &fecData);
}

bool BTDeviceManager::writeFECUserConfiguration(uint16_t bicycleWeight, uint16_t userWeight, uint8_t wheelDiameter, uint8_t gearRatio) {
  std::vector<uint8_t> fecData;
  fecData.push_back(0xA4);  // SYNC
  fecData.push_back(0x09);  // MSG_LEN
  fecData.push_back(0x4F);  // MSG_ID -> ACKNOWLEDGED
  fecData.push_back(0x05);  // CONTENT_START
  fecData.push_back(0x37);  // PAGE 55 (0x37)
  fecData.push_back((uint8_t)userWeight);
  fecData.push_back((uint8_t)(userWeight >> 8));
  fecData.push_back(0xFF);
  fecData.push_back((uint8_t)bicycleWeight << 4);
  fecData.push_back((uint8_t)(bicycleWeight >> 8));
  fecData.push_back(wheelDiameter);
  fecData.push_back(gearRatio);
  fecData.push_back(getFECChecksum(&fecData));  // CHECKSUM
  return writeBLECharacteristic(NimBLEUUID(TACX_FEC_PRIMARY_SERVICE_UUID), NimBLEUUID(TACX_FEC_WRITE_CHARACTERISTIC_UUID), &fecData);
}

bool BTDeviceManager::writeFECCapabilitiesRequest() {
  std::vector<uint8_t> fecData;
  fecData.push_back(0xA4);  // SYNC
  fecData.push_back(0x09);  // MSG_LEN
  fecData.push_back(0x4F);  // MSG_ID
  fecData.push_back(0x05);  // CONTENT_START
  fecData.push_back(0x46);  // PAGE 70 (0x46)
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back(0xFF);
  fecData.push_back(0x80);  // REQ TRANSM RESPONSE
  fecData.push_back(0x36);  // PAGE 54 (0x36)
  fecData.push_back(0x01);  // COMMAND_TYPE_RDP
  fecData.push_back(getFECChecksum(&fecData));  // CHECKSUM
  return writeBLECharacteristic(NimBLEUUID(TACX_FEC_PRIMARY_SERVICE_UUID), NimBLEUUID(TACX_FEC_WRITE_CHARACTERISTIC_UUID), &fecData);
}


uint8_t BTDeviceManager::getFECChecksum(std::vector<uint8_t>* fecData) {
  uint8_t checksum = 0;
  if (fecData->size() > 0) {
    checksum = fecData->at(0);
    if (fecData->size() > 1) {
      for (size_t checksumIndex = 1; checksumIndex < fecData->size(); checksumIndex++) {
        checksum = (checksum ^ fecData->at(checksumIndex));
      }
    }
  }
  return checksum;
}

String BTDeviceManager::getStatusMessage() {
  return statusMessage;
}

void BTDeviceManager::setTrainerReleased(bool released) {
  trainerReleased = released;
  if (released) {
    scanTimer.cancel();
    connectTimer.cancel();
    if (NimBLEDevice::getScan()->isScanning()) {
      NimBLEDevice::getScan()->stop();
    }
    if ((nimBLEClient != nullptr) && nimBLEClient->isConnected()) {
      nimBLEClient->disconnect();
    }
    statusMessage = "Released (trainer free for other apps)";
    log_i("Trainer released");
  } else {
    log_i("Trainer reconnect requested");
    startScan();
  }
}

bool BTDeviceManager::isTrainerReleased() {
  return trainerReleased;
}

void BTDeviceManager::setScanPaused(bool paused) {
  if (paused) {
    connectTimer.cancel();
    scanTimer.cancel();
    if (NimBLEDevice::getScan()->isScanning()) {
      NimBLEDevice::getScan()->stop();
    }
  } else if (!connected) {
    startScan();
  }
}

NimBLEClient* BTDeviceManager::getClient() {
  return connected ? nimBLEClient : nullptr;
}

TrainerProtocol BTDeviceManager::getTrainerProtocol() {
  return trainerProtocol;
}

const char* BTDeviceManager::getTrainerProtocolName() {
  switch (trainerProtocol) {
    case TrainerProtocol::TRAINER_PROTOCOL_FEC:
      return "FE-C";
    case TrainerProtocol::TRAINER_PROTOCOL_FTMS:
      return "FTMS";
    default:
      return "none";
  }
}

// ---------------------------------------------------------------------------------------------
// Protocol independent trainer control
// ---------------------------------------------------------------------------------------------

/**
 * Sets a target power (ERG) on the trainer
 *
 * @param targetPower Target power in W
 */
bool BTDeviceManager::writeTrainerTargetPower(uint16_t targetPower) {
  switch (trainerProtocol) {
    case TrainerProtocol::TRAINER_PROTOCOL_FEC:
      // FE-C target power is in 0.25W
      return writeFECTargetPower(targetPower * 4);
    case TrainerProtocol::TRAINER_PROTOCOL_FTMS: {
      std::vector<uint8_t> data;
      data.push_back(FTMS_OPCODE_SET_TARGET_POWER);
      data.push_back((uint8_t)(targetPower & 0xFF));
      data.push_back((uint8_t)(targetPower >> 8));
      return writeFTMSControlPoint(data);
    }
    default:
      log_e("Trainer target power write failed: no trainer protocol");
      return false;
  }
}

/**
 * Sets a simulated grade (SIM mode) on the trainer
 *
 * @param grade Grade in 0.01% (e.g. 550 = 5.5%, -200 = -2%)
 * @param fecRollingResistance Rolling resistance in FE-C units of 5*10^-5 (0xFF = trainer default)
 */
bool BTDeviceManager::writeTrainerGrade(int16_t grade, uint8_t fecRollingResistance) {
  switch (trainerProtocol) {
    case TrainerProtocol::TRAINER_PROTOCOL_FEC:
      // FE-C grade is in 0.01% with an offset of 0x4E20 (= 0%)
      return writeFECTrackResistance((uint16_t)(0x4E20 + grade), fecRollingResistance);
    case TrainerProtocol::TRAINER_PROTOCOL_FTMS: {
      // FTMS crr is in 0.0001 units, FE-C in 0.00005 units
      uint8_t crr = (fecRollingResistance == 0xFF) ? FTMS_DEFAULT_CRR : (uint8_t)round(fecRollingResistance / 2.0);
      return writeFTMSSimulationParameters(0, grade, crr, FTMS_DEFAULT_CW);
    }
    default:
      log_e("Trainer grade write failed: no trainer protocol");
      return false;
  }
}

/**
 * Sends the FTMS "Set Indoor Bike Simulation Parameters" command
 *
 * @param windSpeed Wind speed in 0.001 m/s
 * @param grade Grade in 0.01%
 * @param crr Coefficient of rolling resistance in 0.0001
 * @param cw Wind resistance coefficient in 0.01 kg/m
 */
bool BTDeviceManager::writeFTMSSimulationParameters(int16_t windSpeed, int16_t grade, uint8_t crr, uint8_t cw) {
  if (trainerProtocol != TrainerProtocol::TRAINER_PROTOCOL_FTMS) {
    log_e("FTMS simulation write failed: trainer is not controlled via FTMS");
    return false;
  }
  std::vector<uint8_t> data;
  data.push_back(FTMS_OPCODE_SET_INDOOR_BIKE_SIMULATION);
  data.push_back((uint8_t)(windSpeed & 0xFF));
  data.push_back((uint8_t)((uint16_t)windSpeed >> 8));
  data.push_back((uint8_t)(grade & 0xFF));
  data.push_back((uint8_t)((uint16_t)grade >> 8));
  data.push_back(crr);
  data.push_back(cw);
  return writeFTMSControlPoint(data);
}

// ---------------------------------------------------------------------------------------------
// FTMS trainer handling
// ---------------------------------------------------------------------------------------------

/**
 * Adds SHIFTR's own (internal) FTMS service so Zwift gets power, cadence and speed even though the
 * trainer's FTMS service is hidden. Writes to it are translated to the trainer by DirConManager.
 */
void BTDeviceManager::addInternalFTMSService() {
  if (serviceManager->getService(NimBLEUUID(FITNESS_MACHINE_SERVICE_UUID)) != nullptr) {
    return;
  }
  Service* fitnessMachineService = new Service(NimBLEUUID(FITNESS_MACHINE_SERVICE_UUID), true, true);
  fitnessMachineService->addCharacteristic(new Characteristic(NimBLEUUID(FITNESS_MACHINE_FEATURE_CHARACTERISTIC_UUID), READ));
  fitnessMachineService->addCharacteristic(new Characteristic(NimBLEUUID(INDOOR_BIKE_DATA_CHARACTERISTIC_UUID), NOTIFY));
  fitnessMachineService->addCharacteristic(new Characteristic(NimBLEUUID(TRAINING_STATUS_CHARACTERISTIC_UUID), READ | NOTIFY));
  fitnessMachineService->addCharacteristic(new Characteristic(NimBLEUUID(FITNESS_MACHINE_CONTROL_POINT_CHARACTERISTIC_UUID), WRITE | INDICATE));
  fitnessMachineService->addCharacteristic(new Characteristic(NimBLEUUID(FITNESS_MACHINE_STATUS_CHARACTERISTIC_UUID), NOTIFY));
  serviceManager->addService(fitnessMachineService);
  log_i("Internal FTMS service added for FTMS trainer");
}

/**
 * Subscribes to the trainer's FTMS data and control point and requests control
 */
bool BTDeviceManager::setupFTMSTrainer() {
  NimBLERemoteService* remoteService = nimBLEClient->getService(NimBLEUUID(FITNESS_MACHINE_SERVICE_UUID));
  if (remoteService == nullptr) {
    log_e("FTMS setup failed: FTMS service not found");
    return false;
  }
  bool success = true;

  NimBLERemoteCharacteristic* indoorBikeData = remoteService->getCharacteristic(NimBLEUUID(INDOOR_BIKE_DATA_CHARACTERISTIC_UUID));
  if ((indoorBikeData != nullptr) && indoorBikeData->canNotify()) {
    if (!indoorBikeData->subscribe(true, onFTMSIndoorBikeData)) {
      log_e("FTMS setup: subscribing to indoor bike data failed");
      success = false;
    }
  } else {
    log_e("FTMS setup: indoor bike data characteristic not found");
    success = false;
  }

  NimBLERemoteCharacteristic* controlPoint = remoteService->getCharacteristic(NimBLEUUID(FITNESS_MACHINE_CONTROL_POINT_CHARACTERISTIC_UUID));
  if ((controlPoint != nullptr) && controlPoint->canIndicate()) {
    // the FTMS spec requires the control point indication to be enabled before writing to it
    if (!controlPoint->subscribe(false, onFTMSControlPointIndication)) {
      log_e("FTMS setup: subscribing to control point indications failed");
      success = false;
    }
  } else {
    log_e("FTMS setup: control point characteristic not found or not indicatable");
    return false;
  }

  if (!requestFTMSControl()) {
    success = false;
  }
  return success;
}

bool BTDeviceManager::requestFTMSControl() {
  std::vector<uint8_t> data;
  data.push_back(FTMS_OPCODE_REQUEST_CONTROL);
  NimBLERemoteService* remoteService = nimBLEClient->getService(NimBLEUUID(FITNESS_MACHINE_SERVICE_UUID));
  if (remoteService == nullptr) {
    return false;
  }
  NimBLERemoteCharacteristic* controlPoint = remoteService->getCharacteristic(NimBLEUUID(FITNESS_MACHINE_CONTROL_POINT_CHARACTERISTIC_UUID));
  if (controlPoint == nullptr) {
    return false;
  }
  if (!controlPoint->writeValue(data, true)) {
    log_e("FTMS request control write failed");
    return false;
  }
  // the result arrives via indication, assume success until told otherwise
  ftmsControlGranted = true;
  std::vector<uint8_t> start;
  start.push_back(FTMS_OPCODE_START_OR_RESUME);
  controlPoint->writeValue(start, true);
  log_i("FTMS control requested");
  return true;
}

/**
 * Writes a command to the trainer's FTMS control point (with response, as required by the spec)
 */
bool BTDeviceManager::writeFTMSControlPoint(const std::vector<uint8_t>& data) {
  if (!connected || (nimBLEClient == nullptr)) {
    log_e("FTMS control point write failed: Not connected");
    return false;
  }
  if (!ftmsControlGranted) {
    if (!requestFTMSControl()) {
      return false;
    }
  }
  NimBLERemoteService* remoteService = nimBLEClient->getService(NimBLEUUID(FITNESS_MACHINE_SERVICE_UUID));
  if (remoteService == nullptr) {
    log_e("FTMS control point write failed: FTMS service not found");
    return false;
  }
  NimBLERemoteCharacteristic* controlPoint = remoteService->getCharacteristic(NimBLEUUID(FITNESS_MACHINE_CONTROL_POINT_CHARACTERISTIC_UUID));
  if (controlPoint == nullptr) {
    log_e("FTMS control point write failed: control point not found");
    return false;
  }
  // value needs to be copied as it's handled asynchronously by NimBLE
  std::vector<uint8_t> valueData(data.begin(), data.end());
  if (!controlPoint->writeValue(valueData, true)) {
    log_e("FTMS control point write failed: %s", Utils::getHexString(valueData).c_str());
    return false;
  }
  log_d("FTMS control point write: %s", Utils::getHexString(valueData).c_str());
  return true;
}

void BTDeviceManager::onFTMSControlPointIndication(BLERemoteCharacteristic* pBLERemoteCharacteristic, uint8_t* pData, size_t length, bool isNotify) {
  // response format: [0x80, request op code, result code]
  if ((length >= 3) && (pData[0] == FTMS_OPCODE_RESPONSE_CODE)) {
    uint8_t requestOpCode = pData[1];
    uint8_t resultCode = pData[2];
    if (resultCode == FITNESS_MACHINE_CONTROL_POINT_RESULT_CODE::control_not_permitted) {
      // trainer lost/denied control (e.g. after another app connected), request it again on next write
      ftmsControlGranted = false;
      log_e("FTMS control not permitted for op code 0x%02X, will request control again", requestOpCode);
    } else if (resultCode != FITNESS_MACHINE_CONTROL_POINT_RESULT_CODE::success) {
      log_e("FTMS op code 0x%02X failed with result code 0x%02X", requestOpCode, resultCode);
    }
  }
}

/**
 * Parses the FTMS Indoor Bike Data characteristic (0x2AD2) and hands speed, cadence and power to the
 * DirConManager, which uses them for the virtual shifting calculations and Zwift notifications
 */
void BTDeviceManager::onFTMSIndoorBikeData(BLERemoteCharacteristic* pBLERemoteCharacteristic, uint8_t* pData, size_t length, bool isNotify) {
  if (length < 2) {
    return;
  }
  uint16_t flags = pData[0] | (pData[1] << 8);
  size_t index = 2;
  bool hasSpeed = false, hasCadence = false, hasPower = false;
  uint16_t speed = 0;    // 0.01 km/h
  uint16_t cadence = 0;  // 0.5 rpm
  int16_t power = 0;     // W

  // bit 0 ("more data") is inverted: speed is present when the bit is NOT set
  if (((flags & 0x0001) == 0) && (index + 2 <= length)) {
    speed = pData[index] | (pData[index + 1] << 8);
    hasSpeed = true;
    index += 2;
  }
  if (flags & 0x0002) index += 2;  // average speed
  if ((flags & 0x0004) && (index + 2 <= length)) {
    cadence = pData[index] | (pData[index + 1] << 8);
    hasCadence = true;
    index += 2;
  }
  if (flags & 0x0008) index += 2;  // average cadence
  if (flags & 0x0010) index += 3;  // total distance
  if (flags & 0x0020) index += 2;  // resistance level
  if ((flags & 0x0040) && (index + 2 <= length)) {
    power = (int16_t)(pData[index] | (pData[index + 1] << 8));
    hasPower = true;
    index += 2;
  }

  DirConManager::updateTrainerData(
      // 0.01 km/h -> 0.001 m/s (FE-C unit used internally)
      hasSpeed, (uint16_t)round(speed * 10.0 / 3.6),
      // 0.5 rpm -> rpm
      hasCadence, (uint8_t)min(cadence / 2, 255),
      hasPower, (power < 0) ? (uint16_t)0 : (uint16_t)power);
}