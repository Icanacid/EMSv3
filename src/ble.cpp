#include "ble.h"

#include <stdarg.h>

#include "config.h"

// ===== SERVER CALLBACKS =====
BMSConnectionCallbacks::BMSConnectionCallbacks(BLEHandler* handler) : handler(handler) {}

void BMSConnectionCallbacks::onConnect(BLEServer* server) {
  handler->buffer_index_BT = 0;
  memset(handler->UART_BUFFER_BT, 0, BUFFER_SIZE);
  handler->mtu = 23;  // reset, nanti diperbarui onMtuChanged
  if (handler->cccd) handler->cccd->setNotifications(false);
  handler->bleConnected = true;

  Serial.println("[BLE] Connected");
}

void BMSConnectionCallbacks::onDisconnect(BLEServer* server) {
  handler->bleConnected = false;

  Serial.println("[BLE] Disconnected");
}

void BMSConnectionCallbacks::onMtuChanged(BLEServer* server, esp_ble_gatts_cb_param_t* param) {
  handler->mtu = param->mtu.mtu;
  Serial.printf("[BLE] MTU = %u\n", (unsigned)param->mtu.mtu);
}

// ===== RX CALLBACKS =====
BMSRxCallbacks::BMSRxCallbacks(BLEHandler* handler) : handler(handler) {}

// Utility function to append formatted data to a buffer with size checking
static void appendf(char* buf, size_t size, const char* fmt, ...) {
  size_t len = strlen(buf);
  if (len >= size - 1) return;

  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf + len, size - len, fmt, ap);
  va_end(ap);
}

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

// Public method called when a write event occurs on the characteristic
void BMSRxCallbacks::onWrite(BLECharacteristic* characteristic) {
  auto value = characteristic->getValue();

  Serial.printf("[BLE] Write %u byte dari %s\r\n", (unsigned)value.length(),
                characteristic->getUUID().toString().c_str());

  for (size_t i = 0; i < value.length(); i++) {
    handler->bleRxChar((char)value[i]);
  }
}

// ===== BLE HANDLER =====
void BLEHandler::begin(bluetoothData_t* data) {
  if (data == nullptr) {
    return;
  }

  *data = {};

  BLEDevice::init(BLE_DEVICE_NAME);
  BLEDevice::setMTU(BLE_LOCAL_MTU);  // HARUS setelah init()

  bleServer = BLEDevice::createServer();
  bleServer->setCallbacks(new BMSConnectionCallbacks(this));

  BLEService* service = bleServer->createService(BLE_SERVICE_UUID);

  // Karakteristik TX (FFE2): notify ke aplikasi
  bleTX =
      service->createCharacteristic(BLE_TX_UUID, BLECharacteristic::PROPERTY_NOTIFY | BLECharacteristic::PROPERTY_READ);
  cccd = new BLE2902();
  bleTX->addDescriptor(cccd);

  // Karakteristik RX (FFE1): aplikasi menulis parameter ke sini
  BLECharacteristic* bleRX = service->createCharacteristic(
      BLE_RX_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  bleRX->setCallbacks(new BMSRxCallbacks(this));

  service->start();

  BLEAdvertising* advertising = BLEDevice::getAdvertising();
  advertising->addServiceUUID(BLE_SERVICE_UUID);
  advertising->setScanResponse(true);
  BLEDevice::startAdvertising();

  Serial.println("[BLE] Advertising started");
}

void BLEHandler::loop() {
  // Client baru saja putus: jadwalkan restart advertising (tanpa delay)
  if (!bleConnected && previousBleConnected) {
    resetTx();
    advRestartPending = true;
    advRestartAt = millis() + 300;
  }
  previousBleConnected = bleConnected;

  if (advRestartPending && (long)(millis() - advRestartAt) >= 0) {
    advRestartPending = false;
    BLEDevice::startAdvertising();
    Serial.println("[BLE] Advertising restarted");
  }

  pumpTx();
}

void BLEHandler::resetTx() {
  txLen = 0;
  txPos = 0;
}

// Kirim satu chunk per pemanggilan, tanpa memblokir loop()
void BLEHandler::pumpTx() {
  if (txPos >= txLen) return;  // tidak ada yang dikirim

  if (!bleConnected || bleTX == nullptr) {
    resetTx();
    return;
  }

  if (millis() - lastChunkMs < BLE_CHUNK_DELAY) return;

  size_t chunk = (mtu > 3) ? (size_t)(mtu - 3) : BLE_CHUNK_DEFAULT;
  if (chunk > BLE_CHUNK_MAX) chunk = BLE_CHUNK_MAX;

  size_t n = txLen - txPos;
  if (n > chunk) n = chunk;

  bleTX->setValue((uint8_t*)(txBuf + txPos), n);
  bleTX->notify();

  txPos += n;
  lastChunkMs = millis();

  if (txPos >= txLen) resetTx();
}

// Menyiapkan JSON dan mengantrekannya; pengiriman dilakukan oleh pumpTx() di loop()
void BLEHandler::send(const bluetoothData_t& data) {
  if (!bleConnected || bleTX == nullptr) return;
  if (cccd == nullptr || !cccd->getNotifications()) return;  // client belum subscribe
  if (txPos < txLen) return;                                 // kiriman sebelumnya belum selesai

  parsingData(data, txBuf, sizeof(txBuf));
  txLen = strlen(txBuf);
  txPos = 0;
  lastChunkMs = 0;
}

bool BLEHandler::getData(char* out, size_t size) {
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

void BLEHandler::paramRead(char* input, bluetoothData_t* data) {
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
#if defined(DEBUG)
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
#endif
  }
}

bool BLEHandler::isConnected() { return bleConnected; }

void BLEHandler::TransmitData(bluetoothData_t* bleData, BMS::bmsData* data, BMS::bmsParam* param, bool paramLoaded) {
  bleData->serialnumber = data->serialNumber;
  bleData->soc = (int)(data->soc);
  bleData->voltage = data->vpack;
  bleData->current = data->ipack;
  bleData->temperature = data->temperature[0];

  for (int i = 0; i < MAX_CELL; i++) {
    bleData->cell[i] = data->cellVoltage[i];
  }

  bleData->status = (int)data->error;

  // Parameter dari BMS hanya dipakai bila sudah diterima DAN masuk akal,
  // supaya balasan kosong (semua 0) tidak menimpa default / nilai dari aplikasi.
  const bool paramValid = paramLoaded && param->vMax > param->vMin && param->chargeMax > 0;

  if (paramValid) {
    bleData->bal_dif = param->balDiff;
    bleData->bal_min = param->balMin;
    bleData->cap = param->ahCapacity;
    bleData->docc = param->delayOcc;
    bleData->docd = param->delayOcd;
    bleData->occ = param->chargeMax;
    bleData->ocd = param->dischargeMax;
    bleData->otb = param->tBatMax;
    bleData->otbr = param->recoveryOtb;
    bleData->otm = param->tMasterMax;
    bleData->otmr = param->recoveryOtm;
    bleData->ovp = param->vMax;
    bleData->ovr = param->recoveryOvp;

    bleData->uvp = param->vMin;
    bleData->uvr = param->recoveryUvp;

    bleData->shunt = param->rShunt;
    bleData->sleep = param->daySleep;
  }

  // Antrekan JSON untuk dikirim (dikirim bertahap oleh loop())
  send(*bleData);
}

// private method to handle received data from BLE characteristic
void BLEHandler::bleRxChar(char data) {
  if (data != '}' && data != '\n') {
    if (buffer_index_BT < BUFFER_SIZE - 1) {  // Cegah buffer overflow
      UART_BUFFER_BT[buffer_index_BT++] = data;
    }
  } else {
    UART_BUFFER_BT[buffer_index_BT] = '\0';  // Null-terminate string
    Serial.printf("<input>,%s\r\n", UART_BUFFER_BT);

    portENTER_CRITICAL(&rxMux);
    memcpy(operCommand_BT, UART_BUFFER_BT, sizeof(operCommand_BT));
    BT_isReceive = 1;
    portEXIT_CRITICAL(&rxMux);

    memset(UART_BUFFER_BT, 0, BUFFER_SIZE);  // Bersihkan buffer
    buffer_index_BT = 0;                     // Reset indeks
  }
}

void BLEHandler::parsingData(const bluetoothData_t& data, char* buffer, size_t size) {
  memset(buffer, 0, size);

  appendf(buffer, size, "{\"serial_number\": \"%08lX\",", (unsigned long)data.serialnumber);
  appendf(buffer, size, "\"soc\": %d,", data.soc);
  appendf(buffer, size, "\"voltage\": %.2f,", data.voltage);
  appendf(buffer, size, "\"current\": %.2f,", data.current);
  appendf(buffer, size, "\"temperature\": %.2f,", data.temperature);
  appendf(buffer, size, "\"error_code\": %d,", data.status);
  appendf(buffer, size, "\"cell_voltage\": [");

  for (int i = 0; i < MAX_CELL; i++) {
    appendf(buffer, size, "%d", data.cell[i]);
    if (i < MAX_CELL - 1) {
      appendf(buffer, size, ",");
    }
  }

  appendf(buffer, size, "],");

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