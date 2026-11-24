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

// ---------------------------------------------------------------------------
// Perbedaan antar alamat (selain nilai alamatnya sendiri):
//                      0x91                         0x99
//   vpack              raw / 1000                   raw / 100
//   error / warning    error msg[11..12],           error msg[11] & 0x0F,
//                      warning msg[13..14]          warning tidak diisi
//   cell               16 per frame, maks 16        5 per frame, maks 16
//   temp               12 x 2 byte, nilai mentah    5 x 1 byte, dibagi 10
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
//   0x91: pack, cell (16 cell = 1 frame), temperatur
// STM32 tidak menjawab cell sub 1-3 maupun balancing (type 3/4), jadi tidak diminta.
// ---------------------------------------------------------------------------
struct ReqStep {
  uint8_t type;
  uint8_t sub;
};

static const ReqStep kSteps99[] = {{0, 0}, {1, 0}, {1, 1}, {1, 2}, {1, 3}, {2, 0}};
static const ReqStep kSteps91[] = {
    {0, 0}, {1, 0}, {2, 0},
#if BMS_REQUEST_BALANCING
    {3, 0}, {3, 1}, {3, 2}, {3, 3}, {4, 0},  // balancing: belum dijawab STM32 & belum diparse
#endif
};

// ================= INIT =================
void BMSDriver::init() {
  data = {};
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
    if (len < (_is91 ? 15 : 12)) {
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
    if (len < (_is91 ? 28 : 9)) {
      BMS_LOG("[BMS 0x%02X] frame temp terlalu pendek (len=%u)\n", _addr, len);
      return false;
    }
    if (_is91 && seenBefore(counters.counterTemp)) return false;
    parseTemp(msg);
    if (!_is91) data.dataReady = true;  // 0x99: siklus selesai setelah frame temp

  } else if (_is91 && (type == 0x03 || type == 0x04)) {  // BALANCING: belum diparse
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
    // ErrorCode = msg[11..12], Warning = msg[13..14]
    data.error = (msg[11] << 24) | (msg[12] << 16) | (msg[13] << 8) | msg[14];
    data.warning = (msg[15] << 24) | (msg[16] << 16) | (msg[17] << 8) | msg[18];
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
    // 12 suhu x 2 byte di msg[4..27]. msg[28..35] sisa buffer STM32, diabaikan.
    for (uint8_t i = 0; i < 12; i++) {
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