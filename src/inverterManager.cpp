#include "inverterManager.h"

#include "credentials.h"  // INVERTER_ID

// ======================================================
//  PEMILIHAN DRIVER (merk/tipe) LEWAT config.h
//
//  Semua driver memakai namespace yang sama: InverterDriver, berisi:
//    void begin();
//    void update();
//    bool getData(uint8_t index, InverterData& out);
//
//  Hanya satu driver yang boleh ter-include (dipilih di config.h).
//  Menambah merk baru: tambahkan satu blok #elif di bawah.
// ======================================================
#if defined(INVERTER_MODEL_DEYE5KW)
#include "inverterDeye5kw.h"

#elif defined(INVERTER_MODEL_DEYE15KW)
#include "inverterDeye15kw.h"

#elif defined(INVERTER_MODEL_ZAMDON)
#include "inverterZamdon.h"

#elif defined(INVERTER_MODEL_LUXPOWER)
#include "inverterLuxpower.h"

#else
#error "Pilih model inverter di config.h, mis. #define INVERTER_MODEL_DEYE_5K"
#endif

InverterManager inverterManager;

void InverterManager::begin() {
  InverterDriver::begin();
  Serial.printf("[INVERTER] Initialized, %u inverter\n", (unsigned)INVERTER_COUNT);
}

void InverterManager::update() { InverterDriver::update(); }

bool InverterManager::getData(uint8_t index, InverterData& out) {
  if (index >= INVERTER_COUNT) {
    return false;
  }

  out = InverterData{};

  if (!InverterDriver::getData(index, out)) {
    return false;
  }

  // ID dibuat oleh manager supaya seragam di semua merk, diambil dari INVERTER_ID (credentials.h).
  // Satu inverter -> persis INVERTER_ID; lebih dari satu -> ditambah nomor urut agar tidak kembar.
#if INVERTER_COUNT > 1
  snprintf(out.inverter_id, sizeof(out.inverter_id), "%s-%02u", INVERTER_ID, (unsigned)(index + 1));
#else
  snprintf(out.inverter_id, sizeof(out.inverter_id), "%s", INVERTER_ID);
#endif

  return true;
}