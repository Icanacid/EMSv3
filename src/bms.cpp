#include "bms.h"

#include "config.h"
#include "uart.h"  // Stm32Uart::crc16

// Log diagnosa (matikan dengan -DBMS_LOG_ENABLE=0)
#ifndef BMS_LOG_ENABLE
#define BMS_LOG_ENABLE 1
#endif
#if BMS_LOG_ENABLE
#define BMS_LOG(...) Serial.printf(__VA_ARGS__)
#else
#define BMS_LOG(...) ((void)0)
#endif

// Minta frame info (type 0x04: SN, versi firmware, status komunikasi) tiap siklus (0x91)
#ifndef BMS_REQUEST_INFO
#define BMS_REQUEST_INFO 1
#endif

// Jumlah cell yang dikirim STM32 (0x91). Satu frame cell memuat 16 cell.
// Kalau nanti > 16, tambahkan request {1,1}..{1,3} di kSteps91.
#ifndef BMS_91_CELLS
#define BMS_91_CELLS 16
#endif
static_assert(BMS_91_CELLS >= 1 && BMS_91_CELLS <= 16, "BMS_91_CELLS > 16 butuh request cell sub 1..3 di kSteps91");

// Balasan STM32 (0x91) selalu 38 byte:
//   [alamat][0x01][type][sub][32 byte data][CRC HI][CRC LO]
// Urutan CRC balasan kebalikan dari request (request: LO lalu HI).
static const uint16_t kReplyLen91 = 38;

// Balasan parameter (0x91): [batID][0x10][val1..val22][CRC HI][CRC LO] = 26 byte
static const uint16_t kParamDataLen = 38;
static const uint16_t kParamReplyLen = 38;

static inline uint16_t be16(const uint8_t* p) { return ((uint16_t)p[0] << 8) | p[1]; }

// ---------------------------------------------------------------------------
// Perbedaan antar alamat (selain nilai alamatnya sendiri):
//                      0x91                         0x99
//   vpack              raw / 1000                   raw / 100
//   error / warning    error msg[11..12],           error msg[11] & 0x0F,
//                      warning msg[13..14]          warning tidak diisi
//   cell               16 per frame, maks 16        5 per frame, maks 16
//   temp               15 x 2 byte, nilai mentah    5 x 1 byte, dibagi 10
//   validasi balasan   panjang 38 + CRC (hi,lo)     panjang minimal saja
//   frame duplikat     dibuang (counter)            tidak dicek
//   dataReady          pack + cell[0] + temp        setelah frame temp
// ---------------------------------------------------------------------------
static inline uint8_t cellsPerFrame(bool is91) { return is91 ? 16 : 5; }

static inline uint8_t maxCells(bool is91) { return is91 ? BMS_91_CELLS : 16; }

static inline uint8_t cellFrames(bool is91) { return (maxCells(is91) + cellsPerFrame(is91) - 1) / cellsPerFrame(is91); }

// true bila frame ini sudah pernah diterima pada siklus ini (counter saturasi di 255)
static bool seenBefore(uint8_t& counter) {
  const bool dup = counter > 0;
  if (counter < 255) counter++;
  return dup;
}

// ---------------------------------------------------------------------------
// Urutan request per siklus: {channel, subchannel}
//   0x99: pack, cell 1-5, 6-10, 11-15, 16, temperatur
//   0x91: pack, cell (16 cell = 1 frame), temperatur, info
// Cell sub 1-3 (cell 17-64) dan balancing (type 3) tidak diminta / belum diparse.
// ---------------------------------------------------------------------------
struct ReqStep {
  uint8_t type;
  uint8_t sub;
};

static const ReqStep kSteps99[] = {{0, 0}, {1, 0}, {1, 1}, {1, 2}, {1, 3}, {2, 0}};
static const ReqStep kSteps91[] = {
    {0, 0}, {1, 0}, {2, 0},
#if BMS_REQUEST_INFO
    {4, 0},  // SN, versi firmware, status komunikasi
#endif
#if BMS_REQUEST_BALANCING
    {3, 0}, {3, 1}, {3, 2}, {3, 3},  // balancing: belum diparse
#endif
};

// ================= INIT =================
void BMSDriver::init() {
  data = {};
  param = {};
  resetCounters();
}

void BMSDriver::resetCounters() { counters = {}; }

void BMSDriver::clearReady() { data.dataReady = false; }

uint8_t BMSDriver::cellCount() const { return maxCells(_is91); }

// ================= MAIN =================
bool BMSDriver::process(uint8_t* msg, uint16_t len) {
  if (!msg || (_addr != ADDR_0x91 && _addr != ADDR_0x99)) return false;

  if (len < 4) {
    BMS_LOG("[BMS 0x%02X] frame terlalu pendek: len=%u\n", _addr, len);
    return false;
  }
  if (msg[0] != _addr) {  // frame milik alamat lain
    BMS_LOG("[BMS 0x%02X] frame beralamat 0x%02X diabaikan (len=%u)\n", _addr, msg[0], len);
    return false;
  }

  // Balasan parameter punya function ID 0x10 di byte ke-2 (frame data biasa: 0x01)
  if (_is91 && msg[1] == 0x10) return processParam(msg, len);

  if (_is91) {
    // Balasan STM32: panjang tetap + CRC (HI dulu, lalu LO)
    if (len != kReplyLen91) {
      BMS_LOG("[BMS 0x%02X] panjang frame salah: len=%u (harus %u)\n", _addr, len, kReplyLen91);
      return false;
    }
    const uint16_t calc = Stm32Uart::crc16(msg, len - 2);
    const uint16_t recv = ((uint16_t)msg[len - 2] << 8) | msg[len - 1];
    if (calc != recv) {
      BMS_LOG("[BMS 0x%02X] CRC salah: hitung=%04X terima=%04X\n", _addr, calc, recv);
      return false;
    }
  } else if (len < 12) {  // 0x99: minimal 12 byte (sama seperti kode lama)
    BMS_LOG("[BMS 0x%02X] frame terlalu pendek: len=%u\n", _addr, len);
    return false;
  }

  const uint8_t type = msg[2];
  const uint8_t sub = msg[3];
  BMS_LOG("[BMS 0x%02X] RX type=%02X sub=%02X len=%u\n", _addr, type, sub, len);

  if (type == 0x00 && sub == 0x00) {  // PACK
    if (len < (_is91 ? 33 : 12)) {
      BMS_LOG("[BMS 0x%02X] frame pack terlalu pendek (len=%u)\n", _addr, len);
      return false;
    }
    if (_is91 && seenBefore(counters.counterPack)) return false;
    parsePack(msg);

  } else if (type == 0x01) {  // CELL
    if (sub >= cellFrames(_is91)) return false;
    const uint8_t perFrame = cellsPerFrame(_is91);
    const uint8_t first = sub * perFrame;
    const uint8_t n = (maxCells(_is91) - first < perFrame) ? (maxCells(_is91) - first) : perFrame;
    if (len < 4 + 2 * n) {
      BMS_LOG("[BMS 0x%02X] frame cell terlalu pendek (len=%u, butuh %u)\n", _addr, len, 4 + 2 * n);
      return false;
    }
    if (_is91 && seenBefore(counters.counterCell[sub])) return false;
    parseCell(msg);

  } else if (type == 0x02 && sub == 0x00) {  // TEMP (hanya subchannel 0)
    if (len < (_is91 ? 34 : 9)) {
      BMS_LOG("[BMS 0x%02X] frame temp terlalu pendek (len=%u)\n", _addr, len);
      return false;
    }
    if (_is91 && seenBefore(counters.counterTemp)) return false;
    parseTemp(msg);
    if (!_is91) data.dataReady = true;  // 0x99: siklus selesai setelah frame temp

  } else if (_is91 && type == 0x04 && sub == 0x00) {  // INFO
    if (len < 17) {
      BMS_LOG("[BMS 0x%02X] frame info terlalu pendek (len=%u)\n", _addr, len);
      return false;
    }
    data.serialNumber = ((uint32_t)msg[4] << 24) | ((uint32_t)msg[5] << 16) | ((uint32_t)msg[6] << 8) | msg[7];
    data.firmwareVersion = ((uint32_t)msg[8] << 24) | ((uint32_t)msg[9] << 16) | ((uint32_t)msg[10] << 8) | msg[11];
    data.commBq = msg[12];
    data.commMcu = msg[13];
    data.commEms = msg[14];
    data.saveSoc = msg[15];
    data.commCan = msg[16];
    return true;  // tidak ikut menentukan dataReady

  } else if (_is91 && type == 0x03) {  // BALANCING: belum diparse
    // BMS menjawab, jadi frame dianggap valid (agar pengawas timeout di main tidak salah memperingatkan)
    return true;

  } else {
    BMS_LOG("[BMS 0x%02X] tipe frame tidak dikenal: type=%02X sub=%02X\n", _addr, type, sub);
    return false;
  }

  if (_is91) data.dataReady = checkAllReady();
  return true;
}

// ================= READY CHECK (0x91) =================
bool BMSDriver::checkAllReady() const {
  return counters.counterPack > 0 && counters.counterCell[0] > 0 && counters.counterTemp > 0;
}

// ================= PACK =================
void BMSDriver::parsePack(const uint8_t* msg) {
  data.soc = msg[4];
  data.soh = msg[5];

  const uint16_t v = (msg[6] << 8) | msg[7];
  data.vpack = (float)v / (_is91 ? 1000.0f : 100.0f);

  const int16_t i = (int16_t)((msg[8] << 8) | msg[9]);
  data.sign = msg[10];
  data.ipack = (float)(data.sign == 0 ? i : -i) / 100.0f;

  if (_is91) {
    // ErrorCode = msg[11..14], Warning = msg[15..18] (32 bit, byte tertinggi dulu)
    data.error = ((uint32_t)msg[11] << 24) | ((uint32_t)msg[12] << 16) | ((uint32_t)msg[13] << 8) | msg[14];
    data.warning = ((uint32_t)msg[15] << 24) | ((uint32_t)msg[16] << 16) | ((uint32_t)msg[17] << 8) | msg[18];

    data.ah = (msg[19] << 8) | msg[20];     // AH (H,L), nilai mentah
    data.cycle = (msg[21] << 8) | msg[22];  // Cycle (H,L)
    for (uint8_t i = 0; i < 4; i++) {       // temp 1-4 (H,L), nilai mentah
      data.packTemp[i] = (int16_t)((msg[23 + i * 2] << 8) | msg[24 + i * 2]);
    }
    data.cd = msg[31];  // CD
    data.ld = msg[32];  // LD
  }
}

// ================= CELL =================
void BMSDriver::parseCell(const uint8_t* msg) {
  const uint16_t sub = msg[3];
  const uint8_t perFrame = cellsPerFrame(_is91);

  for (uint8_t i = 0; i < perFrame; i++) {
    const uint16_t idx = sub * perFrame + i;
    if (idx >= maxCells(_is91)) break;

    data.cellVoltage[idx] = (msg[4 + i * 2] << 8) | msg[5 + i * 2];
  }
}

// ================= TEMP =================
void BMSDriver::parseTemp(const uint8_t* msg) {
  if (_is91) {
    // 15 suhu x 2 byte di msg[4..33]. msg[34..35] = 0x00, diabaikan.
    const uint8_t maxTemp = sizeof(data.temperature) / sizeof(data.temperature[0]);
    for (uint8_t i = 0; i < 15 && i < maxTemp; i++) {
      data.temperature[i] = (msg[4 + i * 2] << 8) | msg[5 + i * 2];
    }
  } else {
    for (uint8_t i = 0; i < 5; i++) {
      data.temperature[i] = msg[4 + i] / 10;  // satuan 0.1; pecahan terbuang (array bertipe uint16_t)
    }
  }
}

// ================= REQUEST =================
// Frame: [alamat][0x01 = get data][channel][subchannel][0][0][CRC lo][CRC hi]
bool BMSDriver::buildRequest(uint8_t* frame, bool* awalSiklus) {
  if (!frame || (_addr != ADDR_0x91 && _addr != ADDR_0x99)) return false;

  const ReqStep* steps = _is91 ? kSteps91 : kSteps99;
  const uint8_t count = _is91 ? sizeof(kSteps91) / sizeof(kSteps91[0]) : sizeof(kSteps99) / sizeof(kSteps99[0]);

  if (_reqStep >= count) _reqStep = 0;
  const bool start = (_reqStep == 0);
  if (start) resetCounters();  // siklus baru -> buang counter siklus sebelumnya

  frame[0] = _addr;
  frame[1] = 0x01;
  frame[2] = steps[_reqStep].type;
  frame[3] = steps[_reqStep].sub;
  frame[4] = 0x00;
  frame[5] = 0x00;

  const uint16_t crc = Stm32Uart::crc16(frame, 6);
  frame[6] = crc & 0xFF;         // CRC low
  frame[7] = (crc >> 8) & 0xFF;  // CRC high

  if (++_reqStep >= count) _reqStep = 0;
  if (awalSiklus) *awalSiklus = start;
  return true;
}

// ================= PARAMETER =================
// Request: [alamat][0x10][0x01][0x00 x 21][CRC lo][CRC hi]
bool BMSDriver::buildParamRequest(uint8_t* frame) {
  if (!frame || !_is91) return false;

  memset(frame, 0, kParamReqLen);
  frame[0] = _addr;
  frame[1] = 0x10;

  const uint16_t crc = Stm32Uart::crc16(frame, kParamReqLen - 2);
  frame[kParamReqLen - 2] = crc & 0xFF;         // CRC low
  frame[kParamReqLen - 1] = (crc >> 8) & 0xFF;  // CRC high
  return true;
}

// Balasan: [batID][0x10][val1..val22][CRC HI][CRC LO]; tiap val 1 byte (konversi sama dengan frame write)
bool BMSDriver::processParam(const uint8_t* msg, uint16_t len) {
  if (len != kParamDataLen && len != kParamReplyLen) {
    BMS_LOG("[BMS 0x%02X] panjang frame parameter salah: len=%u (harus %u atau %u)\n", _addr, len, kParamDataLen,
            kParamReplyLen);
    return false;
  }

  // CRC dicek hanya bila frame membawanya (34 byte)
  if (len == kParamReplyLen) {
    const uint16_t calc = Stm32Uart::crc16(msg, len - 2);
    const uint16_t recv = ((uint16_t)msg[len - 2] << 8) | msg[len - 1];
    if (calc != recv) {
      BMS_LOG("[BMS 0x%02X] CRC parameter salah: hitung=%04X terima=%04X\n", _addr, calc, recv);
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
  param.ready = true;

  BMS_LOG("[BMS 0x%02X] parameter diterima\n", _addr);
  return true;
}