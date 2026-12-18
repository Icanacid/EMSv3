#ifndef BLE_H
#define BLE_H

#include <Arduino.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <stddef.h>
#include <stdint.h>

#include "bms.h"
#include "config.h"
#include "credentials.h"

#define BLE_SERVICE_UUID "0000FFE0-0000-1000-8000-00805F9B34FB"
#define BLE_RX_UUID "0000FFE1-0000-1000-8000-00805F9B34FB"
#define BLE_TX_UUID "0000FFE2-0000-1000-8000-00805F9B34FB"

#define BLE_LOCAL_MTU 185     // MTU yang diminta ESP32 (hasil akhir tergantung HP)
#define BLE_CHUNK_DEFAULT 20  // payload jika MTU = 23
#define BLE_CHUNK_MAX 180     // batas atas ukuran chunk
#define BLE_CHUNK_DELAY 20    // jeda antar notifikasi (ms), non-blocking

#define BLE_BUFFER_SIZE 1024  // buffer JSON TX
#define BUFFER_SIZE 512       // buffer RX perintah

#define BLE_INTERVAL 1000UL

class BLEHandler {
 public:
  typedef struct {
    uint32_t serialnumber;
    float voltage;
    float current;
    float temperature;
    float shunt;
    int soc;
    int status;

    uint16_t cell[MAX_CELL];

    uint16_t ovp;
    uint16_t ovr;
    uint16_t uvp;
    uint16_t uvr;
    uint16_t occ;
    uint16_t docc;
    uint16_t ocd;
    uint16_t docd;
    uint16_t cap;
    uint16_t bal_min;
    uint16_t bal_dif;

    uint8_t otb;
    uint8_t otbr;
    uint8_t otm;
    uint8_t otmr;
    uint8_t sleep;

  } bluetoothData_t;

  void begin(bluetoothData_t* data);
  void loop();
  void send(const bluetoothData_t& data);
  bool getData(char* out, size_t size);
  void paramRead(char* input, bluetoothData_t* data);
  bool isConnected();
  void bleRxChar(char data);
  void TransmitData(bluetoothData_t* bleData, BMS::bmsData* data, BMS::bmsParam* param, bool paramLoaded);

 private:
  friend class BMSConnectionCallbacks;
  friend class BMSRxCallbacks;

  uint8_t edit_BT = 0;

  BLEServer* bleServer = nullptr;
  BLECharacteristic* bleTX = nullptr;
  BLE2902* cccd = nullptr;

  volatile bool bleConnected = false;
  bool previousBleConnected = false;
  volatile uint16_t mtu = 23;

  // restart advertising tanpa delay()
  bool advRestartPending = false;
  unsigned long advRestartAt = 0;

  // antrean kirim non-blocking
  char txBuf[BLE_BUFFER_SIZE] = {};
  size_t txLen = 0;
  size_t txPos = 0;
  unsigned long lastChunkMs = 0;

  char UART_BUFFER_BT[BUFFER_SIZE] = {};
  size_t buffer_index_BT = 0;
  char operCommand_BT[BUFFER_SIZE] = {};
  volatile uint8_t BT_isReceive = 0;

  portMUX_TYPE rxMux = portMUX_INITIALIZER_UNLOCKED;

  void parsingData(const bluetoothData_t& data, char* buffer, size_t size);
  void pumpTx();
  void resetTx();
};

class BMSConnectionCallbacks : public BLEServerCallbacks {
 public:
  explicit BMSConnectionCallbacks(BLEHandler* handler);

  void onConnect(BLEServer* server) override;
  void onDisconnect(BLEServer* server) override;
  void onMtuChanged(BLEServer* server, esp_ble_gatts_cb_param_t* param) override;

 private:
  BLEHandler* handler;
};

class BMSRxCallbacks : public BLECharacteristicCallbacks {
 public:
  explicit BMSRxCallbacks(BLEHandler* handler);

  void onWrite(BLECharacteristic* characteristic) override;

 private:
  BLEHandler* handler;
};

#endif