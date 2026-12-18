#ifndef INVERTER_ZAMDON_H
#define INVERTER_ZAMDON_H

// ======================================================
//  Driver inverter HFP Zamdon 3.6kW (Modbus RTU, spesifikasi V1.23)
//
//  Dipilih lewat config.h:  #define INVERTER_MODEL_ZAMDON
//
//  Antarmuka driver (sama untuk semua merk, dipanggil InverterManager):
//    void begin();
//    void update();                                  // non-blocking, panggil sesering mungkin
//    bool getData(uint8_t index, InverterData& out);
//
//  Banyak inverter berbagi satu bus RS485. Inverter ke-n (index n, mulai 0)
//  dibaca dengan slave ID = ZAMDON_SLAVE_ID_BASE + n, jadi "Device ID"
//  (register 0x0060 byte rendah) tiap inverter harus diset 1, 2, 3, ...
// ======================================================

#include <Arduino.h>

#include "config.h"
#include "inverterManager.h"  // InverterData, INVERTER_COUNT, INVERTER_MAX_ERRORS

#if defined(INVERTER_MODEL_ZAMDON)

// ---- Parameter yang bisa di-override dari config.h (definisikan sebelum include ini) ----
#ifndef ZAMDON_SLAVE_ID_BASE
#define ZAMDON_SLAVE_ID_BASE 1  // slave ID inverter index 0
#endif

#ifndef ZAMDON_POLL_INTERVAL_MS
#define ZAMDON_POLL_INTERVAL_MS 1000  // jarak antar siklus baca semua inverter
#endif

#ifndef ZAMDON_REQ_GAP_MS
#define ZAMDON_REQ_GAP_MS 50  // jeda antar request di bus
#endif

#ifndef ZAMDON_TIMEOUT_MS
#define ZAMDON_TIMEOUT_MS 500  // batas tunggu respon satu request
#endif

#ifndef ZAMDON_FRAME_GAP_MS
#define ZAMDON_FRAME_GAP_MS 10  // jeda sunyi penanda akhir frame (>3.5 char @9600)
#endif

#ifndef ZAMDON_SLOW_INTERVAL_MS
#define ZAMDON_SLOW_INTERVAL_MS 60000  // register setting (frekuensi output) dibaca lebih jarang
#endif

#ifndef ZAMDON_OFFLINE_FAILS
#define ZAMDON_OFFLINE_FAILS 3  // gagal berturut-turut sebelum inverter dianggap offline
#endif

namespace InverterDriver {

void begin();
void update();
bool getData(uint8_t index, InverterData& out);

}  // namespace InverterDriver

#endif  // INVERTER_MODEL_ZAMDON

#endif  // INVERTER_ZAMDON_H