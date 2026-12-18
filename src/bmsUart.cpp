#include "bmsUart.h"

#include "config.h"

BMSUART bmsUart(BMS_UART_NUM, BMS_UART_RX_PIN, BMS_UART_TX_PIN, BMS_UART_BAUD);

void BMSUART::begin() {
  _serial.setRxBufferSize(BMS_UART_RX_BUFFER);
  _serial.begin(_baud, SERIAL_8N1, _rxPin, _txPin);
  _frameLen = 0;
}

void BMSUART::send(const uint8_t* data, size_t len) {
  while (_serial.available()) {
    _serial.read();
    _frameLen = 0;
  }

  _serial.write(data, len);
  _serial.flush();
}

bool BMSUART::readFrame(uint8_t* outBuf, uint16_t& outLen, uint32_t gapMs) {
  while (_serial.available()) {
    const uint8_t data = _serial.read();

    if (_frameLen >= BMS_UART_MAX_FRAME) {  // overflow: buang frame ini
      _frameLen = 0;
#if defined(DEBUG)
      Serial.println("[BMSUART] frame overflow");
#endif
      return false;
    }

    _frame[_frameLen++] = data;
    _lastByteMs = millis();
  }

  if (_frameLen == 0) {  // belum ada data
    return false;
  }

  if (millis() - _lastByteMs <= gapMs) {  // frame masih berjalan
    return false;
  }

  const bool valid = _frameLen >= 5;  // minimal 5 byte
  if (valid) {
    memcpy(outBuf, _frame, _frameLen);
    outLen = _frameLen;
  }
  _frameLen = 0;
  return valid;
}

uint16_t BMSUART::crc16(const uint8_t* buf, uint16_t len) {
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