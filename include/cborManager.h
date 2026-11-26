#ifndef CBORMANAGER_H
#define CBORMANAGER_H

#include <Arduino.h>
#include <cbor.h>

#include "bms.h"
#include "credentials.h"
// #include "inverterData.h"

// extern InverterData inverterData;
// extern BMSDriver bms;

#define TOU_SLOT_COUNT 6

// Satu slot Time-of-Use
struct TouSlot {
  char start[6] = "00:00";  // HH:mm
  char end[6] = "00:00";    // HH:mm
  float power = 0.0f;       // Watt
  uint8_t soc = 0;          // 0-100 %
  bool grid_charge = false;
};

// Setting inverter (TOU)
struct TouSetting {
  bool tou_enable = false;

  // Index: 0=monday, 1=tuesday, ..., 6=sunday
  bool days[7] = {false, false, false, false, false, false, false};

  TouSlot slots[TOU_SLOT_COUNT];
};

class CborSection {
 public:
  // 0x00 atau 0xFF
  uint8_t status = 0x00;

  // "load_first" atau "battery_first"
  char operationMode[16] = "load_first";

  // Setting TOU inverter
  TouSetting setting;

  size_t buildCombinedCbor(uint8_t* buffer, size_t bufferSize);
  // size_t buildSettingReportCbor(uint8_t* buffer, size_t bufferSize);
};

#endif