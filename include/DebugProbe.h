#ifndef DEBUGPROBE_H
#define DEBUGPROBE_H

#include <Arduino.h>
#include <NimBLEDevice.h>

// Reverse engineering helpers for the CYCPLUS T2 / BC2 UART protocol (Nordic UART service).
// Everything is logged to the serial console with a "[probe]" prefix.
#define NORDIC_UART_SERVICE_UUID "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
#define NORDIC_UART_RX_CHARACTERISTIC_UUID "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
#define NORDIC_UART_TX_CHARACTERISTIC_UUID "6e400003-b5a3-f393-e0a9-e50e24dcca9e"

class DebugProbe {
 public:
  // subscribes to the trainer's UART TX characteristic (logging only)
  static void subscribeTrainerUart(NimBLEClient* trainerClient);
  // logs a notification received from the trainer
  static void logTrainerNotification(const NimBLEUUID& uuid, uint8_t* data, size_t length);
  // latest trainer gear parsed from the status frame (signed); INT32_MIN until first seen
  static int getCurrentGear();
  // active BLE scan, returns JSON with name, address, rssi and advertised services
  static String scan(uint32_t seconds);
  // connects to a device (e.g. the BC2) as a second client and logs all its notifications, returns its GATT as JSON
  static String connectAndListen(const std::string& address);
  // writes raw bytes to a characteristic of the trainer
  static bool writeTrainer(NimBLEClient* trainerClient, const std::string& serviceUUID, const std::string& characteristicUUID, const std::vector<uint8_t>& data, bool withResponse);
  static std::vector<uint8_t> parseHex(const String& hex);
  // writes to the RX characteristic of the device connected via connectAndListen (the real BC2)
  static bool writeToListenDevice(const std::string& value);
  static bool isListenConnected();

 private:
  static NimBLEClient* listenClient;
  static int currentGear;
  static void onListenNotify(NimBLERemoteCharacteristic* characteristic, uint8_t* data, size_t length, bool isNotify);
  static void onTrainerUartNotify(NimBLERemoteCharacteristic* characteristic, uint8_t* data, size_t length, bool isNotify);
};

#endif
