#ifndef FAKEBC2_H
#define FAKEBC2_H

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <deque>

// Emulates a CYCPLUS BC2 virtual shifter (BLE peripheral) so a CYCPLUS T2/T3 trainer, which connects to
// its paired BC2 by itself, can be shifted with its own native virtual shifting (incl. the shift "kick").
//
// BC2 notification on the Nordic UART TX characteristic (reverse engineered):
//   FE EF FF EE | 02 | 06 | btnA btnB cntA cntB battery 00 | sum16(len..payload) big endian
//   btnX: 0x01 = pressed, 0x03 = released; cntX increments on every press/release event of that button
class FakeBC2 {
 public:
  enum Button { BUTTON_A = 0, BUTTON_B = 1 };

  // registers the GATT services, must run at boot before any BLE connection exists
  static void setup(const std::string& serialNumber);
  // starts advertising under the BC2 name, optionally with the (random static) address of the real BC2,
  // because the trainer reconnects to its paired BC2 by address
  static void start(const std::string& name, const std::string& cloneAddress = "");
  // reverse engineering: advertise with a cloned (random static) address and a raw advertising payload,
  // e.g. as the trainer so the real BC2 connects and its writes get logged
  static void impersonate(const std::string& cloneAddress, const std::vector<uint8_t>& advertisingPayload);
  // like a paired BC2: directed connectable advertising to the trainer's address ("calling" the trainer),
  // optionally from a cloned random static address
  static void callTrainer(const std::string& trainerAddress, const std::string& cloneAddress);
  // man in the middle: forward a notification of the real BC2 to the trainer (and keep the counters in sync)
  static void forwardFromBC2(const uint8_t* data, size_t length);
  static bool isStarted();
  static bool isTrainerSubscribed();
  // queue a short press (press + release) of a button, processed by update()
  static void queuePress(Button button);
  static void update();
  static String getStatus();

 private:
  static bool started;
  static bool servicesRegistered;
  static bool subscribed;
  static uint8_t counter[2];
  static NimBLECharacteristic* txCharacteristic;
  static std::deque<Button> pendingPresses;
  static int8_t pressedButton;
  static uint32_t nextEventMillis;
  static void sendState(uint8_t buttonA, uint8_t buttonB);
  static bool useRandomAddress;
  static void startAdvertising();

  friend class FakeBC2ServerCallbacks;
  friend class FakeBC2TxCallbacks;
};

#endif
