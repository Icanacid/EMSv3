#include "inverterDeye5kw.h"

#if defined(INVERTER_MODEL_DEYE5KW)

#include <string.h>

#include "rs485.h"

extern RS485 rs485Inverter;

namespace {

// ======================================================
//  Blok baca (alamat awal & jumlah register diambil dari contoh InverterDeye5kW:
//  byte count 0x06/0x4C/0x30/0x4E/0x08/0x40 = 3/38/24/39/4/32 register)
//  Blok pertama sengaja yang terkecil: dipakai untuk probe saat inverter offline.
// ======================================================
struct Job {
  uint16_t addr;
  uint8_t count;
  bool slow;  // true -> dibaca jarang (DEYE5K_SETTING_INTERVAL_MS)
};

const Job JOBS[] = {
    {22, 3, false},    // RTC inverter (tahun/bulan, hari/jam, menit/detik)
    {60, 38, false},   // energi harian & total, frekuensi grid
    {101, 24, false},  // warning (101-102), fault (103-106), energi PV, PV1-PV4 V/A
    {150, 39, false},  // tegangan/arus/daya grid & load, baterai, daya PV1-PV3
    {189, 4, false},   // daya PV4, daya/arus baterai, frekuensi load
    {248, 32, true},   // setting TOU (enable+hari, jam, daya, SOC, grid charge)
};
constexpr uint8_t JOB_COUNT = sizeof(JOBS) / sizeof(JOBS[0]);
constexpr uint8_t MAX_JOB_REGS = 39;  // >= count terbesar di JOBS[]
constexpr uint8_t J_ALARM = 2;        // indeks blok yang berisi warning/fault

// ======================================================
//  State per inverter & scheduler
// ======================================================
struct Unit {
  uint16_t reg[JOB_COUNT][MAX_JOB_REGS];
  bool online;
  uint8_t failCount;  // gagal berturut-turut
  bool slowDone;
  uint32_t lastSlowMs;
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

inline uint8_t slaveOf(uint8_t index) { return (uint8_t)(DEYE5K_SLAVE_ID_BASE + index); }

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

// Waktu setting inverter: HHMM desimal (mis. 1830 = 18:30) -> "HH:mm"
template <size_t N>
void setClock(char (&dst)[N], uint16_t raw) {
  unsigned hour = raw / 100;
  unsigned minute = raw % 100;
  if (hour > 23 || minute > 59) {
    hour = 0;
    minute = 0;
  }
  snprintf(dst, N, "%02u:%02u", hour, minute);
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
  const uint16_t cur[6] = {reg(u, 101), reg(u, 102), reg(u, 103), reg(u, 104), reg(u, 105), reg(u, 106)};
  if (memcmp(cur, u.lastAlarm, sizeof(cur)) == 0) return;
  memcpy(u.lastAlarm, cur, sizeof(cur));

  Serial.println("[DEYE5K] alarm berubah:");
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
uint8_t nextJob(const Unit& u, uint8_t from, uint32_t now) {
  for (uint8_t j = from; j < JOB_COUNT; j++) {
    if (!u.online && j > 0) break;  // offline: cukup probe blok pertama
    if (JOBS[j].slow && u.slowDone && (now - u.lastSlowMs) < DEYE5K_SETTING_INTERVAL_MS) continue;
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
  f[1] = DEYE5K_FUNC_CODE;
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
  if (rx[0] != slave || rx[1] != DEYE5K_FUNC_CODE) return false;  // termasuk respon exception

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
#ifdef DEBUG
      Serial.printf("[DEYE5K] inverter %u online\n", (unsigned)g_cur);
#endif
    }
    if (job.slow) {
      u.slowDone = true;
      u.lastSlowMs = millis();
    }
#ifdef DEBUG
    if (g_job == J_ALARM) logAlarms(u);
#endif
  } else {
    if (u.failCount < 255) u.failCount++;
#ifdef DEBUG
    Serial.printf("[DEYE5K] inverter %u gagal baca reg %u (%u)\n", (unsigned)g_cur, (unsigned)job.addr,
                  (unsigned)u.failCount);
#endif
    if (u.online && u.failCount >= DEYE5K_OFFLINE_FAILS) {
      u.online = false;
      u.slowDone = false;
      memset(u.reg, 0, sizeof(u.reg));  // buang data lama
#ifdef DEBUG
      Serial.printf("[DEYE5K] inverter %u offline\n", (unsigned)g_cur);
#endif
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

    if (rs485Inverter.readFrame(g_rx, len, DEYE5K_FRAME_GAP_MS)) {
      const bool ok = parseResponse(g_rx, len, slaveOf(g_cur), JOBS[g_job], g_unit[g_cur].reg[g_job]);
      finishJob(ok);
    } else if (now - g_sentMs >= DEYE5K_TIMEOUT_MS) {
      finishJob(false);
    }
    return;
  }

  // ---- Idle: kirim request berikutnya ----
  if (now - g_idleSinceMs < DEYE5K_REQ_GAP_MS) return;

  if (!g_running) {
    if (g_started && (now - g_cycleStartMs) < DEYE5K_POLL_INTERVAL_MS) return;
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
    if (u.failCount >= DEYE5K_OFFLINE_FAILS) addError(out, "COMM_TIMEOUT");
    return true;
  }

  // ---------- Timestamp dari RTC inverter (reg 22-24) ----------
  char ts[INVERTER_TS_LEN];
  ts[0] = '\0';
  {
    const uint16_t r22 = reg(u, 22), r23 = reg(u, 23), r24 = reg(u, 24);
    const unsigned year = ((r22 >> 8) & 0xFF) + 2000;
    const unsigned month = r22 & 0xFF;
    const unsigned day = (r23 >> 8) & 0xFF;
    const unsigned hour = r23 & 0xFF;
    const unsigned minute = (r24 >> 8) & 0xFF;
    const unsigned second = r24 & 0xFF;

    if (month >= 1 && month <= 12 && day >= 1 && day <= 31 && hour < 24 && minute < 60 && second < 60) {
      snprintf(ts, sizeof(ts), "%04u-%02u-%02uT%02u:%02u:%02uZ", year, month, day, hour, minute, second);
    }
  }

  // ---------- Error code: fault (103-106) lalu warning (101-102) ----------
  out.errorcode_count = 0;
  for (uint8_t w = 0; w < 4; w++) {
    const uint16_t word = reg(u, 103 + w);
    for (uint8_t b = 0; b < 16; b++) {
      if (word & (1u << b)) addCode(out, 'F', w * 16 + b + 1);
    }
  }
  for (uint8_t w = 0; w < 2; w++) {
    const uint16_t word = reg(u, 101 + w);
    for (uint8_t b = 0; b < 16; b++) {
      if (word & (1u << b)) addCode(out, 'W', w * 16 + b + 1);
    }
  }

  // ---------- Battery ----------
  out.battery.voltage = reg(u, 183) * 0.01f;
  out.battery.power = (float)(int16_t)reg(u, 190) * 10.0f;
  out.battery.energy_charge = reg(u, 70) * 0.1f;     // hari ini
  out.battery.energy_discharge = reg(u, 71) * 0.1f;  // hari ini
  setStr(out.battery.timestamp, ts);

  // ---------- Generator ----------
  out.generator.energy = reg(u, 62) * 0.1f;  // hari ini
  setStr(out.generator.timestamp, ts);

  // ---------- Grid (L1, L2 -> indeks 0 dan 1) ----------
  out.grid.voltage[0] = reg(u, 150) * 0.1f;
  out.grid.voltage[1] = reg(u, 151) * 0.1f;
  out.grid.current[0] = reg(u, 160) * 0.01f;
  out.grid.current[1] = reg(u, 161) * 0.01f;
  out.grid.power_each[0] = (float)(int16_t)reg(u, 167);
  out.grid.power_each[1] = (float)(int16_t)reg(u, 168);
  out.grid.power = (float)(int16_t)reg(u, 169);
  out.grid.freq = reg(u, 79) * 0.01f;
  out.grid.energy = reg(u, 76) * 0.1f;  // beli hari ini
  out.grid.energy_total = u32(reg(u, 78), reg(u, 80)) * 0.1f;
  setStr(out.grid.timestamp, ts);

  // ---------- Load (L1, L2 -> indeks 0 dan 1) ----------
  out.load.voltage[0] = reg(u, 157) * 0.1f;
  out.load.voltage[1] = reg(u, 158) * 0.1f;
  out.load.current[0] = reg(u, 179) * 0.01f;
  out.load.current[1] = reg(u, 180) * 0.01f;
  out.load.power_each[0] = (float)reg(u, 176);
  out.load.power_each[1] = (float)reg(u, 177);
  out.load.power = (float)reg(u, 178);
  out.load.freq = reg(u, 192) * 0.01f;
  out.load.energy = reg(u, 84) * 0.1f;  // hari ini
  out.load.energy_total = u32(reg(u, 85), reg(u, 86)) * 0.1f;
  setStr(out.load.timestamp, ts);

  // ---------- Solar (PV1-PV4 -> indeks 0..3) ----------
  const uint16_t pvPowerReg[4] = {186, 187, 188, 189};
  float pvTotal = 0.0f;
  for (uint8_t i = 0; i < 4; i++) {
    const float p = (float)reg(u, pvPowerReg[i]);
    out.solar.power_each[i] = p;
    pvTotal += p;
    out.solar.voltage[i] = reg(u, 109 + i * 2) * 0.1f;
    out.solar.current[i] = reg(u, 110 + i * 2) * 0.1f;
  }
  out.solar.power = pvTotal;
  out.solar.energy = reg(u, 108) * 0.1f;  // hari ini
  out.solar.energy_total = u32(reg(u, 96), reg(u, 97)) * 0.1f;
  setStr(out.solar.timestamp, ts);

  // ---------- Setting TOU (reg 248-279) ----------
  // 248: bit0 = TOU enable, bit1..7 = Senin..Minggu
  // 250-255: jam mulai per slot (HHMM), akhir slot = jam mulai slot berikutnya (slot terakhir -> slot 1)
  // 256-261: daya (W), 268-273: SOC (%), 274-279: grid charge (0/1)
  const uint16_t tou = reg(u, 248);
  out.setting.tou_enable = (tou & 0x0001) != 0;
  for (uint8_t d = 0; d < 7; d++) {
    out.setting.days[d] = (tou & (1u << (d + 1))) != 0;
  }
  for (uint8_t i = 0; i < 6 && i < TOU_SLOT_COUNT; i++) {
    setClock(out.setting.slots[i].start, reg(u, 250 + i));
    setClock(out.setting.slots[i].end, reg(u, 250 + (i + 1) % 6));
    out.setting.slots[i].power = (float)reg(u, 256 + i);
    const uint16_t soc = reg(u, 268 + i);
    out.setting.slots[i].soc = (soc > 100) ? 100 : (uint8_t)soc;
    out.setting.slots[i].grid_charge = reg(u, 274 + i) != 0;
  }

  // operation_mode: register-nya tidak ada di contoh -> dibiarkan default

  return true;
}

}  // namespace InverterDriver

#endif  // INVERTER_MODEL_DEYE_5K