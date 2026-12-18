#include "rs485.h"

// Konfigurasi channel: (nomor UART, pin DE/RE, pin RX, pin TX)
RS485 rs485Inverter(1, RS485_RE_DE_PIN, RS485_RX_PIN, RS485_TX_PIN);

void RS485::begin() {
  pinMode(_dePin, OUTPUT);
  digitalWrite(_dePin, LOW);  // mode RX
  _serial.begin(_baud, SERIAL_8N1, _rxPin, _txPin);
}

void RS485::flushRx() {
  while (_serial.available()) _serial.read();
}

void RS485::send(const uint8_t* data, size_t len) {
  flushRx();

  digitalWrite(_dePin, HIGH);  // TX
  delayMicroseconds(120);

  _serial.write(data, len);
  _serial.flush();  // tunggu sampai benar-benar terkirim

  digitalWrite(_dePin, LOW);  // kembali RX
  delayMicroseconds(200);
}

bool RS485::readLine(String& out, uint32_t timeoutMs) {
  const unsigned long start = millis();

  while (millis() - start < timeoutMs) {
    while (_serial.available()) {
      const char c = _serial.read();

      if (c == '\n') {
        out = _line;
        _line = "";
        return true;
      }

      if (c != '\r') _line += c;

      if (_line.length() > RS485_MAX_FRAME) {  // batas pengaman
        _line = "";
        return false;
      }
    }
  }
  return false;
}

bool RS485::readFrame(uint8_t* outBuf, uint16_t& outLen, uint32_t gapMs) {
  while (_serial.available()) {
    const uint8_t b = _serial.read();

    if (_frameLen >= RS485_MAX_FRAME) {  // overflow: buang frame ini
      _frameLen = 0;
      return false;
    }
    _frame[_frameLen++] = b;
    _lastByteMs = millis();
  }

  if (_frameLen == 0) return false;                   // belum ada data
  if (millis() - _lastByteMs <= gapMs) return false;  // frame masih berjalan

  // Jeda sudah cukup -> frame selesai
  const bool valid = _frameLen >= 5;  // frame Modbus RTU minimum
  if (valid) {
    memcpy(outBuf, _frame, _frameLen);
    outLen = _frameLen;
  }
  _frameLen = 0;
  return valid;
}

uint16_t RS485::crc16(const uint8_t* buf, uint16_t len) {
  uint16_t crc = 0xFFFF;

  for (uint16_t pos = 0; pos < len; pos++) {
    crc ^= (uint16_t)buf[pos];

    for (int i = 8; i != 0; i--) {
      if (crc & 0x0001) {
        crc >>= 1;
        crc ^= 0xA001;
      } else {
        crc >>= 1;
      }
    }
  }
  return crc;
}