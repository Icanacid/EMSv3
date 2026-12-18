#ifndef BMS_H
#define BMS_H

#include <Arduino.h>

#include "config.h"

class BMS {
 public:
  // ========= DATA =========
  typedef struct {
    uint32_t error;
    uint32_t warning;
    uint32_t serialNumber;
    uint32_t firmwareVersion;
    float vpack;
    float ipack;

    uint16_t cellVoltage[63];
    uint16_t temperature[15];
    uint16_t ah;
    uint16_t cycle;
    int16_t packTemp[4];
    int16_t mosfetTemp;

    int8_t sign;
    uint8_t soc;
    uint8_t soh;

    /* Data tambahan apabila dibutuhkan
    uint8_t balancingStatus[64]; // Ini bisa dikembangkan lagi kalau mau
    uint8_t cd;
    uint8_t ld;
    uint8_t commBq;
    uint8_t commMcu;
    uint8_t commEms;
    uint8_t saveSoc;
    uint8_t commCan;
    bool dataReady;
    */
  } bmsData;

  typedef struct {
    float rShunt;
    uint16_t ahMax;
    uint16_t ahCapacity;
    uint16_t balMin;
    uint16_t chargeMax;
    uint16_t dischargeMax;
    uint16_t shortCircuit;
    uint16_t vMax;
    uint16_t recoveryOvp;
    uint16_t vMin;
    uint16_t recoveryUvp;
    uint8_t balDiff;
    uint8_t delayOcc;
    uint8_t delayOcd;
    uint8_t tBatMax;
    uint8_t recoveryOtb;
    uint8_t tMasterMax;
    uint8_t recoveryOtm;
    uint8_t daySleep;
    uint8_t sohFlag;
    uint8_t nSlave;
    uint8_t currentAdcOffset;
    uint8_t canInv;
    uint8_t cycle;
    uint8_t ah;
  } bmsParam;

  bmsData data{};
  bmsParam param{};

  uint8_t counterRetry = 0;

  void begin();
  bool checkAllReady();
  void sendRequestBms();
  void readDataBms();
  bool isParamLoaded();
  void sendResetSocBms();
  void sendResetBms();
  void sendParamWriteBms();

 private:
  const uint8_t _addr = 0x91;
  bool _gotPack = false;
  bool _gotCell = false;
  bool _gotTemp = false;

  unsigned long bmsReplyTime = 0;
  unsigned long bmsWarningTime = 0;
  unsigned long bmsTimeout = 3000;

  unsigned long lastRequestTimeBms = 0;
  unsigned long bmsRequestInterval = 1000;
  uint8_t reqStep = 0;

  bool paramLoaded = false;
  unsigned long paramLastRequestTime = 0;
  unsigned long paramRequestInterval = 10000;

  static const uint16_t paramReqLen = 26;
  static const uint16_t paramDataLen = 38;
  static const uint16_t paramReplyLen = 38;

  struct stepReq {
    uint8_t type;
    uint8_t sub;
  };

  static constexpr stepReq step[] = {
      {0x00, 0x00}, {0x01, 0x00}, {0x01, 0x01}, {0x01, 0x02}, {0x01, 0x03}, {0x02, 0x00}, {0x04, 0x00},
#if BMS_REQUEST_BALANCING
      {0x03, 0x00}, {0x03, 0x01}, {0x03, 0x02}, {0x03, 0x03},
#endif
  };

  void parsePack(const uint8_t* msg);
  void parseCell(const uint8_t* msg);
  void parseTemp(const uint8_t* msg);
  bool process(uint8_t* msg, uint16_t len);
  bool buildParamRequest(uint8_t* frame);
  bool processParam(const uint8_t* msg, uint16_t len);
  bool buildRequest(uint8_t* frame, bool* firstCycle = nullptr);
  void printDataBms();
  void printParamBms();
  void resetCycle();
  void sendCommand(uint8_t cmdId, const char* type);
};

extern BMS bms;

#endif  // BMS_H