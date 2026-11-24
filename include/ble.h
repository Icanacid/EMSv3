#ifndef BLE_H
#define BLE_H

#include <Arduino.h>

// ========================================
// Port dari ble.c STM32 (alur sama persis)
// ========================================

#define BLE_BUFFER_SIZE 768  // STM32: 512 (dinaikkan supaya JSON tidak mepet)
#define BUFFER_SIZE 512      // buffer RX (padanan UART_BUFFER_BT)

// Padanan bluetooth_data_t di STM32
typedef struct {
  uint32_t serialnumber;
  int soc;
  float voltage;
  float current;
  float temperature;
  int status;  // dikirim sebagai "error_code"
  uint16_t cell[24];

  // settings
  uint16_t ovp;
  uint16_t ovr;
  uint16_t uvp;
  uint16_t uvr;
  uint16_t occ;
  uint16_t docc;
  uint16_t ocd;
  uint16_t docd;
  uint8_t otb;
  uint8_t otbr;
  uint8_t otm;
  uint8_t otmr;
  uint16_t cap;
  float shunt;
  uint16_t bal_min;
  uint16_t bal_dif;
  uint8_t sleep;
} bluetooth_data_t;

extern uint8_t edit_BT;

// Inisialisasi BLE (NUS), isi default settings, lalu load dari NVS
void bluetooth_begin(bluetooth_data_t* data);

// Panggil di loop(): restart advertising setelah disconnect
void bluetooth_loop();
bool bluetooth_isConnected();

// Bangun JSON telemetry + settings (format sama dengan STM32)
void bluetooth_parse_data(const bluetooth_data_t& data, char* buffer, size_t size);

// Kirim JSON lewat notify (dipecah per BLE_CHUNK_SIZE byte)
void bluetooth_send(const bluetooth_data_t& data);

// Ambil perintah yang sudah lengkap (padanan if(BT_isReceive) di main STM32).
// Return true kalau ada pesan baru, isinya disalin ke out.
bool bluetooth_getCommand(char* out, size_t size);

// Parse settings dari string (padanan bluetooth_Param_Read STM32)
void bluetooth_Param_Read(char* input, bluetooth_data_t* data);

// Simpan settings ke NVS kalau edit_BT == 1 (padanan save_BT STM32)
void save_BT(const bluetooth_data_t& data);

#endif