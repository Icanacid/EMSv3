#include "inverterDeye15kw.h"

#if defined(INVERTER_MODEL_DEYE15KW)

#include <string.h>

#include "rs485.h"

extern RS485 rs485Inverter;

#ifdef DEBUG
#define DLOG(...) Serial.printf(__VA_ARGS__)
#else
#define DLOG(...)
#endif

namespace {

// ======================================================
//  Blok baca (alamat awal & jumlah register diambil dari contoh InverterDeye15kW:
//  byte count 0x06/0x46/0x2E/0x3A/0x30/0x38/0x26 = 3/35/23/29/24/28/19 register)
//  Blok pertama sengaja yang terkecil: dipakai untuk probe saat inverter offline.
// ======================================================
struct Job {
  uint16_t addr;
  uint8_t count;
};

const Job JOBS[] = {
    {62, 3},    // RTC inverter (tahun/bulan, hari/jam, menit/detik)
    {501, 35},  // energi harian & total (generator, baterai, grid, load, PV)
    {536, 23},  // energi generator + warning (553-554) + fault (555-558)
    {587, 29},  // baterai, tegangan/arus/frekuensi grid
    {615, 24},  // daya sisi grid (low word)
    {644, 28},  // tegangan/arus/daya/frekuensi load
    {672, 19},  // PV1-PV4 + daya grid (high word)
};
constexpr uint8_t JOB_COUNT = sizeof(JOBS) / sizeof(JOBS[0]);
constexpr uint8_t MAX_JOB_REGS = 35;  // >= count terbesar di JOBS[]
constexpr uint8_t J_ALARM = 2;        // indeks blok yang berisi warning/fault

// ======================================================
//  State per inverter & scheduler
// ======================================================
struct Unit {
  uint16_t reg[JOB_COUNT][MAX_JOB_REGS];
  bool online;
  uint8_t failCount;  // gagal berturut-turut
#ifdef DEBUG
  uint16_t lastAlarm[6];  // untuk log saat alarm berubah
#endif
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

inline uint8_t slaveOf(uint8_t index) { return (uint8_t)(DEYE15K_SLAVE_ID_BASE + index); }

// Ambil register berdasarkan alamat Modbus dari cache hasil baca (0 jika belum terbaca)
uint16_t reg(const Unit& u, uint16_t addr) {
  for (uint8_t j = 0; j < JOB_COUNT; j++) {
    if (addr >= JOBS[j].addr && addr < (uint16_t)(JOBS[j].addr + JOBS[j].count)) {
      return u.reg[j][addr - JOBS[j].addr];
    }
  }
  return 0;
}

inline uint32_t u32(uint16_t lo, uint16_t hi) { return ((uint32_t)hi << 16) | lo; }

inline int32_t s32(uint16_t lo, uint16_t hi) { return (int32_t)u32(lo, hi); }

// Kode alarm sebagai string pendek: "F35" (fault) / "W31" (warning)
void addCode(InverterData& out, char prefix, uint8_t n) {
  if (out.errorcode_count >= INVERTER_MAX_ERRORS) return;
  snprintf(out.error_code[out.errorcode_count], sizeof(out.error_code[0]), "%c%02u", prefix, (unsigned)n);
  out.errorcode_count++;
}

void addError(InverterData& out, const char* text) {
  if (out.errorcode_count >= INVERTER_MAX_ERRORS) return;
  setStr(out.error_code[out.errorcode_count], text);
  out.errorcode_count++;
}

// ---------- Log alarm (hanya saat DEBUG) ----------
#ifdef DEBUG
struct CodeInfo {
  uint8_t code;
  const char* text;
};

const CodeInfo WARN_INFO[] = {
    {2, "FAN_IN_Warn"},        {3, "Grid_phase_warn"},    {4, "Meter_offline_warn"},  {5, "CT_WRONG_direction_warn"},
    {6, "CT_Notconnect_warn"}, {7, "FAN_OUT1_Warn"},      {8, "FAN_OUT2_Warn"},       {9, "FAN_OUT3_Warn"},
    {10, "VW_activate"},       {31, "Battery_comm_warn"}, {32, "Parallel_comm_warn"},
};

const CodeInfo FAULT_INFO[] = {
    {1, "DC_Inversed_Failure"},
    {2, "DC_Insulation_Failure"},
    {3, "GFDI_Failure"},
    {4, "GFDI_Ground_Failure"},
    {5, "EEPROM_Read_Failure"},
    {6, "EEPROM_Write_Failure"},
    {7, "DCDC1_START_Failure"},
    {8, "DCDC2_START_Failure"},
    {9, "IGBT_Failure"},
    {10, "Auxiliary power supply failure"},
    {11, "AC_MainContactor_Failure"},
    {12, "AC_SlaveContactor_Failure"},
    {13, "Working_Mode_Change"},
    {14, "DC_OverCurr_Failure"},
    {15, "AC_OverCurr_SW_Failure"},
    {16, "GFCI_Failure"},
    {17, "Tz_PV_OverCurr_Fault"},
    {18, "AC side over current fault"},
    {19, "Tz_Integ_Fault"},
    {20, "DC side over current fault"},
    {21, "Tz_HV_Overcurr_Fault"},
    {22, "Emergency stop fault (Tz_EmergSStop_Fault)"},
    {23, "AC leakage current transient over current"},
    {24, "PV isolation resistance too low"},
    {25, "DC_Feedback_Fault"},
    {26, "DC busbar unbalanced"},
    {27, "BusUnbalance_Fault"},
    {28, "DCIOver_M1_Fault"},
    {29, "Parallel CANBus fault"},
    {30, "AC_MainContactor_Fault"},
    {31, "AC_SlaveContactor_Fault"},
    {32, "DCIOver_M2_Fault"},
    {33, "AC_OverCurr_Fault"},
    {34, "AC_Overload_Fault"},
    {35, "No AC grid (No Utility)"},
    {41, "Parallel system stop fault"},
    {42, "AC line low voltage"},
    {45, "AC_UV_OverVolt_Fault"},
    {46, "Backup battery fault"},
    {47, "AC over frequency"},
    {48, "AC lower frequency"},
    {49, "Backup battery fault"},
    {50, "AC_V_GridCurr_DcHigh_Fault"},
    {51, "Battery_Temp_High_Fault"},
    {52, "DC_VoltHigh_Fault"},
    {53, "DC_VoltLow_Fault"},
    {54, "BAT2_VoltHigh_Fault"},
    {55, "BAT1_VoltHigh_Fault"},
    {56, "BAT1_VoltLow_Fault"},
    {57, "BAT2_VoltLow_Fault"},
    {58, "Battery_Comm_Lose"},
    {60, "GEN_FAULT"},
    {61, "INVERTER_Manual_OFF"},
    {62, "DRM detection fault"},
    {63, "ARC fault"},
    {64, "Heat sink high temperature failure"},
};

const char* describe(const CodeInfo* table, size_t n, uint8_t code, const char* fallback) {
  for (size_t i = 0; i < n; i++) {
    if (table[i].code == code) return table[i].text;
  }
  return fallback;
}

// Cetak warning/fault aktif, hanya saat isinya berubah
void logAlarms(Unit& u) {
  const uint16_t cur[6] = {reg(u, 553), reg(u, 554), reg(u, 555), reg(u, 556), reg(u, 557), reg(u, 558)};
  if (memcmp(cur, u.lastAlarm, sizeof(cur)) == 0) return;
  memcpy(u.lastAlarm, cur, sizeof(cur));

  Serial.println("[DEYE15K] alarm berubah:");
  bool any = false;
  for (uint8_t w = 0; w < 4; w++) {
    for (uint8_t b = 0; b < 16; b++) {
      if (cur[2 + w] & (1u << b)) {
        const uint8_t code = w * 16 + b + 1;
        Serial.printf("  F%02u - %s\n", (unsigned)code,
                      describe(FAULT_INFO, sizeof(FAULT_INFO) / sizeof(FAULT_INFO[0]), code,
                               "Reserved / undocumented fault bit"));
        any = true;
      }
    }
  }
  for (uint8_t w = 0; w < 2; w++) {
    for (uint8_t b = 0; b < 16; b++) {
      if (cur[w] & (1u << b)) {
        const uint8_t code = w * 16 + b + 1;
        Serial.printf(
            "  W%02u - %s\n", (unsigned)code,
            describe(WARN_INFO, sizeof(WARN_INFO) / sizeof(WARN_INFO[0]), code, "Reserved / undocumented warning bit"));
        any = true;
      }
    }
  }
  if (!any) Serial.println("  tidak ada alarm aktif");
}
#endif  // DEBUG

// ---------- Scheduler ----------
// Blok berikutnya (>= from) yang perlu dibaca; JOB_COUNT jika tidak ada.
uint8_t nextJob(const Unit& u, uint8_t from) {
  if (from >= JOB_COUNT) return JOB_COUNT;
  if (!u.online && from > 0) return JOB_COUNT;  // offline: cukup probe blok pertama
  return from;
}

// Cari (inverter, blok) berikutnya mulai dari g_cur/g_job. false = siklus selesai.
bool seek() {
  while (g_cur < INVERTER_COUNT) {
    const uint8_t j = nextJob(g_unit[g_cur], g_job);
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
  f[1] = DEYE15K_FUNC_CODE;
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
  if (rx[0] != slave || rx[1] != DEYE15K_FUNC_CODE) return false;  // termasuk respon exception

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

  if (ok) {
    u.failCount = 0;
    if (!u.online) {
      u.online = true;
      Serial.printf("[DEYE15K] inverter %u online\n", (unsigned)g_cur);
    }
#ifdef DEBUG
    if (g_job == J_ALARM) logAlarms(u);
#endif
  } else {
    if (u.failCount < 255) u.failCount++;
    Serial.printf("[DEYE15K] inverter %u gagal baca reg %u (%u)\n", (unsigned)g_cur, (unsigned)JOBS[g_job].addr,
                  (unsigned)u.failCount);

    if (u.online && u.failCount >= DEYE15K_OFFLINE_FAILS) {
      u.online = false;
      memset(u.reg, 0, sizeof(u.reg));  // buang data lama
      Serial.printf("[DEYE15K] inverter %u offline\n", (unsigned)g_cur);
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

    if (rs485Inverter.readFrame(g_rx, len, DEYE15K_FRAME_GAP_MS)) {
      const bool ok = parseResponse(g_rx, len, slaveOf(g_cur), JOBS[g_job], g_unit[g_cur].reg[g_job]);
      finishJob(ok);
    } else if (now - g_sentMs >= DEYE15K_TIMEOUT_MS) {
      finishJob(false);
    }
    return;
  }

  // ---- Idle: kirim request berikutnya ----
  if (now - g_idleSinceMs < DEYE15K_REQ_GAP_MS) return;

  if (!g_running) {
    if (g_started && (now - g_cycleStartMs) < DEYE15K_POLL_INTERVAL_MS) return;
    g_running = true;
    g_started = true;
    g_cycleStartMs = now;
    g_cur = 0;
    g_job = 0;
  }

  if (!seek()) {  // semua inverter selesai -> tunggu siklus berikutnya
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
    if (u.failCount >= DEYE15K_OFFLINE_FAILS) addError(out, "COMM_TIMEOUT");
    return true;
  }

  // ---------- Timestamp dari RTC inverter (reg 62-64) ----------
  char ts[INVERTER_TS_LEN];
  ts[0] = '\0';
  {
    const uint16_t r62 = reg(u, 62), r63 = reg(u, 63), r64 = reg(u, 64);
    const unsigned year = ((r62 >> 8) & 0xFF) + 2000;
    const unsigned month = r62 & 0xFF;
    const unsigned day = (r63 >> 8) & 0xFF;
    const unsigned hour = r63 & 0xFF;
    const unsigned minute = (r64 >> 8) & 0xFF;
    const unsigned second = r64 & 0xFF;

    if (month >= 1 && month <= 12 && day >= 1 && day <= 31 && hour < 24 && minute < 60 && second < 60) {
      snprintf(ts, sizeof(ts), "%04u-%02u-%02uT%02u:%02u:%02uZ", year, month, day, hour, minute, second);
    }
  }

  // ---------- Error code: fault (555-558) lalu warning (553-554) ----------
  out.errorcode_count = 0;
  for (uint8_t w = 0; w < 4; w++) {
    const uint16_t word = reg(u, 555 + w);
    for (uint8_t b = 0; b < 16; b++) {
      if (word & (1u << b)) addCode(out, 'F', w * 16 + b + 1);
    }
  }
  for (uint8_t w = 0; w < 2; w++) {
    const uint16_t word = reg(u, 553 + w);
    for (uint8_t b = 0; b < 16; b++) {
      if (word & (1u << b)) addCode(out, 'W', w * 16 + b + 1);
    }
  }

  // ---------- Battery ----------
  out.battery.voltage = reg(u, 587) * 0.1f;
  out.battery.power = (float)(int16_t)reg(u, 590) * 10.0f;
  out.battery.energy_charge = reg(u, 514) * 0.1f;     // hari ini
  out.battery.energy_discharge = reg(u, 515) * 0.1f;  // hari ini
  setStr(out.battery.timestamp, ts);

  // ---------- Generator ----------
  out.generator.energy = reg(u, 536) * 0.1f;  // hari ini
  setStr(out.generator.timestamp, ts);

  // ---------- Grid (3 fasa) ----------
  for (uint8_t i = 0; i < 3; i++) {
    out.grid.voltage[i] = reg(u, 598 + i) * 0.1f;
    out.grid.current[i] = reg(u, 610 + i) * 0.01f;
    out.grid.power_each[i] = (float)s32(reg(u, 622 + i), reg(u, 687 + i));
  }
  out.grid.power = (float)s32(reg(u, 625), reg(u, 690));
  out.grid.freq = reg(u, 609) * 0.01f;
  out.grid.energy = reg(u, 520) * 0.1f;  // beli hari ini
  out.grid.energy_total = u32(reg(u, 522), reg(u, 523)) * 0.1f;
  setStr(out.grid.timestamp, ts);

  // ---------- Load (3 fasa) ----------
  for (uint8_t i = 0; i < 3; i++) {
    out.load.voltage[i] = reg(u, 644 + i) * 0.1f;
    out.load.current[i] = reg(u, 647 + i) * 0.01f;
    out.load.power_each[i] = (float)s32(reg(u, 650 + i), reg(u, 656 + i));
  }
  out.load.power = (float)s32(reg(u, 653), reg(u, 659));
  out.load.freq = reg(u, 655) * 0.01f;
  out.load.energy = reg(u, 526) * 0.1f;  // hari ini
  out.load.energy_total = u32(reg(u, 527), reg(u, 528)) * 0.1f;
  setStr(out.load.timestamp, ts);

  // ---------- Solar (PV1-PV4 -> indeks 0..3) ----------
  float pvTotal = 0.0f;
  for (uint8_t i = 0; i < 4; i++) {
    const float p = reg(u, 672 + i) * 10.0f;
    out.solar.power_each[i] = p;
    pvTotal += p;
    out.solar.voltage[i] = reg(u, 676 + i * 2) * 0.1f;
    out.solar.current[i] = reg(u, 677 + i * 2) * 0.1f;
  }
  out.solar.power = pvTotal;
  out.solar.energy = reg(u, 529) * 0.1f;  // hari ini
  out.solar.energy_total = u32(reg(u, 534), reg(u, 535)) * 0.1f;
  setStr(out.solar.timestamp, ts);

  // operation_mode & setting (TOU): register-nya tidak ada di contoh -> dibiarkan default

  return true;
}

}  // namespace InverterDriver

#endif  // INVERTER_MODEL_DEYE_15K