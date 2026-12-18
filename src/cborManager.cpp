#include "cborManager.h"

static const char* const DAY_NAMES[7] = {"monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday"};

size_t CborManager::buildCombinedCbor(uint8_t* buffer, size_t bufferSize) {
  CborEncoder root, rootMap;
  CborEncoder inverterArray, inverterMap, sectionMap, arr;
  CborEncoder errorArray;
  CborEncoder settingMap, daysMap, slotsArray, slotMap;
  CborEncoder bmsMap, bmsArray, arrayEncoder;
  CborEncoder hvacMap;

  cbor_encoder_init(&root, buffer, bufferSize, 0);

  // Root: device_id, status, inverter, bms, container
  cbor_encoder_create_map(&root, &rootMap, 5);

  // ================== DEVICE ==================
  cbor_encode_text_stringz(&rootMap, "device_id");
  cbor_encode_text_stringz(&rootMap, SERVER_CLIENT_ID);

  cbor_encode_text_stringz(&rootMap, "status");
  cbor_encode_uint(&rootMap, status);  // 0x00 || 0xFF

  // ================== INVERTER ==================
  // Selalu kirim INVERTER_COUNT elemen (urutan tetap).
  // Inverter yang belum punya data dikirim dengan nilai default/nol.
  cbor_encode_text_stringz(&rootMap, "inverter");
  cbor_encoder_create_array(&rootMap, &inverterArray, INVERTER_COUNT);

  for (uint8_t n = 0; n < INVERTER_COUNT; n++) {
    InverterData inv;
    inverterManager.getData(n, inv);  // false -> inv tetap berisi id + nilai default

    // Inverter memiliki 9 key:
    // inverter_id, operation_mode, error_code, battery, generator,
    // grid, load, solar, setting
    cbor_encoder_create_map(&inverterArray, &inverterMap, 9);

    cbor_encode_text_stringz(&inverterMap, "inverter_id");
    cbor_encode_text_stringz(&inverterMap, inv.inverter_id);

    cbor_encode_text_stringz(&inverterMap, "operation_mode");
    cbor_encode_text_stringz(&inverterMap, inv.operation_mode);  // "load_first" || "battery_first"

    // Error code berupa array string
    cbor_encode_text_stringz(&inverterMap, "error_code");

    uint16_t totalErrorCount = inv.errorcode_count;
    if (totalErrorCount > INVERTER_MAX_ERRORS) {
      totalErrorCount = INVERTER_MAX_ERRORS;
    }

    cbor_encoder_create_array(&inverterMap, &errorArray, totalErrorCount);
    for (uint16_t i = 0; i < totalErrorCount; i++) {
      cbor_encode_text_stringz(&errorArray, inv.error_code[i]);
    }
    cbor_encoder_close_container(&inverterMap, &errorArray);

    // ---------- BATTERY ----------
    cbor_encode_text_stringz(&inverterMap, "battery");
    cbor_encoder_create_map(&inverterMap, &sectionMap, 5);

    cbor_encode_text_stringz(&sectionMap, "power");
    cbor_encode_float(&sectionMap, inv.battery.power);

    cbor_encode_text_stringz(&sectionMap, "energy_charge");
    cbor_encode_float(&sectionMap, inv.battery.energy_charge);

    cbor_encode_text_stringz(&sectionMap, "energy_discharge");
    cbor_encode_float(&sectionMap, inv.battery.energy_discharge);

    cbor_encode_text_stringz(&sectionMap, "voltage");
    cbor_encode_float(&sectionMap, inv.battery.voltage);

    cbor_encode_text_stringz(&sectionMap, "timestamp");
    cbor_encode_text_stringz(&sectionMap, inv.battery.timestamp);

    cbor_encoder_close_container(&inverterMap, &sectionMap);

    // ---------- GENERATOR ----------
    cbor_encode_text_stringz(&inverterMap, "generator");
    cbor_encoder_create_map(&inverterMap, &sectionMap, 4);

    cbor_encode_text_stringz(&sectionMap, "power");
    cbor_encode_float(&sectionMap, inv.generator.power);

    cbor_encode_text_stringz(&sectionMap, "energy");
    cbor_encode_float(&sectionMap, inv.generator.energy);

    cbor_encode_text_stringz(&sectionMap, "voltage");
    cbor_encode_float(&sectionMap, inv.generator.voltage);

    cbor_encode_text_stringz(&sectionMap, "timestamp");
    cbor_encode_text_stringz(&sectionMap, inv.generator.timestamp);

    cbor_encoder_close_container(&inverterMap, &sectionMap);

    // ---------- GRID ----------
    cbor_encode_text_stringz(&inverterMap, "grid");
    cbor_encoder_create_map(&inverterMap, &sectionMap, 8);

    cbor_encode_text_stringz(&sectionMap, "power");
    cbor_encode_float(&sectionMap, inv.grid.power);

    cbor_encode_text_stringz(&sectionMap, "power_each");
    cbor_encoder_create_array(&sectionMap, &arr, 3);
    for (int i = 0; i < 3; i++) {
      cbor_encode_float(&arr, inv.grid.power_each[i]);
    }
    cbor_encoder_close_container(&sectionMap, &arr);

    cbor_encode_text_stringz(&sectionMap, "energy");
    cbor_encode_float(&sectionMap, inv.grid.energy);

    cbor_encode_text_stringz(&sectionMap, "energy_total");
    cbor_encode_float(&sectionMap, inv.grid.energy_total);

    cbor_encode_text_stringz(&sectionMap, "voltage");
    cbor_encoder_create_array(&sectionMap, &arr, 3);
    for (int i = 0; i < 3; i++) {
      cbor_encode_float(&arr, inv.grid.voltage[i]);
    }
    cbor_encoder_close_container(&sectionMap, &arr);

    cbor_encode_text_stringz(&sectionMap, "current");
    cbor_encoder_create_array(&sectionMap, &arr, 3);
    for (int i = 0; i < 3; i++) {
      cbor_encode_float(&arr, inv.grid.current[i]);
    }
    cbor_encoder_close_container(&sectionMap, &arr);

    cbor_encode_text_stringz(&sectionMap, "freq");
    cbor_encode_float(&sectionMap, inv.grid.freq);

    cbor_encode_text_stringz(&sectionMap, "timestamp");
    cbor_encode_text_stringz(&sectionMap, inv.grid.timestamp);

    cbor_encoder_close_container(&inverterMap, &sectionMap);

    // ---------- LOAD ----------
    cbor_encode_text_stringz(&inverterMap, "load");
    cbor_encoder_create_map(&inverterMap, &sectionMap, 8);

    cbor_encode_text_stringz(&sectionMap, "power");
    cbor_encode_float(&sectionMap, inv.load.power);

    cbor_encode_text_stringz(&sectionMap, "power_each");
    cbor_encoder_create_array(&sectionMap, &arr, 3);
    for (int i = 0; i < 3; i++) {
      cbor_encode_float(&arr, inv.load.power_each[i]);
    }
    cbor_encoder_close_container(&sectionMap, &arr);

    cbor_encode_text_stringz(&sectionMap, "energy");
    cbor_encode_float(&sectionMap, inv.load.energy);

    cbor_encode_text_stringz(&sectionMap, "energy_total");
    cbor_encode_float(&sectionMap, inv.load.energy_total);

    cbor_encode_text_stringz(&sectionMap, "voltage");
    cbor_encoder_create_array(&sectionMap, &arr, 3);
    for (int i = 0; i < 3; i++) {
      cbor_encode_float(&arr, inv.load.voltage[i]);
    }
    cbor_encoder_close_container(&sectionMap, &arr);

    cbor_encode_text_stringz(&sectionMap, "current");
    cbor_encoder_create_array(&sectionMap, &arr, 3);
    for (int i = 0; i < 3; i++) {
      cbor_encode_float(&arr, inv.load.current[i]);
    }
    cbor_encoder_close_container(&sectionMap, &arr);

    cbor_encode_text_stringz(&sectionMap, "freq");
    cbor_encode_float(&sectionMap, inv.load.freq);

    cbor_encode_text_stringz(&sectionMap, "timestamp");
    cbor_encode_text_stringz(&sectionMap, inv.load.timestamp);

    cbor_encoder_close_container(&inverterMap, &sectionMap);

    // ---------- SOLAR ----------
    cbor_encode_text_stringz(&inverterMap, "solar");
    cbor_encoder_create_map(&inverterMap, &sectionMap, 7);

    cbor_encode_text_stringz(&sectionMap, "power");
    cbor_encode_float(&sectionMap, inv.solar.power);

    cbor_encode_text_stringz(&sectionMap, "power_each");
    cbor_encoder_create_array(&sectionMap, &arr, 6);
    for (int i = 0; i < 6; i++) {
      cbor_encode_float(&arr, inv.solar.power_each[i]);
    }
    cbor_encoder_close_container(&sectionMap, &arr);

    cbor_encode_text_stringz(&sectionMap, "energy");
    cbor_encode_float(&sectionMap, inv.solar.energy);

    cbor_encode_text_stringz(&sectionMap, "energy_total");
    cbor_encode_float(&sectionMap, inv.solar.energy_total);

    cbor_encode_text_stringz(&sectionMap, "voltage");
    cbor_encoder_create_array(&sectionMap, &arr, 6);
    for (int i = 0; i < 6; i++) {
      cbor_encode_float(&arr, inv.solar.voltage[i]);
    }
    cbor_encoder_close_container(&sectionMap, &arr);

    cbor_encode_text_stringz(&sectionMap, "current");
    cbor_encoder_create_array(&sectionMap, &arr, 6);
    for (int i = 0; i < 6; i++) {
      cbor_encode_float(&arr, inv.solar.current[i]);
    }
    cbor_encoder_close_container(&sectionMap, &arr);

    cbor_encode_text_stringz(&sectionMap, "timestamp");
    cbor_encode_text_stringz(&sectionMap, inv.solar.timestamp);

    cbor_encoder_close_container(&inverterMap, &sectionMap);

    // ---------- SETTING ----------
    cbor_encode_text_stringz(&inverterMap, "setting");
    cbor_encoder_create_map(&inverterMap, &settingMap, 3);

    cbor_encode_text_stringz(&settingMap, "tou_enable");
    cbor_encode_boolean(&settingMap, inv.setting.tou_enable);

    cbor_encode_text_stringz(&settingMap, "days");
    cbor_encoder_create_map(&settingMap, &daysMap, 7);
    for (int i = 0; i < 7; i++) {
      cbor_encode_text_stringz(&daysMap, DAY_NAMES[i]);
      cbor_encode_boolean(&daysMap, inv.setting.days[i]);
    }
    cbor_encoder_close_container(&settingMap, &daysMap);

    cbor_encode_text_stringz(&settingMap, "slots");
    cbor_encoder_create_array(&settingMap, &slotsArray, TOU_SLOT_COUNT);
    for (int i = 0; i < TOU_SLOT_COUNT; i++) {
      cbor_encoder_create_map(&slotsArray, &slotMap, 5);

      cbor_encode_text_stringz(&slotMap, "start");
      cbor_encode_text_stringz(&slotMap, inv.setting.slots[i].start);

      cbor_encode_text_stringz(&slotMap, "end");
      cbor_encode_text_stringz(&slotMap, inv.setting.slots[i].end);

      cbor_encode_text_stringz(&slotMap, "power");
      cbor_encode_float(&slotMap, inv.setting.slots[i].power);

      cbor_encode_text_stringz(&slotMap, "soc");
      cbor_encode_uint(&slotMap, inv.setting.slots[i].soc);

      cbor_encode_text_stringz(&slotMap, "grid_charge");
      cbor_encode_boolean(&slotMap, inv.setting.slots[i].grid_charge);

      cbor_encoder_close_container(&slotsArray, &slotMap);
    }
    cbor_encoder_close_container(&settingMap, &slotsArray);

    cbor_encoder_close_container(&inverterMap, &settingMap);

    cbor_encoder_close_container(&inverterArray, &inverterMap);
  }

  cbor_encoder_close_container(&rootMap, &inverterArray);

  // ================== BMS ==================
  cbor_encode_text_stringz(&rootMap, "bms");
  cbor_encoder_create_array(&rootMap, &bmsArray, 1);
  cbor_encoder_create_map(&bmsArray, &bmsMap, 8);

  cbor_encode_text_stringz(&bmsMap, "battery_id");
  cbor_encode_text_stringz(&bmsMap, BATTERY_ID);

  cbor_encode_text_stringz(&bmsMap, "soc");
  cbor_encode_uint(&bmsMap, bms.data.soc);

  cbor_encode_text_stringz(&bmsMap, "soh");
  cbor_encode_uint(&bmsMap, bms.data.soh);

  cbor_encode_text_stringz(&bmsMap, "vpack");
  cbor_encode_float(&bmsMap, bms.data.vpack);

  cbor_encode_text_stringz(&bmsMap, "ipack");
  cbor_encode_float(&bmsMap, bms.data.ipack);

  cbor_encode_text_stringz(&bmsMap, "cell_voltage");
  cbor_encoder_create_array(&bmsMap, &arrayEncoder, 16);
  for (int i = 0; i < 16; i++) {
    cbor_encode_uint(&arrayEncoder, bms.data.cellVoltage[i]);
  }
  cbor_encoder_close_container(&bmsMap, &arrayEncoder);

  cbor_encode_text_stringz(&bmsMap, "temp");
  cbor_encoder_create_array(&bmsMap, &arrayEncoder, 4);
  cbor_encode_uint(&arrayEncoder, bms.data.mosfetTemp);
  for (int i = 0; i < 3; i++) {
    cbor_encode_uint(&arrayEncoder, bms.data.temperature[i]);
  }
  cbor_encoder_close_container(&bmsMap, &arrayEncoder);

  cbor_encode_text_stringz(&bmsMap, "error_code");
  cbor_encode_uint(&bmsMap, bms.data.error);

  cbor_encoder_close_container(&bmsArray, &bmsMap);
  cbor_encoder_close_container(&rootMap, &bmsArray);

  // ================== CONTAINER ==================
  cbor_encode_text_stringz(&rootMap, "container");
  cbor_encoder_create_map(&rootMap, &hvacMap, 2);

  cbor_encode_text_stringz(&hvacMap, "hvac_id");
  cbor_encode_text_stringz(&hvacMap, "HVAC-002");

  cbor_encode_text_stringz(&hvacMap, "hvac_temp");
  cbor_encode_float(&hvacMap, 25.0f);

  cbor_encoder_close_container(&rootMap, &hvacMap);
  cbor_encoder_close_container(&root, &rootMap);

  // ================== CHECK RESULT ==================
  size_t extraBytes = cbor_encoder_get_extra_bytes_needed(&root);

  if (extraBytes > 0) {
    Serial.print("CBOR encoding GAGAL, tambah byte: ");
    Serial.println(extraBytes);
    return 0;
  }

  return cbor_encoder_get_buffer_size(&root, buffer);
}

// ======================================================
//  DEBUG: cetak semua data yang akan di-encode ke CBOR
//  Urutan & nama field sama dengan buildCombinedCbor()
// ======================================================
static void printFloatArr(const char* label, const float* a, int n) {
  Serial.printf("    %s: [", label);
  for (int i = 0; i < n; i++) {
    if (i > 0) Serial.print(", ");
    Serial.printf("%.2f", a[i]);
  }
  Serial.println("]");
}

void CborManager::printData() {
  Serial.println("\n================ CBOR DATA ================");

  // ---------- DEVICE ----------
  Serial.printf("device_id: %s\n", SERVER_CLIENT_ID);
  Serial.printf("status   : 0x%02X\n", status);

  // ---------- INVERTER ----------
  for (uint8_t n = 0; n < INVERTER_COUNT; n++) {
    InverterData inv;
    inverterManager.getData(n, inv);

    Serial.printf("\n[inverter %u]\n", (unsigned)n);
    Serial.printf("  inverter_id   : %s\n", inv.inverter_id);
    Serial.printf("  operation_mode: %s\n", inv.operation_mode);

    uint16_t errCount = inv.errorcode_count;
    if (errCount > INVERTER_MAX_ERRORS) errCount = INVERTER_MAX_ERRORS;
    Serial.printf("  error_code (%u):", (unsigned)errCount);
    for (uint16_t i = 0; i < errCount; i++) Serial.printf(" %s", inv.error_code[i]);
    Serial.println();

    Serial.println("  battery:");
    Serial.printf("    power: %.2f  energy_charge: %.2f  energy_discharge: %.2f  voltage: %.2f\n", inv.battery.power,
                  inv.battery.energy_charge, inv.battery.energy_discharge, inv.battery.voltage);
    Serial.printf("    timestamp: %s\n", inv.battery.timestamp);

    Serial.println("  generator:");
    Serial.printf("    power: %.2f  energy: %.2f  voltage: %.2f\n", inv.generator.power, inv.generator.energy,
                  inv.generator.voltage);
    Serial.printf("    timestamp: %s\n", inv.generator.timestamp);

    Serial.println("  grid:");
    Serial.printf("    power: %.2f  energy: %.2f  energy_total: %.2f  freq: %.2f\n", inv.grid.power, inv.grid.energy,
                  inv.grid.energy_total, inv.grid.freq);
    printFloatArr("power_each", inv.grid.power_each, 3);
    printFloatArr("voltage", inv.grid.voltage, 3);
    printFloatArr("current", inv.grid.current, 3);
    Serial.printf("    timestamp: %s\n", inv.grid.timestamp);

    Serial.println("  load:");
    Serial.printf("    power: %.2f  energy: %.2f  energy_total: %.2f  freq: %.2f\n", inv.load.power, inv.load.energy,
                  inv.load.energy_total, inv.load.freq);
    printFloatArr("power_each", inv.load.power_each, 3);
    printFloatArr("voltage", inv.load.voltage, 3);
    printFloatArr("current", inv.load.current, 3);
    Serial.printf("    timestamp: %s\n", inv.load.timestamp);

    Serial.println("  solar:");
    Serial.printf("    power: %.2f  energy: %.2f  energy_total: %.2f\n", inv.solar.power, inv.solar.energy,
                  inv.solar.energy_total);
    printFloatArr("power_each", inv.solar.power_each, 6);
    printFloatArr("voltage", inv.solar.voltage, 6);
    printFloatArr("current", inv.solar.current, 6);
    Serial.printf("    timestamp: %s\n", inv.solar.timestamp);

    Serial.println("  setting:");
    Serial.printf("    tou_enable: %s\n", inv.setting.tou_enable ? "true" : "false");
    Serial.print("    days:");
    for (int i = 0; i < 7; i++) Serial.printf(" %s=%d", DAY_NAMES[i], inv.setting.days[i] ? 1 : 0);
    Serial.println();
    for (int i = 0; i < TOU_SLOT_COUNT; i++) {
      Serial.printf("    slot[%d]: start=%s end=%s power=%.2f soc=%u grid_charge=%d\n", i, inv.setting.slots[i].start,
                    inv.setting.slots[i].end, inv.setting.slots[i].power, (unsigned)inv.setting.slots[i].soc,
                    inv.setting.slots[i].grid_charge ? 1 : 0);
    }
  }

  // ---------- BMS ----------
  Serial.println("\n[bms]");
  Serial.printf("  battery_id: %s\n", BATTERY_ID);
  Serial.printf("  soc: %lu  soh: %lu  vpack: %.2f  ipack: %.2f\n", (unsigned long)bms.data.soc,
                (unsigned long)bms.data.soh, (double)bms.data.vpack, (double)bms.data.ipack);
  Serial.print("  cell_voltage:");
  for (int i = 0; i < 16; i++) Serial.printf(" %lu", (unsigned long)bms.data.cellVoltage[i]);
  Serial.println();
  Serial.print("  temp:");
  for (int i = 0; i < 4; i++) Serial.printf(" %lu", (unsigned long)bms.data.temperature[i]);
  Serial.println();
  Serial.printf("  error_code: %lu\n", (unsigned long)bms.data.error);

  // ---------- CONTAINER ----------
  Serial.println("\n[container]");
  Serial.println("  hvac_id: HVAC-002");
  Serial.println("  hvac_temp: 25.00");

  Serial.println("===========================================");
}