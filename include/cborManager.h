#ifndef CBORMANAGER_H
#define CBORMANAGER_H

#include <Arduino.h>
#include <cbor.h>

#include "bms.h"
#include "credentials.h"
#include "inverterManager.h"

class CborManager {
 public:
  // 0x00 atau 0xFF
  uint8_t status = 0x00;

  size_t buildCombinedCbor(uint8_t* buffer, size_t bufferSize);
  // size_t buildSettingReportCbor(uint8_t* buffer, size_t bufferSize);

  void printData();
};

#endif