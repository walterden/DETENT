#include <BTAdvertisedDeviceCallbacks.h>
#include <BTDeviceManager.h>
#include <NimBLEDevice.h>
#include <Config.h>

void BTAdvertisedDeviceCallbacks::onResult(NimBLEAdvertisedDevice* advertisedDevice) {
  bool addDevice = true;
  for (NimBLEUUID uuid : BTDeviceManager::remoteDeviceFilterUUIDs) {
    if (!advertisedDevice->isAdvertisingService(uuid)) {
      addDevice = false;
      break;
    }
    if (!addDevice) {
      break;
    }
  }
  if (addDevice) {
    // keep the list bounded: while the trainer isn't found the scan runs for a long time and devices with
    // rotating random addresses (phones) would otherwise fill the heap until the ESP32 aborts
    for (NimBLEAdvertisedDevice& scannedDevice : BTDeviceManager::scannedDevices) {
      if (scannedDevice.getAddress().equals(advertisedDevice->getAddress())) {
        return;
      }
    }
    bool isTrainer = advertisedDevice->haveName() && (BTDeviceManager::remoteDeviceName != "") &&
                     (advertisedDevice->getName().rfind(BTDeviceManager::remoteDeviceName, 0) == 0);
    if (!advertisedDevice->haveName() && !isTrainer) {
      return;
    }
    if ((BTDeviceManager::scannedDevices.size() >= BLE_MAX_SCANNED_DEVICES) && !isTrainer) {
      return;
    }
    log_d("Adding %s (%s) to device list", advertisedDevice->getAddress().toString().c_str(), advertisedDevice->getName().c_str());
    BTDeviceManager::scannedDevices.push_back(NimBLEAdvertisedDevice(*advertisedDevice));
    if (BTDeviceManager::getRemoteDevice() != nullptr) {
      BTDeviceManager::stopScan();
    }
  }
}
