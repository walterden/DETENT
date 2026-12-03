#ifndef DIRCONMANAGER_H
#define DIRCONMANAGER_H

#define DIRCON_MDNS_SERVICE_NAME "_wahoo-fitness-tnp"
#define DIRCON_MDNS_SERVICE_PROTOCOL "tcp"

#include <Arduino.h>
#include <AsyncTCP.h>
#include <Config.h>
#include <DirConMessage.h>
#include <ServiceManager.h>
#include <UUIDs.h>
#include <arduino-timer.h>
#include <SettingsManager.h>
#include <deque>

typedef enum TrainerMode {
  ERG_MODE = 0,
  SIM_MODE = 1,
  SIM_MODE_VIRTUAL_SHIFTING = 2
} trainerModeType;

class DirConManager {
 public:
  static bool start();
  static void stop();
  static void update();
  static void setServiceManager(ServiceManager* serviceManager);
  static void notifyDirConCharacteristic(const NimBLEUUID& characteristicUUID, uint8_t* pData, size_t length);
  static String getStatusMessage();
  static TrainerMode getZwiftTrainerMode();
  static uint16_t getTrainerPower();
  static uint8_t getTrainerCadence();
  static uint16_t getTrainerSpeed();
  // updates the trainer values used for the calculations (speed in 0.001 m/s, cadence in rpm, power in W)
  static void updateTrainerData(bool hasSpeed, uint16_t speed, bool hasCadence, uint8_t cadence, bool hasPower, uint16_t power);
#ifdef SHIFTR_NATIVE_BC2
  // manual shift from the web UI (test the native shift without Zwift); moves the same absolute target
  static void webShift(bool up);
#endif

 private:
  friend class DirConServiceManagerCallbacks;
  static bool doNotifications(void* arg);
  static void handleNewClient(void* arg, AsyncClient* client);
  static void handleDirConData(void* arg, AsyncClient* client, void* data, size_t len);
  static void handleDirConError(void* arg, AsyncClient* client, int8_t error);
  static void handleDirConDisconnect(void* arg, AsyncClient* client);
  static void handleDirConTimeOut(void* arg, AsyncClient* client, uint32_t time);
  static void removeSubscriptions(AsyncClient* client);
  static size_t getConnectedClientCount();
  static size_t getDirConClientIndex(AsyncClient* client);
  static bool processDirConMessage(DirConMessage* dirConMessage, AsyncClient* client, size_t clientIndex);
  static uint8_t getDirConProperties(uint32_t characteristicProperties);
  static bool processZwiftSyncRequest(Service* service, Characteristic* characteristic, std::vector<uint8_t>* requestData);
  static void notifyDirConCharacteristic(Characteristic* characteristic, uint8_t* pData, size_t length);
  static void notifyInternalCharacteristics();
  static std::vector<uint8_t> generateZwiftAsyncNotificationData(int64_t power, int64_t cadence, int64_t unknown1, int64_t unknown2, int64_t unknown3, int64_t unknown4 = 25714LL);
  static std::map<uint8_t, uint64_t> getZwiftDataValues(std::vector<uint8_t>* requestData);
  static void sendDirConCharacteristicNotification(const NimBLEUUID& characteristicUUID, uint8_t* pData, size_t length, bool onlySubscribers);
  static void sendDirConCharacteristicNotification(Characteristic* characteristic, uint8_t* pData, size_t length, bool onlySubscribers);
  static void updateStatusMessage();
  static void resetValues();
  static void updateSIMModeResistance();
  static void updateSIMModeResistanceInternal();
  static uint32_t lastGearChangeMillis;
  static uint32_t kickUntilMillis;
  static int16_t kickGrade;
#ifdef SHIFTR_NATIVE_BC2
  // wired UART link to the FakeBC2 node (ESP-2); 'A' = shift up, 'B' = shift down
  static HardwareSerial bc2Link;
  static void sendBC2Shift(bool up);
  // closed-loop driver: kick the trainer until its reported gear reaches targetTrainerGear
  static void updateNativeShiftControl();
  static int targetTrainerGear;      // absolute trainer gear we want (INT32_MIN = not anchored yet)
  static int lastKickObservedGear;   // trainer readback captured when the last kick went out (INT32_MIN = none in flight)
  static uint32_t lastNativeKickMillis;
#endif
  static std::vector<uint8_t> processFTMSReadRequest(Service* service, Characteristic* characteristic, std::vector<uint8_t>* requestData); 
  static std::vector<uint8_t> processFTMSWriteRequest(Service* service, Characteristic* characteristic, std::vector<uint8_t>* requestData);
  static std::vector<uint8_t> generateIndoorBikeDataNotificationData(uint16_t instantaneousSpeed, uint16_t instantaneousCadence, int16_t instantaneousPower);
  
  static ServiceManager* serviceManager;
  static Timer<> notificationTimer;
  static AsyncServer* dirConServer;
  static AsyncClient* dirConClients[DIRCON_MAX_CLIENTS];
  static bool started;
  static String statusMessage;
  static uint8_t zwiftAsyncRideOnAnswer[];
  static uint8_t zwiftSyncRideOnAnswer[];

  static double defaultGearRatio;
  static VirtualShiftingMode virtualShiftingMode;

  static TrainerMode zwiftTrainerMode;
  static uint64_t zwiftPower;
  static int64_t zwiftGrade;
  static uint64_t zwiftGearRatio;
  static uint16_t zwiftBicycleWeight;
  static uint16_t zwiftUserWeight;

  static int64_t smoothedZwiftGrade;

  static uint16_t trainerInstantaneousPower;
  static uint16_t trainerInstantaneousSpeed;
  static uint8_t trainerCadence;
  static uint16_t trainerMaximumResistance;

  static uint16_t difficulty;

  static int16_t ftmsPower;
  static int16_t ftmsWindSpeed;
  static int16_t ftmsGrade;
  static uint8_t ftmsCrr;
  static uint8_t ftmsCw;

};

#endif
