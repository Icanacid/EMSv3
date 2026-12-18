#ifndef INVERTERMANAGER_H
#define INVERTERMANAGER_H

#include <Arduino.h>

#include "config.h"

// ======================================================
//  Atur di config.h (nilai di bawah hanya default):
//    #define INVERTER_MODEL_DEYE_5K     // pilih satu model
//    #define INVERTER_COUNT 4
// ======================================================
#ifndef INVERTER_COUNT
#define INVERTER_COUNT 4
#endif

#define INVERTER_ID_PREFIX "INV"
#define INVERTER_ID_LEN 48  // cukup untuk INVERTER_ID ("elbi-inv-" DEVICE_ID) + "-NN"
#define INVERTER_MAX_ERRORS 16
#define INVERTER_ERROR_LEN 24
#define INVERTER_TS_LEN 26
#define TOU_SLOT_COUNT 6

// ======================================================
//  STRUCT DATA (format umum sesuai spesifikasi CBOR)
// ======================================================
struct InverterBattery {
  float power;
  float energy_charge;
  float energy_discharge;
  float voltage;
  char timestamp[INVERTER_TS_LEN];
};

struct InverterGenerator {
  float power;
  float energy;
  float voltage;
  char timestamp[INVERTER_TS_LEN];
};

struct InverterGrid {
  float power;
  float power_each[3];
  float energy;
  float energy_total;
  float voltage[3];
  float current[3];
  float freq;
  char timestamp[INVERTER_TS_LEN];
};

struct InverterLoad {
  float power;
  float power_each[3];
  float energy;
  float energy_total;
  float voltage[3];
  float current[3];
  float freq;
  char timestamp[INVERTER_TS_LEN];
};

struct InverterSolar {
  float power;
  float power_each[6];
  float energy;
  float energy_total;
  float voltage[6];
  float current[6];
  char timestamp[INVERTER_TS_LEN];
};

struct TouSlot {
  char start[6] = "00:00";  // HH:mm
  char end[6] = "00:00";    // HH:mm
  float power = 0.0f;       // Watt
  uint8_t soc = 0;          // 0-100 %
  bool grid_charge = false;
};

struct TouSetting {
  bool tou_enable = false;
  bool days[7] = {false, false, false, false, false, false, false};  // 0=monday ... 6=sunday
  TouSlot slots[TOU_SLOT_COUNT];
};

struct InverterData {
  char inverter_id[INVERTER_ID_LEN];
  char operation_mode[16];  // "load_first" || "battery_first"

  uint16_t errorcode_count;
  char error_code[INVERTER_MAX_ERRORS][INVERTER_ERROR_LEN];

  InverterBattery battery;
  InverterGenerator generator;
  InverterGrid grid;
  InverterLoad load;
  InverterSolar solar;

  TouSetting setting;
};

// ======================================================
//  MANAGER
// ======================================================
class InverterManager {
 public:
  void begin();   // di setup()
  void update();  // di loop(), non-blocking

  uint8_t count() const { return INVERTER_COUNT; }

  // Ambil data inverter ke-index (0..INVERTER_COUNT-1) untuk CborManager.
  // false kalau index salah atau inverter belum punya data.
  bool getData(uint8_t index, InverterData& out);
};

extern InverterManager inverterManager;

#endif  // INVERTER_MANAGER_H