#ifndef INVERTERDEYE5KW_H
#define INVERTERDEYE5KW_H

// ======================================================
//  Driver inverter Deye 5kW (Modbus RTU via RS485)
//
//  Dipilih lewat config.h:  #define INVERTER_MODEL_DEYE_5K
//
//  Antarmuka driver (sama untuk semua merk, dipanggil InverterManager):
//    void begin();
//    void update();                                  // non-blocking, panggil sesering mungkin
//    bool getData(uint8_t index, InverterData& out);
//
//  Inverter index n dibaca dengan slave ID = DEYE5K_SLAVE_ID_BASE + n
//  (untuk satu inverter: INVERTER_COUNT 1 -> slave ID 1).
//
//  Driver ini hanya MEMBACA (data realtime + setting TOU). Penulisan setting
//  ke inverter belum ada.
// ======================================================

#include <Arduino.h>

#include "config.h"
#include "inverterManager.h"  // InverterData, INVERTER_COUNT, INVERTER_MAX_ERRORS

#if defined(INVERTER_MODEL_DEYE5KW)

// ---- Parameter yang bisa di-override dari config.h (definisikan sebelum include ini) ----
#ifndef DEYE5K_SLAVE_ID_BASE
#define DEYE5K_SLAVE_ID_BASE 1  // slave ID inverter index 0
#endif

#ifndef DEYE5K_FUNC_CODE
#define DEYE5K_FUNC_CODE 0x03  // 0x03 = read holding registers
#endif

#ifndef DEYE5K_POLL_INTERVAL_MS
#define DEYE5K_POLL_INTERVAL_MS 1000  // jarak antar siklus baca semua blok
#endif

#ifndef DEYE5K_REQ_GAP_MS
#define DEYE5K_REQ_GAP_MS 50  // jeda antar request di bus
#endif

#ifndef DEYE5K_TIMEOUT_MS
#define DEYE5K_TIMEOUT_MS 500  // batas tunggu respon satu request
#endif

#ifndef DEYE5K_FRAME_GAP_MS
#define DEYE5K_FRAME_GAP_MS 10  // jeda sunyi penanda akhir frame
#endif

#ifndef DEYE5K_SETTING_INTERVAL_MS
#define DEYE5K_SETTING_INTERVAL_MS 30000  // setting TOU (reg 248-279) dibaca lebih jarang
#endif

#ifndef DEYE5K_OFFLINE_FAILS
#define DEYE5K_OFFLINE_FAILS 3  // gagal berturut-turut sebelum inverter dianggap offline
#endif

namespace InverterDriver {

void begin();
void update();
bool getData(uint8_t index, InverterData& out);

}  // namespace InverterDriver

#endif  // INVERTER_MODEL_DEYE_5K

#endif  // INVERTER_DEYE5K_H