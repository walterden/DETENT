#ifndef BTDEVICEMANAGER_H
#define BTDEVICEMANAGER_H

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <ServiceManager.h>
#include <arduino-timer.h>

// Protocol used to control the connected trainer
typedef enum TrainerProtocol {
  TRAINER_PROTOCOL_NONE = 0,
  TRAINER_PROTOCOL_FEC = 1,   // Tacx FE-C over BLE (original SHIFTR target)
  TRAINER_PROTOCOL_FTMS = 2   // Bluetooth Fitness Machine Service (e.g. CYCPLUS T2)
} trainerProtocolType;

class BTDeviceManager {
 public:
  static bool start();
  static void stop();
  static void update();
  static void setLocalDeviceName(const std::string localDeviceName);
  static void setRemoteDeviceNameFilter(const std::string remoteDeviceNameFilter);
  static void setServiceManager(ServiceManager* serviceManager);
  static void addRemoteDeviceFilter(const NimBLEUUID& serviceUUID);
  static bool isConnected();
  static bool isStarted();
  static std::string getConnecedDeviceName();
  static bool writeBLECharacteristic(const NimBLEUUID& serviceUUID, const NimBLEUUID& characteristicUUID, std::vector<uint8_t>* data);
  static std::vector<uint8_t> readBLECharacteristic(const NimBLEUUID& serviceUUID, const NimBLEUUID& characteristicUUID);
  static bool writeFECTargetPower(uint16_t targetPower);
  static bool writeFECTrackResistance(uint16_t grade, uint8_t rollingResistance = 0xFF);
  static bool writeFECBasicResistance(uint8_t totalResistance);
  static bool writeFECUserConfiguration(uint16_t bicycleWeight, uint16_t userWeight, uint8_t wheelDiameter, uint8_t gearRatio);
  static bool writeFECCapabilitiesRequest();
  // protocol independent trainer control (dispatches to FE-C or FTMS)
  static TrainerProtocol getTrainerProtocol();
  static NimBLEClient* getClient();
  static void setScanPaused(bool paused);
  // disconnect from the trainer and stay away (e.g. so the CYCPLUS app can connect to it), false = reconnect
  static void setTrainerReleased(bool released);
  static bool isTrainerReleased();
  static const char* getTrainerProtocolName();
  static bool writeTrainerTargetPower(uint16_t targetPower);
  static bool writeTrainerGrade(int16_t grade, uint8_t fecRollingResistance = 0xFF);
  static bool writeFTMSSimulationParameters(int16_t windSpeed, int16_t grade, uint8_t crr, uint8_t cw);
  static std::vector<NimBLEAdvertisedDevice>* getScannedDevices();
  static String getStatusMessage();

 private:
  friend class BTAdvertisedDeviceCallbacks;
  friend class BTClientCallbacks;
  friend class BTDeviceServiceManagerCallbacks;
  static std::string deviceName;
  static std::string remoteDeviceName;
  static std::string connectedDeviceName;
  static bool connected;
  static bool started;
  static bool trainerReleased;
  static ServiceManager* serviceManager;
  static NimBLEClient* nimBLEClient;
  static std::vector<NimBLEUUID> remoteDeviceFilterUUIDs;
  static std::vector<NimBLEAdvertisedDevice> scannedDevices;
  static Timer<> scanTimer;
  static Timer<> connectTimer;
  static NimBLEAdvertisedDevice* getRemoteDevice();
  static bool connectRemoteDevice(NimBLEAdvertisedDevice* remoteDevice);
  static void onScanEnd(NimBLEScanResults scanResults);
  static void startScan();
  static void stopScan();
  static bool doScan(void* argument);
  static bool doConnect(void* argument);
  static uint32_t getProperties(NimBLERemoteCharacteristic* remoteCharacteristic);
  static void onBLENotify(BLERemoteCharacteristic* pBLERemoteCharacteristic, uint8_t* pData, size_t length, bool isNotify);
  static bool changeBLENotify(Characteristic* characteristic, bool remove);
  static uint8_t getFECChecksum(std::vector<uint8_t>* fecData);
  static String statusMessage;
  static TrainerProtocol trainerProtocol;
  static bool ftmsControlGranted;
  static bool setupFTMSTrainer();
  static void addInternalFTMSService();
  static bool writeFTMSControlPoint(const std::vector<uint8_t>& data);
  static bool requestFTMSControl();
  static void onFTMSIndoorBikeData(BLERemoteCharacteristic* pBLERemoteCharacteristic, uint8_t* pData, size_t length, bool isNotify);
  static void onFTMSControlPointIndication(BLERemoteCharacteristic* pBLERemoteCharacteristic, uint8_t* pData, size_t length, bool isNotify);
};

#endif