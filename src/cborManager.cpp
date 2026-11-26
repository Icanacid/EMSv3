// #include "cborManager.h"

// size_t CborSection::buildCombinedCbor(uint8_t* buffer, size_t bufferSize) {
//   CborEncoder root, rootMap;
//   CborEncoder inverterArray, inverterMap, sectionMap, arr;
//   CborEncoder errorArray;
//   CborEncoder settingMap, daysMap, slotsArray, slotMap;
//   CborEncoder bmsMap, bmsArray, arrayEncoder;
//   CborEncoder hvacMap;

//   cbor_encoder_init(&root, buffer, bufferSize, 0);

//   // Root: device_id, status, inverter, bms, container
//   cbor_encoder_create_map(&root, &rootMap, 5);

//   // ================== DEVICE ==================
//   cbor_encode_text_stringz(&rootMap, "device_id");
//   cbor_encode_text_stringz(&rootMap, SERVER_CLIENT_ID);

//   cbor_encode_text_stringz(&rootMap, "status");
//   cbor_encode_uint(&rootMap, status);  // 0x00 || 0xFF

//   // ================== INVERTER ==================
//   cbor_encode_text_stringz(&rootMap, "inverter");
//   cbor_encoder_create_array(&rootMap, &inverterArray, 1);

//   // Inverter memiliki 9 key:
//   // inverter_id, operation_mode, error_code, battery, generator,
//   // grid, load, solar, setting
//   cbor_encoder_create_map(&inverterArray, &inverterMap, 9);

//   cbor_encode_text_stringz(&inverterMap, "inverter_id");
//   cbor_encode_text_stringz(&inverterMap, INVERTER_ID);

//   cbor_encode_text_stringz(&inverterMap, "operation_mode");
//   cbor_encode_text_stringz(&inverterMap, operationMode);  // "load_first" || "battery_first"

//   // Error code berupa array string
//   cbor_encode_text_stringz(&inverterMap, "error_code");

//   uint16_t totalErrorCount = inverterData.errorcode_count;
//   if (totalErrorCount > 64) {
//     totalErrorCount = 64;
//   }

//   cbor_encoder_create_array(&inverterMap, &errorArray, totalErrorCount);

//   for (uint16_t i = 0; i < totalErrorCount; i++) {
//     cbor_encode_text_stringz(&errorArray, inverterData.error_code[i]);
//   }

//   cbor_encoder_close_container(&inverterMap, &errorArray);

//   // ================== BATTERY ==================
//   cbor_encode_text_stringz(&inverterMap, "battery");
//   cbor_encoder_create_map(&inverterMap, &sectionMap, 5);

//   cbor_encode_text_stringz(&sectionMap, "power");
//   cbor_encode_float(&sectionMap, inverterData.battery.power);

//   cbor_encode_text_stringz(&sectionMap, "energy_charge");
//   cbor_encode_float(&sectionMap, inverterData.battery.energy_charge);

//   cbor_encode_text_stringz(&sectionMap, "energy_discharge");
//   cbor_encode_float(&sectionMap, inverterData.battery.energy_discharge);

//   cbor_encode_text_stringz(&sectionMap, "voltage");
//   cbor_encode_float(&sectionMap, inverterData.battery.voltage);

//   cbor_encode_text_stringz(&sectionMap, "timestamp");
//   cbor_encode_text_stringz(&sectionMap, inverterData.battery.timestamp);

//   cbor_encoder_close_container(&inverterMap, &sectionMap);

//   // ================== GENERATOR ==================
//   cbor_encode_text_stringz(&inverterMap, "generator");
//   cbor_encoder_create_map(&inverterMap, &sectionMap, 4);

//   cbor_encode_text_stringz(&sectionMap, "power");
//   cbor_encode_float(&sectionMap, inverterData.generator.power);

//   cbor_encode_text_stringz(&sectionMap, "energy");
//   cbor_encode_float(&sectionMap, inverterData.generator.energy);

//   cbor_encode_text_stringz(&sectionMap, "voltage");
//   cbor_encode_float(&sectionMap, inverterData.generator.voltage);

//   cbor_encode_text_stringz(&sectionMap, "timestamp");
//   cbor_encode_text_stringz(&sectionMap, inverterData.generator.timestamp);

//   cbor_encoder_close_container(&inverterMap, &sectionMap);

//   // ================== GRID ==================
//   cbor_encode_text_stringz(&inverterMap, "grid");
//   cbor_encoder_create_map(&inverterMap, &sectionMap, 8);

//   cbor_encode_text_stringz(&sectionMap, "power");
//   cbor_encode_float(&sectionMap, inverterData.grid.power);

//   cbor_encode_text_stringz(&sectionMap, "power_each");
//   cbor_encoder_create_array(&sectionMap, &arr, 3);
//   for (int i = 0; i < 3; i++) {
//     cbor_encode_float(&arr, inverterData.grid.power_each[i]);
//   }
//   cbor_encoder_close_container(&sectionMap, &arr);

//   cbor_encode_text_stringz(&sectionMap, "energy");
//   cbor_encode_float(&sectionMap, inverterData.grid.energy);

//   cbor_encode_text_stringz(&sectionMap, "energy_total");
//   cbor_encode_float(&sectionMap, inverterData.grid.energy_total);

//   cbor_encode_text_stringz(&sectionMap, "voltage");
//   cbor_encoder_create_array(&sectionMap, &arr, 3);
//   for (int i = 0; i < 3; i++) {
//     cbor_encode_float(&arr, inverterData.grid.voltage[i]);
//   }
//   cbor_encoder_close_container(&sectionMap, &arr);

//   cbor_encode_text_stringz(&sectionMap, "current");
//   cbor_encoder_create_array(&sectionMap, &arr, 3);
//   for (int i = 0; i < 3; i++) {
//     cbor_encode_float(&arr, inverterData.grid.current[i]);
//   }
//   cbor_encoder_close_container(&sectionMap, &arr);

//   cbor_encode_text_stringz(&sectionMap, "freq");
//   cbor_encode_float(&sectionMap, inverterData.grid.freq);

//   cbor_encode_text_stringz(&sectionMap, "timestamp");
//   cbor_encode_text_stringz(&sectionMap, inverterData.grid.timestamp);

//   cbor_encoder_close_container(&inverterMap, &sectionMap);

//   // ================== LOAD ==================
//   cbor_encode_text_stringz(&inverterMap, "load");
//   cbor_encoder_create_map(&inverterMap, &sectionMap, 8);

//   cbor_encode_text_stringz(&sectionMap, "power");
//   cbor_encode_float(&sectionMap, inverterData.load.power);

//   cbor_encode_text_stringz(&sectionMap, "power_each");
//   cbor_encoder_create_array(&sectionMap, &arr, 3);
//   for (int i = 0; i < 3; i++) {
//     cbor_encode_float(&arr, inverterData.load.power_each[i]);
//   }
//   cbor_encoder_close_container(&sectionMap, &arr);

//   cbor_encode_text_stringz(&sectionMap, "energy");
//   cbor_encode_float(&sectionMap, inverterData.load.energy);

//   cbor_encode_text_stringz(&sectionMap, "energy_total");
//   cbor_encode_float(&sectionMap, inverterData.load.energy_total);

//   cbor_encode_text_stringz(&sectionMap, "voltage");
//   cbor_encoder_create_array(&sectionMap, &arr, 3);
//   for (int i = 0; i < 3; i++) {
//     cbor_encode_float(&arr, inverterData.load.voltage[i]);
//   }
//   cbor_encoder_close_container(&sectionMap, &arr);

//   cbor_encode_text_stringz(&sectionMap, "current");
//   cbor_encoder_create_array(&sectionMap, &arr, 3);
//   for (int i = 0; i < 3; i++) {
//     cbor_encode_float(&arr, inverterData.load.current[i]);
//   }
//   cbor_encoder_close_container(&sectionMap, &arr);

//   cbor_encode_text_stringz(&sectionMap, "freq");
//   cbor_encode_float(&sectionMap, inverterData.load.freq);

//   cbor_encode_text_stringz(&sectionMap, "timestamp");
//   cbor_encode_text_stringz(&sectionMap, inverterData.load.timestamp);

//   cbor_encoder_close_container(&inverterMap, &sectionMap);

//   // ================== SOLAR ==================
//   cbor_encode_text_stringz(&inverterMap, "solar");
//   cbor_encoder_create_map(&inverterMap, &sectionMap, 7);

//   cbor_encode_text_stringz(&sectionMap, "power");
//   cbor_encode_float(&sectionMap, inverterData.solar.power);

//   cbor_encode_text_stringz(&sectionMap, "power_each");
//   cbor_encoder_create_array(&sectionMap, &arr, 6);
//   for (int i = 0; i < 6; i++) {
//     cbor_encode_float(&arr, inverterData.solar.power_each[i]);
//   }
//   cbor_encoder_close_container(&sectionMap, &arr);

//   cbor_encode_text_stringz(&sectionMap, "energy");
//   cbor_encode_float(&sectionMap, inverterData.solar.energy);

//   cbor_encode_text_stringz(&sectionMap, "energy_total");
//   cbor_encode_float(&sectionMap, inverterData.solar.energy_total);

//   cbor_encode_text_stringz(&sectionMap, "voltage");
//   cbor_encoder_create_array(&sectionMap, &arr, 6);
//   for (int i = 0; i < 6; i++) {
//     cbor_encode_float(&arr, inverterData.solar.voltage[i]);
//   }
//   cbor_encoder_close_container(&sectionMap, &arr);

//   cbor_encode_text_stringz(&sectionMap, "current");
//   cbor_encoder_create_array(&sectionMap, &arr, 6);
//   for (int i = 0; i < 6; i++) {
//     cbor_encode_float(&arr, inverterData.solar.current[i]);
//   }
//   cbor_encoder_close_container(&sectionMap, &arr);

//   cbor_encode_text_stringz(&sectionMap, "timestamp");
//   cbor_encode_text_stringz(&sectionMap, inverterData.solar.timestamp);

//   cbor_encoder_close_container(&inverterMap, &sectionMap);

//   // ================== SETTING ==================
//   cbor_encode_text_stringz(&inverterMap, "setting");
//   cbor_encoder_create_map(&inverterMap, &settingMap, 3);

//   cbor_encode_text_stringz(&settingMap, "tou_enable");
//   cbor_encode_boolean(&settingMap, setting.tou_enable);

//   // ---- days ----
//   static const char* const DAY_NAMES[7] = {"monday", "tuesday",  "wednesday", "thursday",
//                                            "friday", "saturday", "sunday"};

//   cbor_encode_text_stringz(&settingMap, "days");
//   cbor_encoder_create_map(&settingMap, &daysMap, 7);
//   for (int i = 0; i < 7; i++) {
//     cbor_encode_text_stringz(&daysMap, DAY_NAMES[i]);
//     cbor_encode_boolean(&daysMap, setting.days[i]);
//   }
//   cbor_encoder_close_container(&settingMap, &daysMap);

//   // ---- slots ----
//   cbor_encode_text_stringz(&settingMap, "slots");
//   cbor_encoder_create_array(&settingMap, &slotsArray, TOU_SLOT_COUNT);
//   for (int i = 0; i < TOU_SLOT_COUNT; i++) {
//     cbor_encoder_create_map(&slotsArray, &slotMap, 5);

//     cbor_encode_text_stringz(&slotMap, "start");
//     cbor_encode_text_stringz(&slotMap, setting.slots[i].start);

//     cbor_encode_text_stringz(&slotMap, "end");
//     cbor_encode_text_stringz(&slotMap, setting.slots[i].end);

//     cbor_encode_text_stringz(&slotMap, "power");
//     cbor_encode_float(&slotMap, setting.slots[i].power);

//     cbor_encode_text_stringz(&slotMap, "soc");
//     cbor_encode_uint(&slotMap, setting.slots[i].soc);

//     cbor_encode_text_stringz(&slotMap, "grid_charge");
//     cbor_encode_boolean(&slotMap, setting.slots[i].grid_charge);

//     cbor_encoder_close_container(&slotsArray, &slotMap);
//   }
//   cbor_encoder_close_container(&settingMap, &slotsArray);

//   cbor_encoder_close_container(&inverterMap, &settingMap);

//   cbor_encoder_close_container(&inverterArray, &inverterMap);
//   cbor_encoder_close_container(&rootMap, &inverterArray);

//   // ================== BMS ==================
//   cbor_encode_text_stringz(&rootMap, "bms");
//   cbor_encoder_create_array(&rootMap, &bmsArray, 1);
//   cbor_encoder_create_map(&bmsArray, &bmsMap, 8);

//   cbor_encode_text_stringz(&bmsMap, "battery_id");
//   cbor_encode_text_stringz(&bmsMap, BATTERY_ID);

//   cbor_encode_text_stringz(&bmsMap, "soc");
//   cbor_encode_uint(&bmsMap, bms.data.soc);

//   cbor_encode_text_stringz(&bmsMap, "soh");
//   cbor_encode_uint(&bmsMap, bms.data.soh);

//   cbor_encode_text_stringz(&bmsMap, "vpack");
//   cbor_encode_float(&bmsMap, bms.data.vpack);

//   cbor_encode_text_stringz(&bmsMap, "ipack");
//   cbor_encode_float(&bmsMap, bms.data.ipack);

//   cbor_encode_text_stringz(&bmsMap, "cell_voltage");
//   cbor_encoder_create_array(&bmsMap, &arrayEncoder, 16);
//   for (int i = 0; i < 16; i++) {
//     cbor_encode_uint(&arrayEncoder, bms.data.cellVoltage[i]);
//   }
//   cbor_encoder_close_container(&bmsMap, &arrayEncoder);

//   cbor_encode_text_stringz(&bmsMap, "temp");
//   cbor_encoder_create_array(&bmsMap, &arrayEncoder, 4);
//   for (int i = 0; i < 4; i++) {
//     cbor_encode_uint(&arrayEncoder, bms.data.temperature[i]);
//   }
//   cbor_encoder_close_container(&bmsMap, &arrayEncoder);

//   cbor_encode_text_stringz(&bmsMap, "error_code");
//   cbor_encode_uint(&bmsMap, bms.data.error);

//   cbor_encoder_close_container(&bmsArray, &bmsMap);
//   cbor_encoder_close_container(&rootMap, &bmsArray);

//   // ================== CONTAINER ==================
//   cbor_encode_text_stringz(&rootMap, "container");
//   cbor_encoder_create_map(&rootMap, &hvacMap, 2);

//   cbor_encode_text_stringz(&hvacMap, "hvac_id");
//   cbor_encode_text_stringz(&hvacMap, "HVAC-002");

//   cbor_encode_text_stringz(&hvacMap, "hvac_temp");
//   cbor_encode_float(&hvacMap, 25.0f);

//   cbor_encoder_close_container(&rootMap, &hvacMap);
//   cbor_encoder_close_container(&root, &rootMap);

//   // ================== CHECK RESULT ==================
//   size_t extraBytes = cbor_encoder_get_extra_bytes_needed(&root);

//   if (extraBytes > 0) {
//     Serial.print("CBOR encoding GAGAL, tambah byte: ");
//     Serial.println(extraBytes);
//     return 0;
//   }

//   return cbor_encoder_get_buffer_size(&root, buffer);
// }