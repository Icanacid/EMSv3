#include "ble.h"

#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <Preferences.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// ========================================
// BLE CONFIGURATION
// ========================================

#define BLE_DEVICE_NAME "ESP32_BMS"
// Gaya modul serial BLE (HM-10 / JDY): service FFE0, satu karakteristik FFE1
// untuk notify (kirim) sekaligus write (terima).
#define BLE_SERVICE_UUID "0000FFE0-0000-1000-8000-00805F9B34FB"
// FFE1 = receive-only (write dari aplikasi: parameter/settings)
// FFE2 = TX (notify telemetry ke aplikasi)
#define BLE_RX_UUID "0000FFE1-0000-1000-8000-00805F9B34FB"
#define BLE_TX_UUID "0000FFE2-0000-1000-8000-00805F9B34FB"

#define BLE_CHUNK_SIZE 20
#define BLE_CHUNK_DELAY 15

#define SETTINGS_NAMESPACE "bms_ble"

// ========================================
// GLOBALS (padanan variabel di STM32)
// ========================================

uint8_t edit_BT = 0;

static BLEServer* bleServer = nullptr;
static BLECharacteristic* bleTX = nullptr;
static Preferences prefs;

static volatile bool bleConnected = false;
static bool previousBleConnected = false;

// RX (padanan UART_BUFFER_BT, buffer_index_BT, operCommand_BT, BT_isReceive)
static char UART_BUFFER_BT[BUFFER_SIZE];
static size_t buffer_index_BT = 0;
static char operCommand_BT[BUFFER_SIZE];
static volatile uint8_t BT_isReceive = 0;
static portMUX_TYPE rxMux = portMUX_INITIALIZER_UNLOCKED;

// ========================================
// HELPER JSON (sama dengan STM32)
// ========================================

static uint8_t jsonGetUint16(char* json, const char* key, uint16_t* value) {
  char* p = strstr(json, key);

  if (p == NULL) return 0;

  p = strchr(p, ':');

  if (p == NULL) return 0;

  p++;  // lewati ':'
  return (sscanf(p, "%hu", value) == 1);
}

static uint8_t jsonGetUint8(char* json, const char* key, uint8_t* value) {
  uint16_t temp;

  if (jsonGetUint16(json, key, &temp)) {
    *value = (uint8_t)temp;
    return 1;
  }

  return 0;
}

static uint8_t jsonGetFloat(char* json, const char* key, float* value) {
  char* p = strstr(json, key);

  if (p == NULL) return 0;

  p = strchr(p, ':');

  if (p == NULL) return 0;

  p++;
  return (sscanf(p, "%f", value) == 1);
}

// Append dengan batas ukuran (pengganti sprintf + strcat)
static void appendf(char* buf, size_t size, const char* fmt, ...) {
  size_t len = strlen(buf);
  if (len >= size - 1) return;

  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf + len, size - len, fmt, ap);
  va_end(ap);
}

// ========================================
// RX: padanan ISR USART3 di STM32
// Karakter dikumpulkan sampai '}' atau '\n' (delimiter tidak disimpan)
// ========================================

static void bleRxChar(char ch) {
  if (ch != '}' && ch != '\n') {
    if (buffer_index_BT < BUFFER_SIZE - 1) {  // Cegah buffer overflow
      UART_BUFFER_BT[buffer_index_BT++] = ch;
    }
  } else {
    UART_BUFFER_BT[buffer_index_BT++] = '\0';  // Null-terminate string
    Serial.printf("<input>,%s\r\n", UART_BUFFER_BT);

    portENTER_CRITICAL(&rxMux);
    memcpy(operCommand_BT, UART_BUFFER_BT, sizeof(operCommand_BT));
    BT_isReceive = 1;
    portEXIT_CRITICAL(&rxMux);

    memset(UART_BUFFER_BT, 0, BUFFER_SIZE);  // Bersihkan buffer
    buffer_index_BT = 0;                     // Reset indeks
  }
}

class BMSConnectionCallbacks : public BLEServerCallbacks {
 public:
  void onConnect(BLEServer* server) override {
    buffer_index_BT = 0;
    memset(UART_BUFFER_BT, 0, BUFFER_SIZE);
    bleConnected = true;
    Serial.println("[BLE] Connected");
  }

  void onDisconnect(BLEServer* server) override {
    bleConnected = false;
    Serial.println("[BLE] Disconnected");
  }
};

class BMSRxCallbacks : public BLECharacteristicCallbacks {
 public:
  void onWrite(BLECharacteristic* characteristic) override {
    auto value = characteristic->getValue();
    Serial.printf("[BLE] Write %u byte dari %s\r\n", (unsigned)value.length(),
                  characteristic->getUUID().toString().c_str());
    for (size_t i = 0; i < value.length(); i++) {
      bleRxChar((char)value[i]);
    }
  }
};

// ========================================
// NVS (padanan save_BT di STM32)
// ========================================

static void setDefaultSettings(bluetooth_data_t* data) {
  data->ovp = 3650;
  data->ovr = 3450;
  data->uvp = 2800;
  data->uvr = 2900;
  data->occ = 50;
  data->docc = 0;  // TODO: isi default docc sesuai STM32
  data->ocd = 100;
  data->docd = 0;  // TODO: isi default docd sesuai STM32
  data->otb = 47;
  data->otbr = 42;
  data->otm = 90;
  data->otmr = 80;
  data->cap = 100;
  data->shunt = 0.5f;
  data->bal_min = 3300;
  data->bal_dif = 10;
  data->sleep = 7;
}

static void loadSettings(bluetooth_data_t* data) {
  prefs.begin(SETTINGS_NAMESPACE, true);
  data->ovp = prefs.getUShort("ovp", data->ovp);
  data->ovr = prefs.getUShort("ovr", data->ovr);
  data->uvp = prefs.getUShort("uvp", data->uvp);
  data->uvr = prefs.getUShort("uvr", data->uvr);
  data->occ = prefs.getUShort("occ", data->occ);
  data->docc = prefs.getUShort("docc", data->docc);
  data->ocd = prefs.getUShort("ocd", data->ocd);
  data->docd = prefs.getUShort("docd", data->docd);
  data->otb = prefs.getUChar("otb", data->otb);
  data->otbr = prefs.getUChar("otbr", data->otbr);
  data->otm = prefs.getUChar("otm", data->otm);
  data->otmr = prefs.getUChar("otmr", data->otmr);
  data->cap = prefs.getUShort("cap", data->cap);
  data->shunt = prefs.getFloat("shunt", data->shunt);
  data->bal_min = prefs.getUShort("bal_min", data->bal_min);
  data->bal_dif = prefs.getUShort("bal_dif", data->bal_dif);
  data->sleep = prefs.getUChar("sleep", data->sleep);
  prefs.end();
}

void save_BT(const bluetooth_data_t& data) {
  if (!edit_BT) return;

  prefs.begin(SETTINGS_NAMESPACE, false);
  prefs.putUShort("ovp", data.ovp);
  prefs.putUShort("ovr", data.ovr);
  prefs.putUShort("uvp", data.uvp);
  prefs.putUShort("uvr", data.uvr);
  prefs.putUShort("occ", data.occ);
  prefs.putUShort("docc", data.docc);
  prefs.putUShort("ocd", data.ocd);
  prefs.putUShort("docd", data.docd);
  prefs.putUChar("otb", data.otb);
  prefs.putUChar("otbr", data.otbr);
  prefs.putUChar("otm", data.otm);
  prefs.putUChar("otmr", data.otmr);
  prefs.putUShort("cap", data.cap);
  prefs.putFloat("shunt", data.shunt);
  prefs.putUShort("bal_min", data.bal_min);
  prefs.putUShort("bal_dif", data.bal_dif);
  prefs.putUChar("sleep", data.sleep);
  prefs.end();

  edit_BT = 0;
  Serial.println("[BLE] Settings saved");
}

// ========================================
// PUBLIC API
// ========================================

void bluetooth_begin(bluetooth_data_t* data) {
  setDefaultSettings(data);
  loadSettings(data);

  BLEDevice::init(BLE_DEVICE_NAME);

  bleServer = BLEDevice::createServer();
  bleServer->setCallbacks(new BMSConnectionCallbacks());

  BLEService* service = bleServer->createService(BLE_SERVICE_UUID);

  // Karakteristik TX juga dibuat writable (gaya modul HM-10: satu karakteristik
  // untuk notify + write), supaya aplikasi yang hanya mencari satu karakteristik tetap bisa menulis.
  bleTX = service->createCharacteristic(BLE_TX_UUID,
                                        BLECharacteristic::PROPERTY_NOTIFY | BLECharacteristic::PROPERTY_READ |
                                            BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  bleTX->addDescriptor(new BLE2902());
  bleTX->setCallbacks(new BMSRxCallbacks());

  // Karakteristik receive-only (FFE1): aplikasi menulis parameter ke sini
  BLECharacteristic* bleRX = service->createCharacteristic(
      BLE_RX_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  bleRX->setCallbacks(new BMSRxCallbacks());

  service->start();

  BLEAdvertising* advertising = BLEDevice::getAdvertising();
  advertising->addServiceUUID(BLE_SERVICE_UUID);
  advertising->setScanResponse(true);
  BLEDevice::startAdvertising();

  Serial.println("[BLE] Advertising started");
}

void bluetooth_loop() {
  if (!bleConnected && previousBleConnected) {
    delay(300);
    BLEDevice::startAdvertising();
    Serial.println("[BLE] Advertising restarted");
  }
  previousBleConnected = bleConnected;
}

bool bluetooth_isConnected() { return bleConnected; }

void bluetooth_parse_data(const bluetooth_data_t& data, char* buffer, size_t size) {
  memset(buffer, 0, size);

  appendf(buffer, size, "{\"serial_number\": \"%08lX\",", (unsigned long)data.serialnumber);
  appendf(buffer, size, "\"soc\": %d,", data.soc);
  appendf(buffer, size, "\"voltage\": %.2f,", data.voltage);
  appendf(buffer, size, "\"current\": %.2f,", data.current);
  appendf(buffer, size, "\"temperature\": %.2f,", data.temperature);
  appendf(buffer, size, "\"error_code\": %d,", data.status);
  appendf(buffer, size, "\"cell_voltage\": [");

  int cellLength = sizeof(data.cell) / sizeof(data.cell[0]);
  for (int i = 0; i < cellLength; i++) {
    appendf(buffer, size, "%d", data.cell[i]);
    if (i < cellLength - 1) {
      appendf(buffer, size, ",");
    }
  }

  appendf(buffer, size, "],");

  /* batas */
  appendf(buffer, size, "\"settings\":{ \"ovp\": %d,", data.ovp);
  appendf(buffer, size, "\"ovr\": %d,", data.ovr);
  appendf(buffer, size, "\"uvp\": %d,", data.uvp);
  appendf(buffer, size, "\"uvr\": %d,", data.uvr);
  appendf(buffer, size, "\"occ\": %d,", data.occ);
  appendf(buffer, size, "\"docc\": %d,", data.docc);
  appendf(buffer, size, "\"ocd\": %d,", data.ocd);
  appendf(buffer, size, "\"docd\": %d,", data.docd);
  appendf(buffer, size, "\"otb\": %d,", data.otb);
  appendf(buffer, size, "\"otbr\": %d,", data.otbr);
  appendf(buffer, size, "\"otm\": %d,", data.otm);
  appendf(buffer, size, "\"otmr\": %d,", data.otmr);
  appendf(buffer, size, "\"cap\": %d,", data.cap);
  appendf(buffer, size, "\"shunt\": %.2f,", data.shunt);
  appendf(buffer, size, "\"bal_min\": %d,", data.bal_min);
  appendf(buffer, size, "\"bal_dif\": %d,", data.bal_dif);
  appendf(buffer, size, "\"sleep\": %d}}", data.sleep);
}

void bluetooth_send(const bluetooth_data_t& data) {
  if (!bleConnected || bleTX == nullptr) return;

  char buffer[BLE_BUFFER_SIZE];
  bluetooth_parse_data(data, buffer, sizeof(buffer));

  size_t len = strlen(buffer);
  for (size_t i = 0; i < len; i += BLE_CHUNK_SIZE) {
    if (!bleConnected) return;

    size_t n = len - i;
    if (n > BLE_CHUNK_SIZE) n = BLE_CHUNK_SIZE;

    bleTX->setValue((uint8_t*)(buffer + i), n);
    bleTX->notify();
    delay(BLE_CHUNK_DELAY);
  }
}

bool bluetooth_getCommand(char* out, size_t size) {
  bool ready = false;

  portENTER_CRITICAL(&rxMux);
  if (BT_isReceive) {
    BT_isReceive = 0;
    size_t n = (size < sizeof(operCommand_BT)) ? size : sizeof(operCommand_BT);
    memcpy(out, operCommand_BT, n);
    out[n - 1] = '\0';
    ready = true;
  }
  portEXIT_CRITICAL(&rxMux);

  return ready;
}

void bluetooth_Param_Read(char* input, bluetooth_data_t* data) {
  if (input[0] != 0) {
    edit_BT = 1;
    Serial.print("parsing data\r\n");
    jsonGetUint16(input, "\"ovp\"", &data->ovp);
    jsonGetUint16(input, "\"ovr\"", &data->ovr);
    jsonGetUint16(input, "\"uvp\"", &data->uvp);
    jsonGetUint16(input, "\"uvr\"", &data->uvr);
    jsonGetUint16(input, "\"occ\"", &data->occ);
    jsonGetUint16(input, "\"docc\"", &data->docc);
    jsonGetUint16(input, "\"ocd\"", &data->ocd);
    jsonGetUint16(input, "\"docd\"", &data->docd);
    jsonGetUint8(input, "\"otb\"", &data->otb);
    jsonGetUint8(input, "\"otbr\"", &data->otbr);
    jsonGetUint8(input, "\"otm\"", &data->otm);
    jsonGetUint8(input, "\"otmr\"", &data->otmr);
    jsonGetUint16(input, "\"cap\"", &data->cap);
    jsonGetFloat(input, "\"shunt\"", &data->shunt);
    jsonGetUint16(input, "\"bal_min\"", &data->bal_min);
    jsonGetUint16(input, "\"bal_dif\"", &data->bal_dif);

    jsonGetUint8(input, "\"sleep\"", &data->sleep);

    /* proteksi nilai invalid kembali ke default */
    if (data->ovp < 2800 || data->ovp > 3650) data->ovp = 3650;
    if (data->ovr < 2800 || data->ovr > 3650) data->ovr = 3450;
    if (data->uvp < 2800 || data->uvp > 3650) data->uvp = 2800;
    if (data->uvr < 2800 || data->uvr > 3650) data->uvr = 2900;
    if (data->occ == 0) data->occ = 50;
    if (data->ocd == 0) data->ocd = 100;
    if (data->otb == 0) data->otb = 47;
    if (data->otbr == 0) data->otbr = 42;
    if (data->otm == 0) data->otm = 90;
    if (data->otmr == 0) data->otmr = 80;
    if (data->cap == 0) data->cap = 100;
    if (data->shunt == 0) data->shunt = 0.5;
    if (data->bal_min == 0) data->bal_min = 3300;
    if (data->bal_dif == 0) data->bal_dif = 10;
    if (data->sleep == 0) data->sleep = 7;

    /* print data */
    Serial.printf("val %d\r\n", data->ovp);
    Serial.printf("val %d\r\n", data->ovr);
    Serial.printf("val %d\r\n", data->uvp);
    Serial.printf("val %d\r\n", data->uvr);
    Serial.printf("val %d\r\n", data->occ);
    Serial.printf("val %d\r\n", data->docc);
    Serial.printf("val %d\r\n", data->ocd);
    Serial.printf("val %d\r\n", data->docd);
    Serial.printf("val %d\r\n", data->otb);
    Serial.printf("val %d\r\n", data->otbr);
    Serial.printf("val %d\r\n", data->otm);
    Serial.printf("val %d\r\n", data->otmr);

    Serial.printf("val %d\r\n", data->cap);
    Serial.printf("val %.2f\r\n", data->shunt);
    Serial.printf("val %d\r\n", data->bal_min);
    Serial.printf("val %d\r\n", data->bal_dif);
    Serial.printf("val %d\r\n", data->sleep);
  }
}