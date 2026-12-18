#include "inverterZamdon.h"

#if defined(INVERTER_MODEL_ZAMDON)

#include <string.h>
#include <time.h>

#include "rs485.h"

extern RS485 rs485Inverter;

#ifdef DEBUG
#define ZLOG(...) Serial.printf(__VA_ARGS__)
#else
#define ZLOG(...)
#endif

namespace {

// ======================================================
//  Peta register (sama dengan realtimeRegs[] di zamdon_ESP32C3_1.ino)
//  Indeks array = alamat register, kecuali R_OUT_FREQ (0x0062, disimpan di indeks 68)
// ======================================================
constexpr uint8_t REG_COUNT = 69;

enum : uint8_t {
  R_INV_VOLT = 2,        // 0x0002  V
  R_GRID_VOLT = 5,       // 0x0005  V
  R_LOAD_CURR = 6,       // 0x0006  x0.1 A
  R_GRID_CURR = 7,       // 0x0007  x0.1 A
  R_BATT_VOLT = 8,       // 0x0008  x0.1 V
  R_PV1_CURR = 11,       // 0x000B  x0.1 A
  R_PV1_VOLT = 12,       // 0x000C  x0.1 V
  R_PV2_CURR = 13,       // 0x000D  x0.1 A
  R_PV2_VOLT = 14,       // 0x000E  x0.1 V
  R_GRID_FREQ = 18,      // 0x0012  x0.1 Hz
  R_DEV_MODE = 20,       // 0x0014  0x33 mains, 0x66 PV, 0x99 battery
  R_SYS_FLAGS = 23,      // 0x0017
  R_INV_FLAGS = 24,      // 0x0018
  R_DC_FLAGS = 25,       // 0x0019
  R_MPPT_FLAGS = 26,     // 0x001A
  R_LOAD_POWER = 32,     // 0x0020  W
  R_LITHIUM_ALARM = 54,  // 0x0036  bit alarm lithium
  R_PV1_POWER = 55,      // 0x0037  W
  R_PV2_POWER = 56,      // 0x0038  W
  R_PV1_KWH = 57,        // 0x0039  kWh
  R_PV2_KWH = 58,        // 0x003A  kWh
  R_BATT_POWER = 62,     // 0x003E  W
  R_BATT_CHG_KWH = 63,   // 0x003F  kWh
  R_BATT_DSG_KWH = 64,   // 0x0040  kWh
  R_LOAD_KWH = 65,       // 0x0041  kWh
  R_MAINS_POWER = 66,    // 0x0042  W
  R_MAINS_KWH = 67,      // 0x0043  kWh
  R_OUT_FREQ = 68        // 0x0062 byte rendah = frekuensi output (Hz)
};

// Blok baca (FC 03), sama dengan pembagian blok di .ino
struct Job {
  uint16_t addr;
  uint8_t count;
  uint8_t dst;  // indeks awal di Unit::reg[]
  bool slow;    // true -> dibaca jarang (ZAMDON_SLOW_INTERVAL_MS)
};

const Job JOBS[] = {
    {0x0000, 27, 0, false},   // telemetri utama + flag status
    {0x0020, 9, 32, false},   // load power + flag on-grid
    {0x0030, 7, 48, false},   // lithium
    {0x0037, 13, 55, false},  // daya & energi
    {0x0062, 1, 68, true},    // frekuensi output (setting)
};
constexpr uint8_t JOB_COUNT = sizeof(JOBS) / sizeof(JOBS[0]);

// Bit yang dianggap fault/alarm -> kode string di error_code[]
// (bit status operasional seperti "PLN mati" tidak dimasukkan)
struct FaultBit {
  uint8_t reg;
  uint8_t bit;
  const char* code;
};

const FaultBit FAULTS[] = {
    // System flags 0x0017
    {R_SYS_FLAGS, 4, "SYS_BUS_SOFTSTART"},
    {R_SYS_FLAGS, 7, "SYS_OUTPUT_SHORT"},
    {R_SYS_FLAGS, 11, "SYS_SAMPLING"},
    // Inverter flags 0x0018
    {R_INV_FLAGS, 1, "GRID_OVER_V"},
    {R_INV_FLAGS, 2, "GRID_UNDER_V"},
    {R_INV_FLAGS, 9, "INV_OVER_TEMP"},
    {R_INV_FLAGS, 10, "INV_VOLT_ABNORMAL"},
    {R_INV_FLAGS, 11, "OVERLOAD_PROT"},
    {R_INV_FLAGS, 12, "OVERLOAD_ALARM"},
    // DC flags 0x0019
    {R_DC_FLAGS, 1, "BATT_OVER_V"},
    {R_DC_FLAGS, 2, "BATT_HIGH_V_ALARM"},
    {R_DC_FLAGS, 3, "BATT_UNDER_V"},
    {R_DC_FLAGS, 4, "BATT_LOW_V_ALARM"},
    {R_DC_FLAGS, 5, "BUS_OVER_V"},
    {R_DC_FLAGS, 6, "BUS_UNDER_V"},
    {R_DC_FLAGS, 8, "BATT_DISCONNECTED"},
    {R_DC_FLAGS, 9, "BUS_V_ABNORMAL"},
    {R_DC_FLAGS, 10, "DC_OVER_TEMP"},
    // MPPT flags 0x001A
    {R_MPPT_FLAGS, 0, "PV2_OVER_V"},
    {R_MPPT_FLAGS, 2, "PV1_OVER_V"},
    {R_MPPT_FLAGS, 6, "MPPT_OVER_TEMP"},
    // Lithium alarm 0x0036
    {R_LITHIUM_ALARM, 0, "BMS_CELL_OVER_V"},
    {R_LITHIUM_ALARM, 1, "BMS_CELL_UNDER_V"},
    {R_LITHIUM_ALARM, 2, "BMS_PACK_OVER_V"},
    {R_LITHIUM_ALARM, 3, "BMS_PACK_UNDER_V"},
    {R_LITHIUM_ALARM, 4, "BMS_DSG_OVER_I"},
    {R_LITHIUM_ALARM, 5, "BMS_CHG_OVER_I"},
    {R_LITHIUM_ALARM, 6, "BMS_DSG_OVER_T"},
    {R_LITHIUM_ALARM, 7, "BMS_DSG_UNDER_T"},
    {R_LITHIUM_ALARM, 8, "BMS_CHG_OVER_T"},
    {R_LITHIUM_ALARM, 9, "BMS_CHG_UNDER_T"},
    {R_LITHIUM_ALARM, 10, "BMS_MOS_ENV_T"},
    {R_LITHIUM_ALARM, 13, "BMS_LOW_V_SHUTDOWN"},
};
constexpr uint8_t FAULT_COUNT = sizeof(FAULTS) / sizeof(FAULTS[0]);

// ======================================================
//  State per inverter & scheduler
// ======================================================
struct Unit {
  uint16_t reg[REG_COUNT];
  bool online;
  uint8_t failCount;  // gagal berturut-turut
  bool slowDone;
  uint32_t lastSlowMs;
};

Unit g_unit[INVERTER_COUNT];

enum class State : uint8_t { IDLE, WAIT };

State g_state = State::IDLE;
uint8_t g_cur = 0;  // inverter yang sedang/akan dibaca
uint8_t g_job = 0;  // blok yang sedang/akan dibaca
bool g_running = false;
bool g_started = false;
uint32_t g_cycleStartMs = 0;
uint32_t g_sentMs = 0;       // waktu request terakhir dikirim
uint32_t g_idleSinceMs = 0;  // waktu aktivitas bus terakhir selesai

uint8_t g_rx[RS485_MAX_FRAME];

// ---------- Helper ----------
template <size_t N>
void setStr(char (&dst)[N], const char* src) {
  strlcpy(dst, src, N);
}

template <size_t N>
void setTimestamp(char (&dst)[N]) {
  const time_t t = time(nullptr);
  if (t < 1700000000) {  // waktu belum sinkron (NTP) -> kosong
    dst[0] = '\0';
    return;
  }
  struct tm tmv;
  localtime_r(&t, &tmv);
  if (strftime(dst, N, "%Y-%m-%dT%H:%M:%S", &tmv) == 0) dst[0] = '\0';
}

void addError(InverterData& out, const char* code) {
  if (out.errorcode_count >= INVERTER_MAX_ERRORS) return;
  setStr(out.error_code[out.errorcode_count], code);
  out.errorcode_count++;
}

inline uint8_t slaveOf(uint8_t index) { return (uint8_t)(ZAMDON_SLAVE_ID_BASE + index); }

// Blok berikutnya (>= from) yang perlu dibaca untuk inverter ini; JOB_COUNT jika tidak ada.
uint8_t nextJob(const Unit& u, uint8_t from, uint32_t now) {
  for (uint8_t j = from; j < JOB_COUNT; j++) {
    if (!u.online && j > 0) break;  // offline: cukup probe blok pertama
    if (JOBS[j].slow && u.slowDone && (now - u.lastSlowMs) < ZAMDON_SLOW_INTERVAL_MS) continue;
    return j;
  }
  return JOB_COUNT;
}

// Cari (inverter, blok) berikutnya mulai dari g_cur/g_job. false = siklus selesai.
bool seek(uint32_t now) {
  while (g_cur < INVERTER_COUNT) {
    const uint8_t j = nextJob(g_unit[g_cur], g_job, now);
    if (j < JOB_COUNT) {
      g_job = j;
      return true;
    }
    g_cur++;
    g_job = 0;
  }
  return false;
}

// ---------- Modbus RTU via RS485 ----------
void sendRequest(uint8_t slave, const Job& job) {
  uint8_t f[8];
  f[0] = slave;
  f[1] = 0x03;
  f[2] = (job.addr >> 8) & 0xFF;
  f[3] = job.addr & 0xFF;
  f[4] = 0x00;
  f[5] = job.count;

  const uint16_t crc = rs485Inverter.crc16(f, 6);
  f[6] = crc & 0xFF;         // CRC low
  f[7] = (crc >> 8) & 0xFF;  // CRC high

  rs485Inverter.send(f, 8);
}

bool parseResponse(const uint8_t* rx, uint16_t len, uint8_t slave, const Job& job, uint16_t* dst) {
  if (len < 5) return false;
  if (rx[0] != slave || rx[1] != 0x03) return false;  // termasuk respon exception (0x83)

  const uint8_t bytes = job.count * 2;
  if (rx[2] != bytes || len != (uint16_t)(5 + bytes)) return false;

  const uint16_t crcRx = (uint16_t)rx[len - 2] | ((uint16_t)rx[len - 1] << 8);
  if (rs485Inverter.crc16(rx, len - 2) != crcRx) return false;

  for (uint8_t i = 0; i < job.count; i++) {
    dst[i] = ((uint16_t)rx[3 + i * 2] << 8) | rx[4 + i * 2];
  }
  return true;
}

void finishJob(bool ok) {
  Unit& u = g_unit[g_cur];
  const Job& job = JOBS[g_job];

  if (ok) {
    u.failCount = 0;
    if (!u.online) {
      u.online = true;
      Serial.printf("[ZAMDON] inverter %u online\n", (unsigned)g_cur);
    }
    if (job.slow) {
      u.slowDone = true;
      u.lastSlowMs = millis();
    }
  } else {
    if (u.failCount < 255) u.failCount++;
    Serial.printf("[ZAMDON] inverter %u gagal baca 0x%04X (%u)\n", (unsigned)g_cur, job.addr, (unsigned)u.failCount);

    if (u.online && u.failCount >= ZAMDON_OFFLINE_FAILS) {
      u.online = false;
      u.slowDone = false;
      memset(u.reg, 0, sizeof(u.reg));  // buang data lama
      Serial.printf("[ZAMDON] inverter %u offline\n", (unsigned)g_cur);
    }
  }

  g_job++;
  g_state = State::IDLE;
  g_idleSinceMs = millis();
}

}  // namespace

// ======================================================
//  API driver
// ======================================================
namespace InverterDriver {

void begin() {
  rs485Inverter.begin();

  memset(g_unit, 0, sizeof(g_unit));
  g_state = State::IDLE;
  g_cur = 0;
  g_job = 0;
  g_running = false;
  g_started = false;
  g_idleSinceMs = millis();
}

// Non-blocking: tiap panggilan mengerjakan satu langkah saja
// (kirim request, atau cek respon/timeout).
void update() {
  const uint32_t now = millis();

  // ---- Menunggu respon ----
  if (g_state == State::WAIT) {
    uint16_t len = 0;

    if (rs485Inverter.readFrame(g_rx, len, ZAMDON_FRAME_GAP_MS)) {
      const bool ok = parseResponse(g_rx, len, slaveOf(g_cur), JOBS[g_job], g_unit[g_cur].reg + JOBS[g_job].dst);
      finishJob(ok);
    } else if (now - g_sentMs >= ZAMDON_TIMEOUT_MS) {
      finishJob(false);
    }
    return;
  }

  // ---- Idle: kirim request berikutnya ----
  if (now - g_idleSinceMs < ZAMDON_REQ_GAP_MS) return;

  if (!g_running) {
    if (g_started && (now - g_cycleStartMs) < ZAMDON_POLL_INTERVAL_MS) return;
    g_running = true;
    g_started = true;
    g_cycleStartMs = now;
    g_cur = 0;
    g_job = 0;
  }

  if (!seek(now)) {  // semua inverter selesai -> tunggu siklus berikutnya
    g_running = false;
    return;
  }

  sendRequest(slaveOf(g_cur), JOBS[g_job]);
  g_sentMs = millis();
  g_state = State::WAIT;
}

// Isi InverterData dari data terakhir. Untuk index valid selalu true:
// inverter offline/belum terbaca -> nilai default (+ error COMM_TIMEOUT setelah gagal berulang),
// sesuai kebutuhan CborManager (selalu kirim INVERTER_COUNT elemen).
bool getData(uint8_t index, InverterData& out) {
  if (index >= INVERTER_COUNT) return false;

  out = InverterData{};
  const Unit& u = g_unit[index];

  if (!u.online) {
    if (u.failCount >= ZAMDON_OFFLINE_FAILS) addError(out, "COMM_TIMEOUT");
    return true;
  }

  const uint16_t* r = u.reg;

  // ---------- Mode operasi ----------
  // 0x99 = Battery Priority -> battery_first; Mains/PV Priority -> load_first
  setStr(out.operation_mode, (r[R_DEV_MODE] == 0x99) ? "battery_first" : "load_first");

  // ---------- Error code ----------
  out.errorcode_count = 0;
  for (uint8_t i = 0; i < FAULT_COUNT; i++) {
    if (r[FAULTS[i].reg] & (1u << FAULTS[i].bit)) addError(out, FAULTS[i].code);
  }

  // ---------- Battery ----------
  out.battery.power = (float)(int16_t)r[R_BATT_POWER];
  out.battery.energy_charge = (float)r[R_BATT_CHG_KWH];
  out.battery.energy_discharge = (float)r[R_BATT_DSG_KWH];
  out.battery.voltage = r[R_BATT_VOLT] * 0.1f;
  setTimestamp(out.battery.timestamp);

  // ---------- Generator: tidak ada di Zamdon (dibiarkan default) ----------

  // ---------- Grid (PLN, 1 fasa -> indeks 0) ----------
  out.grid.power = (float)r[R_MAINS_POWER];
  out.grid.power_each[0] = out.grid.power;
  out.grid.energy_total = (float)r[R_MAINS_KWH];
  out.grid.voltage[0] = (float)r[R_GRID_VOLT];
  out.grid.current[0] = r[R_GRID_CURR] * 0.1f;
  out.grid.freq = r[R_GRID_FREQ] * 0.1f;
  setTimestamp(out.grid.timestamp);

  // ---------- Load (output inverter, 1 fasa -> indeks 0) ----------
  out.load.power = (float)r[R_LOAD_POWER];
  out.load.power_each[0] = out.load.power;
  out.load.energy_total = (float)r[R_LOAD_KWH];
  out.load.voltage[0] = (float)r[R_INV_VOLT];
  out.load.current[0] = r[R_LOAD_CURR] * 0.1f;
  out.load.freq = (float)(r[R_OUT_FREQ] & 0xFF);
  setTimestamp(out.load.timestamp);

  // ---------- Solar (2 MPPT -> indeks 0 dan 1) ----------
  out.solar.power = (float)r[R_PV1_POWER] + (float)r[R_PV2_POWER];
  out.solar.power_each[0] = (float)r[R_PV1_POWER];
  out.solar.power_each[1] = (float)r[R_PV2_POWER];
  out.solar.energy_total = (float)r[R_PV1_KWH] + (float)r[R_PV2_KWH];
  out.solar.voltage[0] = r[R_PV1_VOLT] * 0.1f;
  out.solar.voltage[1] = r[R_PV2_VOLT] * 0.1f;
  out.solar.current[0] = r[R_PV1_CURR] * 0.1f;
  out.solar.current[1] = r[R_PV2_CURR] * 0.1f;
  setTimestamp(out.solar.timestamp);

  // ---------- Setting (TOU): tidak ada di register Zamdon V1.23 -> default ----------

  return true;
}

}  // namespace InverterDriver

#endif  // INVERTER_MODEL_ZAMDON