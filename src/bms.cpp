#include "bms.h"

#include "bmsUart.h"

static inline uint16_t be16(const uint8_t* p) { return ((uint16_t)p[0] << 8) | p[1]; }

constexpr BMS::stepReq BMS::step[];

// ================= BMS =================
void BMS::begin() {
  bmsUart.begin();
  _gotPack = false;
  _gotCell = false;
  _gotTemp = false;

  Serial.println("[BMS] Initialized");
}

// Function for parsing data Pack (has been called inside the process function)
void BMS::parsePack(const uint8_t* msg) {
  data.soc = msg[4];
  data.soh = msg[5];

  const uint16_t vpackTemp = (msg[6] << 8) | msg[7];
  data.vpack = (float)vpackTemp / 1000.0f;

  const int16_t ipackTemp = (int16_t)((msg[8] << 8) | msg[9]);
  data.sign = msg[10];
  data.ipack = (float)(data.sign == 0 ? ipackTemp : -ipackTemp) / 100.0f;

  // ErrorCode = msg[11..14], Warning = msg[15..18] (32 bit, byte tertinggi dulu)
  data.error = ((uint32_t)msg[11] << 24) | ((uint32_t)msg[12] << 16) | ((uint32_t)msg[13] << 8) | msg[14];
  data.warning = ((uint32_t)msg[15] << 24) | ((uint32_t)msg[16] << 16) | ((uint32_t)msg[17] << 8) | msg[18];

  data.ah = (msg[19] << 8) | msg[20];
  data.cycle = (msg[21] << 8) | msg[22];
  data.serialNumber = ((uint32_t)msg[23] << 24) | ((uint32_t)msg[24] << 16) | ((uint32_t)msg[25] << 8) | msg[26];

  data.mosfetTemp = ((msg[27] << 8) | msg[28]) / 10;
}

// Function for parsing data Cell Voltage (has been called inside the process function)
// ================= CELL =================
void BMS::parseCell(const uint8_t* msg) {
  const uint16_t sub = msg[3];

  for (uint8_t i = 0; i < CELL_PER_FRAME; i++) {
    const uint16_t idx = sub * CELL_PER_FRAME + i;
    if (idx >= MAX_CELL) {  // Check if the index exceeds the maximum number of cells
      break;
    }
    data.cellVoltage[idx] = (msg[4 + i * 2] << 8) | msg[5 + i * 2];
  }
}

// Function for parsing data Temp (has been called inside the process function)
// ================= TEMP =================
void BMS::parseTemp(const uint8_t* msg) {
  // 15 suhu x 2 byte di msg[4..33]. msg[34..35] = 0x00, diabaikan.
  const uint8_t maxTemp = sizeof(data.temperature) / sizeof(data.temperature[0]);
  for (uint8_t i = 0; i < 15 && i < maxTemp; i++) {
    data.temperature[i] = ((msg[4 + i * 2] << 8) | msg[5 + i * 2]) / 10;
  }
}

// Function for check all data is ready
bool BMS::checkAllReady() { return _gotPack && _gotCell && _gotTemp; }

// Function for reset cycle communication
void BMS::resetCycle() { _gotPack = _gotCell = _gotTemp = false; }

// Function for check parameter bms is loaded
bool BMS::isParamLoaded() { return paramLoaded; }

// Function for processing parsing all data from BMS (including the parameter)
bool BMS::process(uint8_t* msg, uint16_t len) {
  if (len < 4) {
#if defined(DEBUG)
    Serial.println("[BMS] frame too short");
#endif
    return false;
  }

  if (msg[0] != _addr) {  // frame milik alamat lain
#if defined(DEBUG)
    Serial.println("[BMS] wrong device ID");
#endif
    return false;
  }

  if (msg[1] == 0x10) {
    return processParam(msg, len);
  }

  const uint16_t calc = BMSUART::crc16(msg, len - 2);
  const uint16_t recv = ((uint16_t)msg[len - 2] << 8) | msg[len - 1];
  if (calc != recv) {
#if defined(DEBUG)
    Serial.println("[BMS] CRC mismatch");
#endif
    return false;
  }

  const uint8_t type = msg[2];
  const uint8_t sub = msg[3];

  Serial.printf("[BMS 0x%02X] RX type=%02X sub=%02X len=%u\n", _addr, type, sub, len);
  counterRetry = 0;

  if (type == 0x00 && sub == 0x00) {  // PACK
    parsePack(msg);
    _gotPack = true;

  } else if (type == 0x01) {  // CELL
#if defined(BMS_LV)
    const uint8_t first = sub * CELL_PER_FRAME;
    const uint8_t n = (MAX_CELL - first < CELL_PER_FRAME) ? (MAX_CELL - first) : CELL_PER_FRAME;
    if (len < 4 + 2 * n) {
      return false;
    }
    parseCell(msg);
    _gotCell = true;
#elif defined(BMS_HV)
    if (sub == 0x00 || sub == 0x01 || sub == 0x02 || sub == 0x03) {
      if (len < 4 + 2 * CELL_PER_FRAME) {
        return false;
      }
      parseCell(msg);
    } else {
      return false;
    }
#endif

  } else if (type == 0x02 && sub == 0x00) {  // TEMP
    parseTemp(msg);
    _gotTemp = true;
#if defined(BMS_HV)
  } else if (type == 0x03) {  // BALANCING: belum diparse
    // BMS menjawab, jadi frame dianggap valid (agar pengawas timeout di main tidak salah memperingatkan)
    return true;
#endif
  } else if (type == 0x04 && sub == 0x00) {  // SERIAL NUMBER & FIRMWARE VERSION
    data.serialNumber = ((uint32_t)msg[4] << 24) | ((uint32_t)msg[5] << 16) | ((uint32_t)msg[6] << 8) | msg[7];
    data.firmwareVersion = ((uint32_t)msg[8] << 24) | ((uint32_t)msg[9] << 16) | ((uint32_t)msg[10] << 8) | msg[11];
  }

  return true;
}

// Function for parsing data parameter BMS, this function (has been called inside the process function)
bool BMS::processParam(const uint8_t* msg, uint16_t len) {
  Serial.printf("[BMS] PARAM RX len=%u:", len);
  for (uint16_t i = 0; i < len; i++) Serial.printf(" %02X", msg[i]);
  Serial.println();

  if (len < 34) return false;

  // CRC dicek hanya bila frame membawanya (34 byte)
  if (len == paramReplyLen) {
    const uint16_t calc = bmsUart.crc16(msg, len - 2);
    const uint16_t recv = ((uint16_t)msg[len - 2] << 8) | msg[len - 1];
    if (calc != recv) {
      Serial.println("[BMS] CRC parameter mismatch");
      return false;
    }
  }

  param.ahMax = (be16(&msg[2])) / 100;                 // 2-3   (x1 Ah)
  param.ahCapacity = (be16(&msg[4])) / 100;            // 4-5   (x1 Ah)
  param.balDiff = msg[6];                              // 6     (x1 mV)
  param.balMin = (uint16_t)msg[7] * 20;                // 7     (/20 mV)
  param.chargeMax = (be16(&msg[8])) / 100;             // 8-9   (x1 A)
  param.delayOcc = msg[10];                            // 10    (x1 detik)
  param.dischargeMax = (be16(&msg[11])) / 100;         // 11-12 (x1 A)
  param.delayOcd = msg[13];                            // 13    (x1 detik)
  param.shortCircuit = (be16(&msg[14])) / 100;         // 14-15 (x1 A)
  param.rShunt = (float)msg[16] / 200.0f;              // 16    (x200 mOhm)
  param.vMax = ((uint16_t)msg[17] + 110) * 10;         // 17    ((/10) (-110) mV)
  param.recoveryOvp = ((uint16_t)msg[18] + 110) * 10;  // 18
  param.vMin = ((uint16_t)msg[19] + 110) * 10;         // 19
  param.recoveryUvp = ((uint16_t)msg[20] + 110) * 10;  // 20
  param.tBatMax = msg[21];                             // 21    (x1 C)
  param.recoveryOtb = msg[22];                         // 22
  param.tMasterMax = msg[23];                          // 23
  param.recoveryOtm = msg[24];                         // 24
  param.daySleep = msg[25];                            // 25    (hari)
  param.sohFlag = msg[26];                             // 26
  param.nSlave = msg[27];                              // 27
  param.currentAdcOffset = msg[28];                    // 28
  param.canInv = msg[29];                              // 29
  param.cycle = msg[30];                               // 30
  param.ah = msg[31];                                  // 31

  Serial.println("[BMS] Parameter loaded");

  if (!paramLoaded) {
    paramLoaded = true;
    Serial.println("[INFO] BMS parameter received");
#if defined(DEBUG)
    printParamBms();
#endif
  }
  return true;
}

// Function for send request data BMS
void BMS::sendRequestBms() {
  uint32_t now = millis();

  if (now - lastRequestTimeBms < bmsRequestInterval) {  // mencegah request terlalu cepat
    return;
  }

  lastRequestTimeBms = now;

  uint8_t frame[26];
  size_t frameLen;

  const bool paramDue = !paramLoaded || (now - paramLastRequestTime >= paramRequestInterval);

  if (paramDue && buildParamRequest(frame)) {
    frameLen = 26;
    paramLastRequestTime = now;

    Serial.print("ASK PARAM == ");
  } else {
    if (!buildRequest(frame)) {
      return;
    }

    frameLen = 8;
    Serial.print("ASK == ");
  }

  bmsUart.send(frame, frameLen);

  for (size_t i = 0; i < frameLen; i++) {
    Serial.printf("0x%02X ", frame[i]);
  }

  Serial.println();
}

// Function for sending parameter to BMS (After parsing and saving data parameter from ble apps)
void BMS::sendParamWriteBms() {
  if (!paramLoaded) {  // param belum pernah diterima dari BMS -> field lain (mis. Ah Max) masih 0
    Serial.println("[WRITE] dibatalkan: parameter BMS belum pernah diterima");
    return;
  }

  const bmsParam& p = param;

  uint8_t f[29] = {};  // 27 byte data + 2 byte CRC
  size_t i = 0;

  auto u8 = [&](uint8_t v) { f[i++] = v; };
  auto u16 = [&](uint16_t v) {  // kebalikan dari parse: be16 / 100
    uint32_t x = (uint32_t)v * 100;
    if (x > 0xFFFF) x = 0xFFFF;
    f[i++] = (uint8_t)(x >> 8);    // H
    f[i++] = (uint8_t)(x & 0xFF);  // L
  };
  auto volt = [](uint16_t mv) { return (uint8_t)constrain((int)(mv / 10) - 110, 0, 255); };  // (mV/10) - 110

  u8(_addr);                               // 0     bat ID
  u8(0x20);                                // 1     function: write
  u8(0x11);                                // 2
  u16(p.ahMax);                            // 3-4   Ah Max
  u16(p.ahCapacity);                       // 5-6   Ah Capacity
  u8(p.balDiff);                           // 7     x1 mV
  u8((uint8_t)(p.balMin / 20));            // 8     /20 mV
  u16(p.chargeMax);                        // 9-10  x1 A
  u8(p.delayOcc);                          // 11    x1 detik
  u16(p.dischargeMax);                     // 12-13 x1 A
  u8(p.delayOcd);                          // 14    x1 detik
  u16(p.shortCircuit);                     // 15-16 x1 A
  u8((uint8_t)roundf(p.rShunt * 200.0f));  // 17    x200 mOhm
  u8(volt(p.vMax));                        // 18
  u8(volt(p.recoveryOvp));                 // 19
  u8(volt(p.vMin));                        // 20
  u8(volt(p.recoveryUvp));                 // 21
  u8(p.tBatMax);                           // 22
  u8(p.recoveryOtb);                       // 23
  u8(p.tMasterMax);                        // 24
  u8(p.recoveryOtm);                       // 25
  u8(p.daySleep);                          // 26

  const uint16_t crc = BMSUART::crc16(f, i);
  f[i++] = crc & 0xFF;         // CRC low
  f[i++] = (crc >> 8) & 0xFF;  // CRC high

  bmsUart.send(f, i);

  Serial.print("WRITE PARAM == ");
  for (size_t k = 0; k < i; k++) Serial.printf("0x%02X ", f[k]);
  Serial.println();

  // Jeda ke request periodik berikutnya, lalu paksa baca ulang parameter untuk verifikasi
  lastRequestTimeBms = millis();
  paramLastRequestTime = millis() - paramRequestInterval;
}

// Function for read every data incoming from BMS
void BMS::readDataBms() {
  static uint8_t rx[BMS_UART_MAX_FRAME];
  uint16_t len = 0;

  if (bmsUart.readFrame(rx, len)) {
    if (BMS::process(rx, len)) {
      bmsReplyTime = millis();

      if (BMS::checkAllReady()) {
#if defined(DEBUG)
        printDataBms();
#endif
        resetCycle();
      }
    }
  }

  const unsigned long now = millis();
  if (now - bmsReplyTime >= bmsTimeout && now - bmsWarningTime >= bmsTimeout) {
    bmsWarningTime = now;
    counterRetry++;
    Serial.println("[WARNING] BMS is not responding. Check the TX/RX cables, baud rate, and address.");
#if defined(DEBUG)
    Serial.println(counterRetry);
#endif
  }

  if (counterRetry > 5) {
    data = {};
    counterRetry = 0;
#if defined(DEBUG)
    Serial.println("Data Reset, Koneksi BMS putus");
#endif
  }
}

// Function for build request data BMS (Every frame MODBUS)
bool BMS::buildRequest(uint8_t* frame, bool* firstCycle) {
  const stepReq* steps = step;
  const uint8_t count = sizeof(step) / sizeof(step[0]);

  if (reqStep >= count) reqStep = 0;
  const bool start = (reqStep == 0);
  if (start) resetCycle();  // siklus baru -> buang counter siklus sebelumnya

  frame[0] = _addr;
  frame[1] = 0x01;
  frame[2] = steps[reqStep].type;
  frame[3] = steps[reqStep].sub;
  frame[4] = 0x00;
  frame[5] = 0x00;

  const uint16_t crc = bmsUart.crc16(frame, 6);
  frame[6] = crc & 0xFF;         // CRC low
  frame[7] = (crc >> 8) & 0xFF;  // CRC high

  if (++reqStep >= count) reqStep = 0;
  if (firstCycle) *firstCycle = start;
  return true;
}

// Function for build request parameter BMS
bool BMS::buildParamRequest(uint8_t* frame) {
  memset(frame, 0, paramReqLen);
  frame[0] = 0x91;
  frame[1] = 0x10;

  const uint16_t crc = bmsUart.crc16(frame, paramReqLen - 2);
  frame[paramReqLen - 2] = crc & 0xFF;         // CRC low
  frame[paramReqLen - 1] = (crc >> 8) & 0xFF;  // CRC high
  return true;
}

// Function for print data BMS
void BMS::printDataBms() {
  Serial.printf("===== BMS =====\n");
  Serial.printf("SOC     : %u %%\n", data.soc);
  Serial.printf("SOH     : %u %%\n", data.soh);
  Serial.printf("Vpack   : %.3f V\n", data.vpack);
  Serial.printf("Ipack   : %.2f A (sign=%d)\n", data.ipack, data.sign);
  Serial.printf("Error   : 0x%08lX\n", (unsigned long)data.error);
  Serial.printf("Warning : 0x%08lX\n", (unsigned long)data.warning);

  Serial.print("Cell (mV):");
  for (uint8_t i = 0; i < MAX_CELL; i++) {
    Serial.printf(" %u", data.cellVoltage[i]);
  }
  Serial.println();

  const uint8_t tempCount = 15;
  Serial.print("Temp    :");
  for (uint8_t i = 0; i < tempCount; i++) {
    Serial.printf(" %u", data.temperature[i]);
  }
  Serial.println();

  Serial.print("Mosfet Temp: ");
  Serial.printf("%d", data.mosfetTemp);
  Serial.println();

  Serial.printf("AH      : %u\n", data.ah);
  Serial.printf("Cycle   : %u\n", data.cycle);

  Serial.print("Temp 1-4:");
  for (uint8_t i = 0; i < 4; i++) {
    Serial.printf(" %d", data.packTemp[i]);
  }
  Serial.println();

  Serial.printf("SN      : %08lX\n", (unsigned long)data.serialNumber);
  Serial.printf("FW      : %08lX\n", (unsigned long)data.firmwareVersion);
  Serial.println();
}

// Function for print data parameter BMS
void BMS::printParamBms() {
  Serial.println("===== PARAMETER BMS =====");
  Serial.printf("Ah Max / Ah Cap : %u / %u\n", param.ahMax, param.ahCapacity);
  Serial.printf("Bal Diff / Min  : %u mV / %u mV\n", param.balDiff, param.balMin);
  Serial.printf("Charge Max      : %u A (delay %u s)\n", param.chargeMax, param.delayOcc);
  Serial.printf("Discharge Max   : %u A (delay %u s)\n", param.dischargeMax, param.delayOcd);
  Serial.printf("Short Circuit   : %u A\n", param.shortCircuit);
  Serial.printf("R-Shunt         : %.3f\n", param.rShunt);
  Serial.printf("Vmax / rec OVP  : %u / %u mV\n", param.vMax, param.recoveryOvp);
  Serial.printf("Vmin / rec UVP  : %u / %u mV\n", param.vMin, param.recoveryUvp);
  Serial.printf("T-Bat / rec     : %u / %u C\n", param.tBatMax, param.recoveryOtb);
  Serial.printf("T-Master / rec  : %u / %u C\n", param.tMasterMax, param.recoveryOtm);
  Serial.printf("Day Sleep       : %u hari\n", param.daySleep);
  Serial.printf("SoH Flag/Cycle/Ah: %u / %u / %u\n", param.sohFlag, param.cycle, param.ah);
  Serial.println();
}

// Function for sending command (This function called inside the sendResetSocBms and SendResetBmS)
void BMS::sendCommand(uint8_t cmdId, const char* type) {
  uint8_t f[8] = {0x91, 0x30, cmdId, 0x00, 0x00, 0x00};

  const uint16_t crc = bmsUart.crc16(f, 6);
  f[6] = crc & 0xFF;         // CRC low
  f[7] = (crc >> 8) & 0xFF;  // CRC high

  bmsUart.send(f, sizeof(f));

  Serial.printf("%s == ", type);
  for (uint8_t k = 0; k < sizeof(f); k++) Serial.printf("0x%02X ", f[k]);
  Serial.println();

  lastRequestTimeBms = millis();  // jeda ke request periodik berikutnya
}

// Function to send command to BMS to reset soc
void BMS::sendResetSocBms() { sendCommand(0x01, "RESET SOC"); }  // id 0x01: reset SOC

// Function to send command to BMS to reset BMS
void BMS::sendResetBms() { sendCommand(0x02, "RESET BMS"); }