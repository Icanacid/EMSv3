#ifndef INVERTERDEYE15KW_H
#define INVERTERDEYE15KW_H

// ======================================================
//  Driver inverter Deye 15kW 3 fasa (Modbus RTU via RS485)
//
//  Dipilih lewat config.h:  #define INVERTER_MODEL_DEYE_15K
//
//  Antarmuka driver (sama untuk semua merk, dipanggil InverterManager):
//    void begin();
//    void update();                                  // non-blocking, panggil sesering mungkin
//    bool getData(uint8_t index, InverterData& out);
//
//  Inverter index n dibaca dengan slave ID = DEYE15K_SLAVE_ID_BASE + n
//  (untuk satu inverter: INVERTER_COUNT 1 -> slave ID 1).
// ======================================================

#include <Arduino.h>

#include "config.h"
#include "inverterManager.h"  // InverterData, INVERTER_COUNT, INVERTER_MAX_ERRORS

#if defined(INVERTER_MODEL_DEYE15KW)

// ---- Parameter yang bisa di-override dari config.h (definisikan sebelum include ini) ----
#ifndef DEYE15K_SLAVE_ID_BASE
#define DEYE15K_SLAVE_ID_BASE 1  // slave ID inverter index 0
#endif

#ifndef DEYE15K_FUNC_CODE
#define DEYE15K_FUNC_CODE 0x03  // 0x03 = read holding registers
#endif

#ifndef DEYE15K_POLL_INTERVAL_MS
#define DEYE15K_POLL_INTERVAL_MS 1000  // jarak antar siklus baca semua blok
#endif

#ifndef DEYE15K_REQ_GAP_MS
#define DEYE15K_REQ_GAP_MS 50  // jeda antar request di bus
#endif

#ifndef DEYE15K_TIMEOUT_MS
#define DEYE15K_TIMEOUT_MS 500  // batas tunggu respon satu request
#endif

#ifndef DEYE15K_FRAME_GAP_MS
#define DEYE15K_FRAME_GAP_MS 10  // jeda sunyi penanda akhir frame
#endif

#ifndef DEYE15K_OFFLINE_FAILS
#define DEYE15K_OFFLINE_FAILS 3  // gagal berturut-turut sebelum inverter dianggap offline
#endif

namespace InverterDriver {

void begin();
void update();
bool getData(uint8_t index, InverterData& out);

}  // namespace InverterDriver

#endif  // INVERTER_MODEL_DEYE_15K

#endif  // INVERTER_DEYE15K_H
